#include "stdafx.h"
#include "file_drop_zone.h"
#include "../input_popup.h"
#include <commdlg.h>
#include <shellapi.h>
#include <ole2.h>

namespace ui {
namespace {
const wchar_t routerProperty[] = L"Nim.Dui.FileDropZone.Router.1";

FileDropZone::Paths ReadFiles(IDataObject* object) {
    FileDropZone::Paths paths;
    FORMATETC format = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium = {};
    if (!object || FAILED(object->GetData(&format, &medium))) return paths;
    if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal) {
        const auto drop = static_cast<HDROP>(medium.hGlobal);
        const UINT count = ::DragQueryFileW(drop, 0xffffffff, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT size = ::DragQueryFileW(drop,i,nullptr,0);
            std::vector<wchar_t> path(static_cast<size_t>(size) + 1);
            if (!size || ::DragQueryFileW(drop,i,path.data(),size + 1) != size) { paths.clear(); break; }
            paths.emplace_back(path.data(),size);
        }
    }
    ::ReleaseStgMedium(&medium);
    return paths;
}
}

class FileDropRouter : public IDropTarget {
public:
    static FileDropRouter* Join(Window* host) {
        HWND hwnd = host ? host->GetHWND() : nullptr;
        if (!hwnd || !::IsWindow(hwnd)) return nullptr;
        auto router = static_cast<FileDropRouter*>(::GetPropW(hwnd,routerProperty));
        if (router) {
            ++router->zones_;
            router->AddRef();
            return router;
        }
        router = new FileDropRouter(host);
        if (!::SetPropW(hwnd,routerProperty,router)) { router->Release(); return nullptr; }
        if (!::SetWindowSubclass(hwnd, WindowProc, reinterpret_cast<UINT_PTR>(router), 0)) {
            ::RemovePropW(hwnd,routerProperty);
            router->Release();
            return nullptr;
        }
        router->registered_ = SUCCEEDED(::RegisterDragDrop(hwnd,router));
        return router;
    }
    void Leave(FileDropZone* zone) {
        if (current_ == zone) { current_ = nullptr; accepted_ = false; }
        if (--zones_ == 0) {
            Disconnect();
        }
        Release();
    }
    HWND Hwnd() const { return hwnd_; }
    bool Registered() const { return registered_; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != IID_IDropTarget) return E_NOINTERFACE;
        *out = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ::InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG refs = ::InterlockedDecrement(&refs_);
        if (refs == 0) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* object,DWORD,POINTL pos,DWORD* effect) override {
        if (!effect) return E_POINTER;
        DragLeave();
        paths_ = ReadFiles(object);
        return DragOver(0,pos,effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD,POINTL pos,DWORD* effect) override {
        if (!effect) return E_POINTER;
        auto zone = Hit(pos);
        if (current_ != zone) {
            if (current_) current_->RestoreFeedback();
            current_ = zone;
            accepted_ = zone && zone->Preview(paths_);
        }
        *effect = accepted_ && (*effect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (current_) current_->RestoreFeedback();
        current_ = nullptr;
        accepted_ = false;
        paths_.clear();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* object,DWORD,POINTL pos,DWORD* effect) override {
        if (!effect) return E_POINTER;
        auto files = ReadFiles(object);
        auto zone = Hit(pos);
        const bool canCopy = (*effect & DROPEFFECT_COPY) != 0;
        DragLeave();
        *effect = DROPEFFECT_NONE;
        AddRef(); // An application callback may remove the last zone or destroy its HWND.
        if (zone && canCopy && zone->SubmitPaths(files)) *effect = DROPEFFECT_COPY;
        Release();
        return S_OK;
    }
private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
        if (message == WM_DESTROY) reinterpret_cast<FileDropRouter*>(id)->Disconnect();
        return ::DefSubclassProc(hwnd,message,w,l);
    }
    void Disconnect() {
        if (!host_) return;
        ::RemoveWindowSubclass(hwnd_, WindowProc, reinterpret_cast<UINT_PTR>(this));
        if (::GetPropW(hwnd_,routerProperty) == this) {
            ::RemovePropW(hwnd_,routerProperty);
            if (registered_) ::RevokeDragDrop(hwnd_);
        }
        registered_ = false;
        host_ = nullptr;
        current_ = nullptr;
        accepted_ = false;
        paths_.clear();
    }
    explicit FileDropRouter(Window* host) : host_(host), hwnd_(host->GetHWND()),
        hostLife_(host->GetWeakFlag()), initialized_(SUCCEEDED(::OleInitialize(nullptr))) {}
    ~FileDropRouter() { if (initialized_) ::OleUninitialize(); }
    FileDropZone* Hit(POINTL pos) const {
        if (!host_ || hostLife_.expired() || !::IsWindow(hwnd_) || !host_->GetRoot()) return nullptr;
        POINT client = {pos.x,pos.y};
        ::ScreenToClient(hwnd_,&client);
        FileDropZone* zone = nullptr;
        for (auto control = host_->FindControl(client); control; control = control->GetParent()) {
            if (!control->IsVisible() || !control->IsEnabled()) return nullptr;
            if (!zone) zone = dynamic_cast<FileDropZone*>(control);
        }
        return zone && zone->router_ == this ? zone : nullptr;
    }
    Window* host_;
    HWND hwnd_;
    std::weak_ptr<nbase::WeakFlag> hostLife_;
    bool initialized_, registered_ = false, accepted_ = false;
    LONG refs_ = 1;
    unsigned zones_ = 1;
    FileDropZone* current_ = nullptr;
    FileDropZone::Paths paths_;
};

FileDropZone::FileDropZone() : browse_(new Button), status_(new Label) {
    SetFixedHeight(74);
    SetAttribute(L"padding",L"8,4,8,4");
    SetBorderSize(1);
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBorderRound(CSize(4,4));
    browse_->SetText(L"浏览文件…");
    browse_->SetFixedHeight(32);
    browse_->SetFixedWidth(104);
    browse_->SetStateTextColor(kControlStateNormal,input_detail::SkinColor(input_detail::kAccent));
    browse_->SetStateColor(kControlStateHot,input_detail::SkinColor(input_detail::kMist));
    browse_->AttachClick([this](EventArgs*) { Browse(); return true; });
    VBox::Add(browse_);
    status_->SetFixedHeight(26);
    status_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    VBox::Add(status_);
    feedback_ = L"将文件拖放到此处";
    RestoreFeedback();
}
FileDropZone::~FileDropZone() { if (router_) router_->Leave(this); }
void FileDropZone::AttachRouter(Window* window) {
    if (router_ && window && router_->Hwnd() == window->GetHWND()) return;
    if (router_) router_->Leave(this);
    router_ = FileDropRouter::Join(window);
}
void FileDropZone::SetWindow(Window* window, Box* parent, bool init) {
    VBox::SetWindow(window,parent,init);
    AttachRouter(window);
}
void FileDropZone::SetWindow(Window* window) {
    PlaceHolder::SetWindow(window);
    AttachRouter(window);
}
IDropTarget* FileDropZone::AcquireWindowDropTarget() const {
    if (router_) router_->AddRef();
    return router_;
}
bool FileDropZone::IsDropRegistered() const { return router_ && router_->Registered(); }

void FileDropZone::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"maxfiles") {
        wchar_t* end = nullptr;
        const long limit = wcstol(value.c_str(),&end,10);
        if (end != value.c_str() && !*end && limit >= 0) maxFiles_ = static_cast<size_t>(limit);
    } else if (name == L"extensions") {
        extensions_.clear();
        size_t start = 0;
        while (start < value.size()) {
            const auto end = value.find(L';', start);
            auto ext = value.substr(start,end - start);
            const auto first = ext.find_first_not_of(L" \t"), last = ext.find_last_not_of(L" \t");
            if (first != std::wstring::npos) {
                ext = ext.substr(first,last - first + 1);
                if (ext == L"*" || ext == L"*.*") { extensions_.clear(); break; }
                if (ext.compare(0,2,L"*.") == 0) ext.erase(0,1);
                if (ext[0] != L'.') ext.insert(0,1,L'.');
                extensions_.push_back(ext);
            }
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
    } else if (name == L"buttontext") browse_->SetText(value);
    else VBox::SetAttribute(name,value);
}

std::wstring FileDropZone::Validate(const Paths& paths) const {
    if (paths.empty()) return L"请选择本地文件";
    if (maxFiles_ && paths.size() > maxFiles_) return L"最多可选择 " + std::to_wstring(maxFiles_) + L" 个文件";
    for (const auto& path : paths) {
        if (path.find(L'\0') != std::wstring::npos) return L"文件路径包含无效字符";
        const DWORD attributes = ::GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) return L"找不到可用文件 · " + path;
        if (!extensions_.empty() && std::none_of(extensions_.begin(),extensions_.end(),[&](const std::wstring& ext) {
            return path.size() >= ext.size() && _wcsicmp(path.c_str() + path.size() - ext.size(),ext.c_str()) == 0;
        })) return L"不支持此文件类型 · " + path;
    }
    return {};
}
bool FileDropZone::Preview(const Paths& paths) {
    const auto reason = Validate(paths);
    status_->SetText(reason.empty() ? L"松开放入 " + std::to_wstring(paths.size()) + L" 个文件" : reason);
    status_->SetToolTipText(status_->GetText());
    return reason.empty();
}
void FileDropZone::RestoreFeedback() {
    status_->SetText(feedback_);
    status_->SetToolTipText(feedback_);
}
std::wstring FileDropZone::GetFeedback() const { return status_->GetText(); }
bool FileDropZone::SubmitPaths(const Paths& paths) {
    feedback_ = Validate(paths);
    if (!feedback_.empty()) { RestoreFeedback(); return false; }
    paths_ = paths;
    feedback_ = paths_.size() == 1 ? paths_.front() : L"已选择 " + std::to_wstring(paths_.size()) + L" 个文件";
    RestoreFeedback();
    auto callback = changed_;
    if (callback) { const Paths snapshot = paths_; callback(snapshot); }
    return true;
}

bool FileDropZone::Browse() {
    if (!GetWindow() || !IsEnabled()) return false;
    auto alive = GetWeakFlag();
    auto windowLife = GetWindow()->GetWeakFlag();
    HWND owner = GetWindow()->GetHWND();
    std::wstring pattern;
    for (const auto& ext : extensions_) { if (!pattern.empty()) pattern += L';'; pattern += L"*" + ext; }
    if (pattern.empty()) pattern = L"*.*";
    std::wstring filter = L"文件";
    filter.push_back(0); filter += pattern; filter.push_back(0); filter.push_back(0);
    std::vector<wchar_t> names(65536);
    OPENFILENAMEW info = {};
    info.lStructSize = sizeof(info);
    info.hwndOwner = owner;
    info.lpstrFilter = filter.c_str();
    info.nFilterIndex = 1;
    info.lpstrFile = names.data();
    info.nMaxFile = static_cast<DWORD>(names.size());
    info.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (maxFiles_ != 1) info.Flags |= OFN_ALLOWMULTISELECT;
    const BOOL selected = ::GetOpenFileNameW(&info);
    if (alive.expired() || windowLife.expired() || !::IsWindow(owner)) return false;
    if (!selected) {
        if (::CommDlgExtendedError()) { feedback_ = L"文件选择器无法读取所选文件"; RestoreFeedback(); }
        return false;
    }
    const std::wstring first(names.data());
    Paths paths;
    const auto next = first.size() + 1;
    if (next >= names.size() || names[next] == 0) paths.push_back(first);
    else {
        auto prefix = first;
        if (prefix.back() != L'\\') prefix += L'\\';
        for (const wchar_t* name = names.data() + next; *name; name += wcslen(name) + 1)
            paths.push_back(prefix + name);
    }
    return SubmitPaths(paths);
}
} // namespace ui
