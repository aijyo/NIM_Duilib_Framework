#include "stdafx.h"
#include "rich_tool_tip.h"
#include <commctrl.h>

namespace ui {
namespace {
bool Contains(Control* parent, Control* child)
{
    for (; child; child = child->GetParent()) if (child == parent) return true;
    return false;
}
}

RichToolTip::RichToolTip() : Flyout(false) {}
RichToolTip::~RichToolTip() { Observe(nullptr); }

void RichToolTip::Observe(HWND hwnd)
{
    if (owner_ == hwnd) return;
    CancelTimer();
    hovering_ = false;
    if (owner_) ::RemoveWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this));
    owner_ = hwnd;
    if (owner_ && !::SetWindowSubclass(owner_, OwnerProc, reinterpret_cast<UINT_PTR>(this),
                                       reinterpret_cast<DWORD_PTR>(this))) owner_ = nullptr;
}

void RichToolTip::SetWindow(Window* window)
{
    auto alive = GetWeakFlag();
    if (window != GetWindow()) ResetHover();
    if (alive.expired()) return;
    PlaceHolder::SetWindow(window);
    Observe(window ? window->GetHWND() : nullptr);
}

void RichToolTip::SetWindow(Window* window, Box* parent, bool init)
{
    auto alive = GetWeakFlag();
    if (window != GetWindow() || parent != GetParent()) ResetHover();
    if (alive.expired()) return;
    Flyout::SetWindow(window, parent, init);
    Observe(window ? window->GetHWND() : nullptr);
}

void RichToolTip::SetTarget(Control* target)
{
    targetName_.clear();
    if (target && target == target_ && !targetLife_.expired()) { Refresh(); return; }
    target_ = target;
    targetLife_ = target ? target->GetWeakFlag() : std::weak_ptr<nbase::WeakFlag>();
    ResetHover();
}

Control* RichToolTip::Target() const
{
    if (!targetName_.empty() && GetWindow() && GetWindow()->GetRoot()) {
        if (auto parent = GetParent()) {
            if (auto local = GetWindow()->FindSubControlByName(parent, targetName_)) return local;
        }
        return GetWindow()->FindControl(targetName_);
    }
    return target_ && !targetLife_.expired() ? target_ : nullptr;
}

bool RichToolTip::Eligible(Control* target) const
{
    return target && target->GetWindow() == GetWindow() && target->IsVisible() &&
           (target->IsEnabled() || showDisabled_);
}

void RichToolTip::SetContentBinder(Binder binder)
{
    binder_ = std::move(binder);
    Refresh();
}

void RichToolTip::Refresh()
{
    if (!IsOpen()) return;
    ShowForTarget();
}

bool RichToolTip::ShowForTarget()
{
    Control* target = Target();
    if (!Eligible(target)) { Close(); return false; }
    auto alive = GetWeakFlag();
    auto targetLife = target->GetWeakFlag();
    const auto bind = binder_;
    if (bind) bind(*target, *GetContent());
    if (alive.expired()) return false;
    if (targetLife.expired() || Target() != target || !Eligible(target)) { Close(); return false; }
    return ShowAt(target);
}

void RichToolTip::CancelTimer()
{
    if (timer_) { ::KillTimer(owner_, timer_); timer_ = 0; }
}
void RichToolTip::ResetHover()
{
    CancelTimer();
    hovering_ = false;
    Close();
}
bool RichToolTip::MouseOnTarget() const
{
    auto target = Target();
    return Eligible(target) && GetWindow()->GetRoot() && Contains(target, GetWindow()->FindControl(mouse_));
}

LRESULT CALLBACK RichToolTip::OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
{
    auto self = reinterpret_cast<RichToolTip*>(data);
    if (msg == WM_NCDESTROY) self->Observe(nullptr);
    else if (self->OnOwnerMessage(msg, wp, lp)) return 0;
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

bool RichToolTip::OnOwnerMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEMOVE) {
        mouse_.x = GET_X_LPARAM(lp);
        mouse_.y = GET_Y_LPARAM(lp);
        if (!MouseOnTarget()) {
            if (hovering_ || IsOpen()) ResetHover();
        } else if (!hovering_) {
            hovering_ = true;
            TRACKMOUSEEVENT tracking = { sizeof(tracking), TME_LEAVE, owner_, 0 };
            ::TrackMouseEvent(&tracking);
            if (delay_) timer_ = ::SetTimer(owner_, reinterpret_cast<UINT_PTR>(this), delay_, nullptr);
            else ShowForTarget();
        }
    } else if (msg == WM_TIMER && timer_ && wp == timer_) {
        CancelTimer();
        if (MouseOnTarget()) ShowForTarget();
        else ResetHover();
        return true;
    } else if (msg == WM_KEYDOWN && wp == VK_F1) {
        Control* target = Target();
        if (Eligible(target) && Contains(target, GetWindow()->GetFocus())) {
            CancelTimer();
            if (!(lp & (1L << 30))) ShowForTarget();
            return true;
        }
    } else if (msg == WM_KEYDOWN && wp == VK_ESCAPE && IsOpen()) {
        CancelTimer();
        Close();
        return true;
    } else if (msg == WM_MOUSELEAVE || msg == WM_LBUTTONDOWN || msg == WM_MBUTTONDOWN ||
               msg == WM_RBUTTONDOWN || msg == WM_XBUTTONDOWN || msg == WM_MOUSEWHEEL ||
               msg == WM_KILLFOCUS || msg == WM_KEYDOWN ||
               (msg == WM_SHOWWINDOW && !wp) || (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE)) {
        ResetHover();
    }
    return false;
}

void RichToolTip::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"target") {
        target_ = nullptr;
        targetLife_.reset();
        targetName_ = value;
        ResetHover();
    } else if (name == L"showondisabled") {
        showDisabled_ = value == L"true";
        if (IsOpen() && !Eligible(Target())) ResetHover();
    } else if (name == L"delay") {
        delay_ = static_cast<UINT>((std::max)(0, _wtoi(value.c_str())));
    } else Flyout::SetAttribute(name, value);
}

} // namespace ui
