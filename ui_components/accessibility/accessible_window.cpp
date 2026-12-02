#include "stdafx.h"
#include "accessible_window.h"
#include <algorithm>
#include <climits>
#include <new>

#pragma comment(lib, "oleacc.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

namespace ui {
namespace {
HRESULT Integer(VARIANT* out, long value)
{
    if (!out) return E_POINTER;
    VariantInit(out);
    out->vt = VT_I4;
    out->lVal = value;
    return S_OK;
}

HRESULT String(BSTR* out, const std::wstring& value, bool allowEmpty = false)
{
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!allowEmpty && value.empty()) return S_FALSE;
    *out = SysAllocStringLen(value.data(), static_cast<UINT>(value.size()));
    return *out ? S_OK : E_OUTOFMEMORY;
}

UiRect VisibleRect(Window& window, Control* control)
{
    UiRect bounds;
    ::GetClientRect(window.GetHWND(), &bounds);
    for (auto* c = control; c; c = c->GetParent()) {
        UiRect rect = c->GetPos();
        const auto scroll = c->GetScrollOffset();
        ::OffsetRect(&rect, -scroll.x, -scroll.y);
        if (!::IntersectRect(&bounds, &bounds, &rect)) break;
    }
    ::MapWindowPoints(window.GetHWND(), HWND_DESKTOP, reinterpret_cast<POINT*>(&bounds), 2);
    return bounds;
}

Control* CALLBACK MatchControl(Control* candidate, void* target)
{
    return candidate == target ? candidate : nullptr;
}

long ControlState(Window& window, Control* control)
{
    long flags = 0;
    if (!::IsWindowVisible(window.GetHWND())) flags |= STATE_SYSTEM_INVISIBLE;
    if (!::IsWindowEnabled(window.GetHWND())) flags |= STATE_SYSTEM_UNAVAILABLE;
    for (auto* c = control; c; c = c->GetParent()) {
        if (!c->IsVisible()) flags |= STATE_SYSTEM_INVISIBLE;
        if (!c->IsEnabled()) flags |= STATE_SYSTEM_UNAVAILABLE;
    }
    if (control) {
        if (control->GetControlFlags() & UIFLAG_TABSTOP) flags |= STATE_SYSTEM_FOCUSABLE;
        if (window.GetFocus() == control) flags |= STATE_SYSTEM_FOCUSED;
        if (VisibleRect(window, control).IsRectEmpty()) flags |= STATE_SYSTEM_OFFSCREEN;
        if (auto* edit = dynamic_cast<RichEdit*>(control)) {
            if (edit->IsPassword()) flags |= STATE_SYSTEM_PROTECTED;
            if (edit->IsReadOnly()) flags |= STATE_SYSTEM_READONLY;
        }
        if (auto* check = dynamic_cast<CheckBox*>(control))
            if (check->IsSelected()) flags |= STATE_SYSTEM_CHECKED;
    }
    return flags;
}
}

struct AccessibleWindow::State {
    struct Entry {
        long id;
        Control* control;
        std::weak_ptr<nbase::WeakFlag> life;
        std::wstring name, action;
        long role;
        std::shared_ptr<EventCallback> focusEvent;
    };
    Window* window;
    std::weak_ptr<nbase::WeakFlag> life;
    bool closing = false;
    long lastId = 0;
    std::vector<Entry> entries;

    Window* LiveWindow() const {
        return window && !closing && !life.expired() && ::IsWindow(window->GetHWND()) ? window : nullptr;
    }
    bool Live(const Entry& e) const {
        return LiveWindow() && !e.life.expired() && e.control->GetWindow() == window && window->GetRoot() &&
               window->GetRoot()->FindControl(MatchControl, e.control, UIFIND_ME_FIRST) == e.control;
    }
    Entry* Find(long id) {
        auto i = std::find_if(entries.begin(), entries.end(), [=](const Entry& e) { return id == e.id && Live(e); });
        return i == entries.end() ? nullptr : &*i;
    }
};

// Child IDs are never reused. Enumeration skips detached or destroyed controls.
class AccessibleWindow::Provider : public IAccessible, public IEnumVARIANT {
public:
    explicit Provider(std::shared_ptr<State> state) : state_(std::move(state)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IDispatch || iid == IID_IAccessible)
            *out = static_cast<IAccessible*>(this);
        else if (iid == IID_IEnumVARIANT) *out = static_cast<IEnumVARIANT*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ::InterlockedIncrement(&references_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = ::InterlockedDecrement(&references_);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT index, LCID locale, ITypeInfo** type) override {
        if (!type) return E_POINTER;
        *type = nullptr;
        if (index) return DISP_E_BADINDEX;
        ITypeLib* lib = nullptr;
        HRESULT hr = LoadRegTypeLib(LIBID_Accessibility, 1, 1, locale, &lib);
        if (FAILED(hr)) return hr;
        hr = lib->GetTypeInfoOfGuid(IID_IAccessible, type);
        lib->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR* names, UINT n, LCID locale, DISPID* ids) override {
        ITypeInfo* type = nullptr;
        HRESULT hr = GetTypeInfo(0, locale, &type);
        if (FAILED(hr)) return hr;
        hr = DispGetIDsOfNames(type, names, n, ids);
        type->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID locale, WORD flags, DISPPARAMS* args,
                                     VARIANT* value, EXCEPINFO* ex, UINT* invalid) override {
        ITypeInfo* type = nullptr;
        HRESULT hr = GetTypeInfo(0, locale, &type);
        if (FAILED(hr)) return hr;
        hr = DispInvoke(static_cast<IAccessible*>(this), type, id, flags, args, value, ex, invalid);
        type->Release();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!state_->LiveWindow()) return CO_E_OBJNOTCONNECTED;
        return AccessibleObjectFromWindow(state_->window->GetHWND(), OBJID_WINDOW, IID_IDispatch,
                                          reinterpret_cast<void**>(out));
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        if (!state_->LiveWindow()) return CO_E_OBJNOTCONNECTED;
        for (const auto& entry : state_->entries) if (state_->Live(entry)) ++*count;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT id, IDispatch** child) override {
        if (!child) return E_POINTER;
        *child = nullptr;
        return id.vt == VT_I4 && state_->Find(id.lVal) ? S_FALSE : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT id, BSTR* name) override {
        if (!name) return E_POINTER;
        *name = nullptr;
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        if (e) return String(name, e->name);
        wchar_t title[256] = {};
        ::GetWindowTextW(state_->window->GetHWND(), title, _countof(title));
        return String(name, title);
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT id, VARIANT* role) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        return FAILED(hr) ? hr : Integer(role, e ? e->role : ROLE_SYSTEM_CLIENT);
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT id, VARIANT* out) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        return FAILED(hr) ? hr : Integer(out, ControlState(*state_->window, e ? e->control : nullptr));
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        if (!state_->LiveWindow()) return CO_E_OBJNOTCONNECTED;
        for (const auto& e : state_->entries)
            if (state_->Live(e) && state_->window->GetFocus() == e.control) return Integer(out, e.id);
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT id, BSTR* action) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        return String(action, e ? e->action : L"");
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT id) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        if (!e || e->action.empty() || (ControlState(*state_->window, e->control) &
            (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE))) return S_FALSE;
        e->control->Activate();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accSelect(long flags, VARIANT id) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        if (flags != SELFLAG_TAKEFOCUS || !e) return S_FALSE;
        long state = ControlState(*state_->window, e->control);
        if (!(state & STATE_SYSTEM_FOCUSABLE) || (state & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)))
            return S_FALSE;
        e->control->SetFocus();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accLocation(long* x, long* y, long* w, long* h, VARIANT id) override {
        if (!x || !y || !w || !h) return E_POINTER;
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        UiRect bounds = VisibleRect(*state_->window, e ? e->control : nullptr);
        *x = bounds.left; *y = bounds.top; *w = bounds.GetWidth(); *h = bounds.GetHeight();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long x, long y, VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        Window* window = state_->LiveWindow();
        if (!window) return CO_E_OBJNOTCONNECTED;
        CPoint pt(x, y);
        if (!VisibleRect(*window, nullptr).IsPointIn(pt)) return S_FALSE;
        ::ScreenToClient(window->GetHWND(), &pt);
        for (Control* hit = window->FindControl(pt); hit; hit = hit->GetParent()) {
            for (const auto& e : state_->entries)
                if (state_->Live(e) && e.control == hit) return Integer(out, e.id);
        }
        return Integer(out, CHILDID_SELF);
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long dir, VARIANT id, VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        if (!e && (dir == NAVDIR_FIRSTCHILD || dir == NAVDIR_LASTCHILD)) {
            long child = 0;
            for (const auto& item : state_->entries) {
                if (!state_->Live(item)) continue;
                child = item.id;
                if (dir == NAVDIR_FIRSTCHILD) break;
            }
            return child ? Integer(out, child) : S_FALSE;
        }
        if (e && (dir == NAVDIR_NEXT || dir == NAVDIR_PREVIOUS)) {
            long child = 0;
            for (const auto& item : state_->entries) {
                if (!state_->Live(item)) continue;
                if (dir == NAVDIR_NEXT && item.id > e->id) return Integer(out, item.id);
                if (dir == NAVDIR_PREVIOUS && item.id < e->id) child = item.id;
            }
            return child ? Integer(out, child) : S_FALSE;
        }
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT id, BSTR* out) override {
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        return FAILED(hr) ? hr : String(out, e ? e->control->GetToolTipText() : L"");
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT id, BSTR* out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        State::Entry* e;
        HRESULT hr = Resolve(id, e);
        if (FAILED(hr)) return hr;
        if (!e || e->role != ROLE_SYSTEM_TEXT) return S_FALSE;
        auto* edit = dynamic_cast<RichEdit*>(e->control);
        if (!edit) return S_FALSE;
        if (edit->IsPassword()) return E_ACCESSDENIED;
        return String(out, edit->GetText(), true);
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* out) override { return String(out, L""); }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* out) override { return String(out, L""); }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR* file, VARIANT, long* topic) override {
        if (!file || !topic) return E_POINTER;
        *file = nullptr; *topic = 0;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* out) override {
        if (!out) return E_POINTER;
        VariantInit(out);
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE Next(ULONG n, VARIANT* values, ULONG* fetched) override {
        if (!values || (!fetched && n != 1)) return E_POINTER;
        ULONG count = 0;
        if (fetched) *fetched = 0;
        if (!state_->LiveWindow()) return CO_E_OBJNOTCONNECTED;
        for (const auto& e : state_->entries) {
            if (count == n) break;
            if (e.id <= cursor_ || !state_->Live(e)) continue;
            Integer(&values[count++], e.id);
            cursor_ = e.id;
        }
        if (fetched) *fetched = count;
        return count == n ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG n) override {
        VARIANT unused;
        while (n--) { HRESULT hr = Next(1, &unused, nullptr); if (hr != S_OK) return hr; }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override { cursor_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumVARIANT** out) override {
        if (!out) return E_POINTER;
        auto* copy = new(std::nothrow) Provider(state_);
        *out = copy;
        if (!copy) return E_OUTOFMEMORY;
        copy->cursor_ = cursor_;
        return S_OK;
    }

private:
    HRESULT Resolve(VARIANT id, State::Entry*& entry) {
        entry = nullptr;
        if (!state_->LiveWindow()) return CO_E_OBJNOTCONNECTED;
        if (id.vt != VT_I4 || id.lVal < 0) return E_INVALIDARG;
        if (id.lVal == CHILDID_SELF) return S_OK;
        entry = state_->Find(id.lVal);
        return entry ? S_OK : E_INVALIDARG;
    }
    LONG references_ = 1;
    long cursor_ = 0;
    std::shared_ptr<State> state_;
};

AccessibleWindow::AccessibleWindow(Window& window) : state_(std::make_shared<State>())
{
    state_->window = &window;
    state_->life = window.GetWeakFlag();
    window.AddMessageFilter(this);
}

AccessibleWindow::~AccessibleWindow()
{
    if (state_->window && !state_->life.expired()) state_->window->RemoveMessageFilter(this);
    state_->window = nullptr;
    state_->entries.clear();
}

bool AccessibleWindow::Add(Control& control, std::wstring name, long role, std::wstring action)
{
    Window* w = state_->LiveWindow();
    if (!w || control.GetWindow() != w || name.empty() || role <= 0 || state_->lastId == LONG_MAX) return false;
    auto& entries = state_->entries;
    entries.erase(std::remove_if(entries.begin(), entries.end(), [](const State::Entry& e) { return e.life.expired(); }), entries.end());
    for (const auto& e : entries) if (e.control == &control) return false;
    const long id = ++state_->lastId;
    std::weak_ptr<State> weak = state_;
    auto focus = control.SubscribeEvent(kEventSetFocus, [weak, id](EventArgs*) {
        auto state = weak.lock();
        if (state && state->Find(id)) ::NotifyWinEvent(EVENT_OBJECT_FOCUS, state->window->GetHWND(), OBJID_CLIENT, id);
        return true;
    });
    entries.push_back({id, &control, control.GetWeakFlag(), std::move(name), std::move(action), role, std::move(focus)});
    ::NotifyWinEvent(EVENT_OBJECT_REORDER, w->GetHWND(), OBJID_CLIENT, CHILDID_SELF);
    return true;
}

bool AccessibleWindow::Remove(Control& control)
{
    auto& entries = state_->entries;
    auto it = std::find_if(entries.begin(), entries.end(), [&](const State::Entry& e) {
        return !e.life.expired() && e.control == &control;
    });
    if (it == entries.end()) return false;
    entries.erase(it);
    if (state_->LiveWindow()) ::NotifyWinEvent(EVENT_OBJECT_REORDER, state_->window->GetHWND(), OBJID_CLIENT, CHILDID_SELF);
    return true;
}

LRESULT AccessibleWindow::MessageHandler(UINT message, WPARAM wp, LPARAM lp, BOOL& handled)
{
    handled = FALSE;
    if (message == WM_DESTROY) state_->closing = true;
    if (message != WM_GETOBJECT || static_cast<LONG>(lp) != OBJID_CLIENT || !state_->LiveWindow()) return 0;
    auto* provider = new(std::nothrow) Provider(state_);
    if (!provider) return 0;
    LRESULT result = ::LresultFromObject(IID_IAccessible, wp, static_cast<IAccessible*>(provider));
    provider->Release();
    handled = TRUE;
    return result;
}

} // namespace ui
