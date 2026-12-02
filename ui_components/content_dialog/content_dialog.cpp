#include "stdafx.h"
#include "content_dialog.h"
#include "../input_popup.h"

namespace ui {
namespace {
Control* CALLBACK FindOpenDialog(Control* control, LPVOID)
{
    auto dialog = dynamic_cast<ContentDialogHost*>(control);
    return dialog && dialog->IsOpen() ? dialog : nullptr;
}

Control* CALLBACK GatherStops(Control* control, LPVOID data)
{
    if ((control->GetControlFlags() & UIFLAG_TABSTOP) && control->IsKeyboardEnabled() &&
        typeid(*control) != typeid(Label) && typeid(*control) != typeid(Control)) {
        static_cast<std::vector<Control*>*>(data)->push_back(control);
    }
    return nullptr;
}

bool InDialog(Control* control, ContentDialogHost* dialog)
{
    for (; control; control = control->GetParent())
        if (control == dialog) return true;
    return false;
}
}

ContentDialogHost::ContentDialogHost() : panel_(new VBox), title_(new Label), body_(new VBox),
    footer_(new HBox), primary_(new Button), close_(new Button)
{
    SetBkColor(input_detail::SkinColor(L"#720f2520"));
    SetAttribute(L"padding", L"12,12,12,12");
    panel_->SetMaxWidth(400);
    panel_->SetMaxHeight(232);
    panel_->SetAttribute(L"halign", L"center");
    panel_->SetAttribute(L"valign", L"center");
    panel_->SetAttribute(L"padding", L"22,18,22,18");
    panel_->GetLayout()->SetChildMargin(10);
    panel_->SetBkColor(input_detail::SkinColor(input_detail::kSurface));
    panel_->SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    panel_->SetBorderSize(1);
    panel_->SetBorderRound(CSize(10, 10));
    title_->SetFixedWidth(DUI_LENGTH_STRETCH);
    title_->SetFixedHeight(30);
    title_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    title_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    title_->SetFont(L"system_bold_14");
    title_->SetVisible_(false);
    footer_->SetFixedHeight(34);
    footer_->GetLayout()->SetChildMargin(8);
    footer_->Add(new Control);
    for (auto button : {close_, primary_}) {
        button->SetFixedWidth(86);
        button->SetFixedHeight(DUI_LENGTH_STRETCH);
        button->SetCursorType(kCursorHand);
        button->SetBorderRound(CSize(6, 6));
        footer_->Add(button);
    }
    close_->SetText(L"\u53d6\u6d88");
    close_->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
    close_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    primary_->SetText(L"\u786e\u5b9a");
    primary_->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    primary_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kWhite));
    close_->AttachClick([this](EventArgs*) { Close(); return true; });
    primary_->AttachClick([this](EventArgs*) { Close(ContentDialogResult::Primary); return true; });
    panel_->Add(title_);
    panel_->Add(body_);
    panel_->Add(footer_);
    Box::Add(panel_);
    Box::SetVisible_(false);
}

ContentDialogHost::~ContentDialogHost()
{
    if (filter_window_) filter_window_->RemoveMessageFilter(this);
    if (!body_->IsAutoDestroy()) RemoveAll();
}

void ContentDialogHost::DetachExternalChild(Control* child)
{
    if (!body_->IsAutoDestroy()) {
        child->SetWindow(nullptr, nullptr, false);
        child->SetInternVisible(true);
    }
}

bool ContentDialogHost::RemoveAt(std::size_t index)
{
    auto child = GetItemAt(index);
    if (!child) return false;
    DetachExternalChild(child);
    return body_->RemoveAt(index);
}

void ContentDialogHost::RemoveAll()
{
    for (int i = 0; i < GetCount(); ++i) DetachExternalChild(GetItemAt(i));
    body_->RemoveAll();
}

bool ContentDialogHost::CanShow() const
{
    auto window = GetWindow();
    if (open_ || !window || !window->GetRoot() || !GetParent() || !GetParent()->IsVisible() || !IsEnabled())
        return false;
    return !window->GetRoot()->FindControl(FindOpenDialog, nullptr, UIFIND_VISIBLE);
}

bool ContentDialogHost::Show(ResultCallback completed)
{
    if (!CanShow()) return false;
    auto window = GetWindow();
    previous_focus_ = window->GetFocus();
    if (previous_focus_) previous_lifetime_ = previous_focus_->GetWeakFlag();
    completed_ = std::move(completed);
    open_ = true;
    filter_window_ = window;
    window->AddMessageFilter(this);
    Box::SetVisible_(true);
    MoveFocus(true);
    return true;
}

bool ContentDialogHost::Close(ContentDialogResult result)
{
    if (!open_) return false;
    open_ = false;
    auto window = filter_window_;
    window->RemoveMessageFilter(this);
    filter_window_ = nullptr;
    auto completed = std::move(completed_);
    auto previous = previous_focus_;
    auto life = previous_lifetime_;
    previous_focus_ = nullptr;
    previous_lifetime_.reset();
    auto self = GetWeakFlag();
    Box::SetVisible_(false);
    if (!self.expired() && !open_ && !life.expired() && previous->GetWindow() == window &&
        previous->IsVisible() && previous->IsEnabled())
        previous->SetFocus();
    if (!self.expired() && completed) completed(result);
    return true;
}

void ContentDialogHost::MoveFocus(bool forward)
{
    std::vector<Control*> stops;
    panel_->FindControl(GatherStops, &stops, UIFIND_VISIBLE | UIFIND_ENABLED | UIFIND_ME_FIRST);
    if (stops.empty()) { SetFocus(); return; }
    auto current = std::find(stops.begin(), stops.end(), GetWindow()->GetFocus());
    if (forward) {
        if (current == stops.end() || ++current == stops.end()) current = stops.begin();
    } else {
        if (current == stops.end() || current == stops.begin()) current = stops.end();
        --current;
    }
    (*current)->SetFocus();
}

LRESULT ContentDialogHost::MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled)
{
    handled = FALSE;
    if (msg == WM_KEYDOWN && (key == VK_ESCAPE || key == VK_TAB)) {
        handled = TRUE;
        if (key == VK_ESCAPE) Close();
        else MoveFocus(::GetKeyState(VK_SHIFT) >= 0);
    } else if ((msg == WM_CHAR || msg == WM_KEYUP) && key == VK_TAB) {
        handled = TRUE;
    } else if ((msg == WM_KEYDOWN || msg == WM_CHAR) && !InDialog(GetWindow()->GetFocus(), this)) {
        handled = TRUE;
        MoveFocus(true);
    } else if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN ||
               msg == WM_RBUTTONUP || msg == WM_MOUSEWHEEL) {
        POINT point = {static_cast<short>(LOWORD(data)), static_cast<short>(HIWORD(data))};
        if (msg == WM_MOUSEWHEEL) ::ScreenToClient(GetWindow()->GetHWND(), &point);
        if (!InDialog(GetWindow()->FindControl(point), this)) handled = TRUE;
    }
    return 0;
}

void ContentDialogHost::SetVisible_(bool visible)
{
    if (visible) Show();
    else Close();
}

void ContentDialogHost::SetInternVisible(bool visible)
{
    Box::SetInternVisible(visible);
    if (!visible && open_) Close();
}

void ContentDialogHost::SetWindow(Window* window, Box* parent, bool init)
{
    if (open_ && window != filter_window_) Close();
    Box::SetWindow(window, parent, init);
}

void ContentDialogHost::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"title") {
        title_->SetText(value);
        title_->SetVisible_(!value.empty());
    } else if (name == L"primarytext" || name == L"closetext") {
        auto button = name == L"primarytext" ? primary_ : close_;
        button->SetText(value);
        button->SetVisible_(!value.empty());
    } else if (name == L"panelwidth") panel_->SetMaxWidth((std::max)(1, _wtoi(value.c_str())));
    else if (name == L"panelheight") panel_->SetMaxHeight((std::max)(1, _wtoi(value.c_str())));
    else if (name == L"scrimcolor") SetBkColor(input_detail::SkinColor(value));
    else if (name == L"panelclass") input_detail::SetPartClass(panel_, this, value);
    else if (name == L"titleclass") input_detail::SetPartClass(title_, this, value);
    else if (name == L"bodyclass") input_detail::SetPartClass(body_, this, value);
    else if (name == L"footerclass") input_detail::SetPartClass(footer_, this, value);
    else if (name == L"primarybuttonclass") input_detail::SetPartClass(primary_, this, value);
    else if (name == L"closebuttonclass") input_detail::SetPartClass(close_, this, value);
    else Box::SetAttribute(name, value);
}

} // namespace ui
