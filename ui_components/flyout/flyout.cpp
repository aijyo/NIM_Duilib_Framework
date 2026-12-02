#include "stdafx.h"
#include "flyout.h"
#include "../input_popup.h"

namespace ui {
namespace {

const UINT kCheckActivation = WM_APP + 181;
const UINT kOutsideDismiss = WM_APP + 182;
const UINT_PTR kAnchorTimer = 71;

Control* CALLBACK MatchName(Control* item, LPVOID name)
{
    return item->GetName() == *static_cast<const std::wstring*>(name) ? item : nullptr;
}

// XML builds the subtree against the host skin before attaching it to the Flyout.
// Option groups, like name indexes, belong to the window that contains the control.
Control* CALLBACK ReleaseGroup(Control* item, LPVOID)
{
    if (!item->GetWindow()) return nullptr;
    std::wstring group;
    if (auto option = dynamic_cast<Option*>(item)) group = option->GetGroup();
    else if (auto box = dynamic_cast<OptionBox*>(item)) group = box->GetGroup();
    if (!group.empty()) item->GetWindow()->RemoveOptionGroup(group, item);
    return nullptr;
}

bool IsInPopup(HWND window, HWND popup)
{
    for (HWND current = window; current; current = ::GetWindow(current, GW_OWNER)) {
        if (current == popup || ::IsChild(popup, current)) return true;
    }
    return false;
}

} // namespace

class PopupFrameBox : public Box {
protected:
    void PaintBorder(IRenderContext*) override {}
    void PaintChild(IRenderContext* pRender, const UiRect& rcPaint) override {
        Box::PaintChild(pRender, rcPaint);
        Control::PaintBorder(pRender);
    }
};

class FlyoutWindow : public WindowImplBase {
public:
    FlyoutWindow(Flyout* flyout, Window* host)
        : flyout_(flyout), host_(host), host_life_(host->GetWeakFlag()), outside_(this) {}
    std::wstring GetWindowClassName() const override { return L"NimDuilibFlyout"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return L"<Window shadowattached=\"false\"><PopupFrameBox/></Window>"; }
    Control* CreateControl(const std::wstring& pstrClass) override {
        return pstrClass == L"PopupFrameBox" ? new PopupFrameBox : nullptr;
    }
    void InitWindow() override {
        SetWindowResourcePath(host_->GetWindowResourcePath());
        for (const auto& entry : *host_->GetClassMap()) AddClass(entry.first, entry.second);
        auto root = static_cast<Box*>(GetRoot());
        root->SetAutoDestroy(false);
        root->SetBkColor(input_detail::SkinColor(input_detail::kSurface));
        root->SetBorderSize(1);
        root->SetBorderColor(input_detail::SkinColor(input_detail::kLine));
        root->SetBorderRound(CSize(12, 12));
        root->GetLayout()->SetPadding(UiRect(1, 1, 1, 1));
        root->Add(flyout_->GetContent());
        if (!flyout_->IsPassiveTip()) host_->AddMessageFilter(&outside_);
    }
    void Present(const UiRect& rc) {
        composing_ = false;
        ++generation_;
        SetRect(rc);
        ShowWindow(true, flyout_->take_focus_);
        if (flyout_->take_focus_) SetNextTabControl();
        ::SetTimer(GetHWND(), kAnchorTimer, 150, nullptr);
    }
    void Hide() {
        ::KillTimer(GetHWND(), kAnchorTimer);
        auto alive = GetWeakFlag();
        SetFocus(nullptr);
        if (alive.expired() || flyout_->IsOpen()) return;
        ShowWindow(false);
    }
    LRESULT HandleMessage(UINT message, WPARAM wp, LPARAM lp) override {
        if (message == WM_NCHITTEST && flyout_->IsPassiveTip()) return HTTRANSPARENT;
        if (message == WM_MOUSEACTIVATE && !flyout_->take_focus_) return MA_NOACTIVATE;
        if (message == WM_IME_STARTCOMPOSITION) composing_ = true;
        if (message == WM_IME_ENDCOMPOSITION) composing_ = false;
        if (flyout_->IsOpen()) {
            if ((message == WM_KEYDOWN && wp == VK_ESCAPE && !composing_) || message == WM_CLOSE) {
                flyout_->Close();
                return 0;
            }
            if (message == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE &&
                !IsInPopup(reinterpret_cast<HWND>(lp), GetHWND())) {
                PostMessage(kCheckActivation, generation_);
            }
            if (wp == generation_ && (message == kOutsideDismiss ||
                (message == kCheckActivation && !IsInPopup(::GetActiveWindow(), GetHWND())))) {
                flyout_->Dismiss(false);
                return 0;
            }
            if (message == WM_TIMER && wp == kAnchorTimer) {
                Control* anchor = flyout_->anchor_;
                if (flyout_->anchor_life_.expired() || anchor->GetWindow() != host_ ||
                    !anchor->IsVisible() || (!anchor->IsEnabled() && !flyout_->AllowsDisabledAnchor())) {
                    flyout_->Dismiss(false);
                } else {
                    SetRect(input_detail::PopupRect(anchor, input_detail::Scaled(flyout_->width_),
                                                    input_detail::Scaled(flyout_->height_)));
                }
                return 0;
            }
        }
        return WindowImplBase::HandleMessage(message, wp, lp);
    }
    void OnFinalMessage(HWND hwnd) override {
        if (!host_life_.expired()) host_->RemoveMessageFilter(&outside_);
        Flyout* flyout = flyout_;
        auto alive = flyout->GetWeakFlag();
        const bool notify = flyout->open_;
        flyout->open_ = false;
        flyout->popup_ = nullptr;
        if (auto root = static_cast<Box*>(GetRoot())) {
            root->Remove(flyout->GetContent());
            flyout->GetContent()->FindControl(ReleaseGroup, nullptr, UIFIND_ALL);
            flyout->GetContent()->SetWindow(nullptr, nullptr, false);
        }
        WindowImplBase::OnFinalMessage(hwnd);
        if (notify && !alive.expired()) flyout->NotifyClosed();
    }
    Window* Host() const { return host_; }

private:
    // Each owned HWND closes on deactivation. Observing the owner also covers
    // no-activate messages and clicks delivered directly to a layered host.
    class OutsideFilter : public IUIMessageFilter {
    public:
        explicit OutsideFilter(FlyoutWindow* popup) : popup_(popup) {}
        LRESULT MessageHandler(UINT msg, WPARAM wp, LPARAM lp, BOOL&) override {
            Flyout* flyout = popup_->flyout_;
            // Editing the query (including moving its caret) is inside a suggestion flyout.
            if (flyout->open_ && !flyout->take_focus_ && !flyout->anchor_life_.expired() &&
                (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN)) {
                const UiRect anchor = flyout->anchor_->GetPosWithScrollOffset();
                POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                if (::PtInRect(&anchor, pt)) return 0;
            }
            if (popup_->flyout_->IsOpen() && (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
                msg == WM_MBUTTONDOWN || msg == WM_NCLBUTTONDOWN ||
                (msg == WM_SHOWWINDOW && !wp) || (msg == WM_SIZE && wp == SIZE_MINIMIZED))) {
                // The close callback may destroy this popup or even the host. Run
                // it after the owner's message-filter iteration has completed.
                popup_->PostMessage(kOutsideDismiss, popup_->generation_);
            }
            return 0;
        }
    private:
        FlyoutWindow* popup_;
    };
    void SetRect(const UiRect& rc) {
        RECT before = {};
        ::GetWindowRect(GetHWND(), &before);
        if (::EqualRect(&before, &rc)) return;
        ::SetWindowPos(GetHWND(), nullptr, rc.left, rc.top, rc.GetWidth(), rc.GetHeight(),
                       SWP_NOZORDER | SWP_NOACTIVATE);
        input_detail::RoundPopup(GetHWND(), rc.GetWidth(), rc.GetHeight());
    }
    Flyout* flyout_;
    Window* host_;
    std::weak_ptr<nbase::WeakFlag> host_life_;
    OutsideFilter outside_;
    bool composing_ = false;
    WPARAM generation_ = 0;
};

Flyout::Flyout(bool take_focus) : content_(new VBox), take_focus_(take_focus)
{
    SetFloat(true);
    SetVisible_(false);
}

Flyout::~Flyout()
{
    closed_.clear();
    if (popup_) ::DestroyWindow(popup_->GetHWND());
}

bool Flyout::Add(Control* item)
{
    if (!item) return false;
    if (item->GetWindow() && item->GetWindow() != content_->GetWindow()) {
        item->FindControl(ReleaseGroup, nullptr, UIFIND_ALL);
        item->SetWindow(nullptr, nullptr, false);
    }
    return content_->Add(item);
}

Control* Flyout::FindContent(const std::wstring& name) const
{
    return content_->FindControl(MatchName, const_cast<std::wstring*>(&name), UIFIND_ALL);
}

void Flyout::SetPopupSize(int width, int height)
{
    if (width > 0) width_ = width;
    if (height > 0) height_ = height;
}

void Flyout::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"popupwidth") SetPopupSize(_wtoi(value.c_str()), height_);
    else if (name == L"popupheight") SetPopupSize(width_, _wtoi(value.c_str()));
    else VBox::SetAttribute(name, value);
}

bool Flyout::ShowAt(Control* anchor)
{
    if (!anchor || !anchor->GetWindow() || !::IsWindow(anchor->GetWindow()->GetHWND()) ||
        !anchor->IsVisible() || (!anchor->IsEnabled() && !AllowsDisabledAnchor())) return false;
    Window* host = anchor->GetWindow();
    if (open_ && anchor_ == anchor && !anchor_life_.expired()) return true;
    if (popup_ && popup_->Host() != host) {
        auto alive = GetWeakFlag();
        auto anchor_alive = anchor->GetWeakFlag();
        ::DestroyWindow(popup_->GetHWND());
        if (alive.expired() || anchor_alive.expired() || popup_) return false;
    }
    anchor_ = anchor;
    anchor_life_ = anchor->GetWeakFlag();
    UiRect rc = input_detail::PopupRect(anchor, input_detail::Scaled(width_), input_detail::Scaled(height_));
    if (!popup_) {
        auto popup = new FlyoutWindow(this, host);
        popup_ = popup;
        DWORD style = WS_EX_TOOLWINDOW | (take_focus_ ? 0 : WS_EX_NOACTIVATE);
        if (IsPassiveTip()) style |= WS_EX_TRANSPARENT;
        if (!popup->Create(host->GetHWND(), L"", WS_POPUP, style, false, rc)) {
            if (popup_) { popup_ = nullptr; delete popup; }
            return false;
        }
        input_detail::RoundPopup(popup->GetHWND(), rc.GetWidth(), rc.GetHeight());
    }
    open_ = true;
    popup_->Present(rc);
    return true;
}

HWND Flyout::GetPopupHWND() const { return open_ ? popup_->GetHWND() : nullptr; }
void Flyout::Close() { Dismiss(take_focus_); }

void Flyout::Dismiss(bool restore_focus)
{
    if (!open_) return;
    open_ = false;
    auto alive = GetWeakFlag();
    popup_->Hide();
    if (alive.expired()) return;
    if (restore_focus && !anchor_life_.expired() && anchor_->IsVisible() && anchor_->IsEnabled() &&
        anchor_->GetWindow() && ::IsWindowVisible(anchor_->GetWindow()->GetHWND())) {
        ::SetFocus(anchor_->GetWindow()->GetHWND());
        anchor_->SetFocus();
    }
    if (!alive.expired()) NotifyClosed();
}

void Flyout::AttachClosed(std::function<void()> callback)
{
    if (callback) closed_.push_back(std::move(callback));
}

void Flyout::NotifyClosed()
{
    auto alive = GetWeakFlag();
    auto callbacks = closed_;
    for (const auto& callback : callbacks) {
        callback();
        if (alive.expired()) break;
    }
}

} // namespace ui
