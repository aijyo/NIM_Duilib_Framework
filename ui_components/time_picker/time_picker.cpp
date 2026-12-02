#include "stdafx.h"
#include "time_picker.h"
#include "../input_popup.h"

namespace ui {

bool TimePicker::IsValidTime(const std::wstring& text)
{
    if (text.size() != 5 && text.size() != 8) return false;
    for (size_t i = 0; i < text.size(); i += 3) {
        if (i && text[i - 1] != L':') return false;
        if (text[i] < L'0' || text[i] > L'9' || text[i + 1] < L'0' || text[i + 1] > L'9') return false;
        if ((text[i] - L'0') * 10 + text[i + 1] - L'0' >= (i == 0 ? 24 : 60)) return false;
    }
    return true;
}

namespace {

std::wstring TwoDigits(int number)
{
    wchar_t text[] = { wchar_t(L'0' + number / 10), wchar_t(L'0' + number % 10), 0 };
    return text;
}

// One tab stop per column, while all rows are still selectable with the mouse.
class TimeRow : public ListContainerElement {
    UINT GetControlFlags() const override {
        return IsSelected() ? ListContainerElement::GetControlFlags() : UIFLAG_DEFAULT;
    }
    void PaintBorder(IRenderContext* render) override {
        ListContainerElement::PaintBorder(render);
        if (IsFocused() && IsSelected()) {
            auto rect = GetPos();
            const int inset = input_detail::Scaled(2);
            rect.Deflate(inset, inset);
            render->DrawRoundRect(rect, GetBorderRound(), input_detail::Scaled(1),
                                  GlobalManager::GetTextColor(GetSelectedTextColor()));
        }
    }
};

} // namespace

TimePicker::TimePicker()
    : edit_(new RichEdit), arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down))
{
    input_detail::ConfigureField(edit_, arrow_, this);
    edit_->SetPromptText(L"HH:mm");
    edit_->SetNeedReturnMsg(true);
    edit_->AttachReturn([this](EventArgs*) { CommitEdit(); return true; });
    edit_->AttachKillFocus([this](EventArgs*) { CommitEdit(); return true; });
    edit_->AttachAllEvents([this](EventArgs* e) {
        if (e->Type != kEventKeyDown) return true;
        if (e->wParam == VK_F4) { OpenDropDown(); return false; }
        if (e->wParam == VK_ESCAPE) { edit_->SetText(value_); return false; }
        return true;
    });
    arrow_->SetCursorType(kCursorHand);
    arrow_->AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
}

void TimePicker::UpdateText()
{
    value_ = full_value_.substr(0, show_seconds_ ? 8 : 5);
    edit_->SetText(value_);
}

bool TimePicker::SetValue(const std::wstring& value, bool notify)
{
    if (!value.empty() && !IsValidTime(value)) return false;
    const auto previous = value_;
    full_value_ = value.size() == 5 ? value + L":00" : value;
    auto alive = GetWeakFlag();
    UpdateText();
    if (alive.expired()) return true;
    CloseDropDown();
    if (!alive.expired() && notify && previous != value_ && GetWindow())
        GetWindow()->SendNotify(this, kEventValueChange);
    return true;
}

bool TimePicker::CommitEdit()
{
    const auto text = edit_->GetText();
    if (text == value_) return true;
    if ((text.empty() || text.size() == (show_seconds_ ? 8u : 5u)) && SetValue(text)) return true;
    edit_->SetText(value_);
    return false;
}

void TimePicker::SetShowSeconds(bool show)
{
    if (show == show_seconds_) return;
    CloseDropDown();
    show_seconds_ = show;
    edit_->SetPromptText(show ? L"HH:mm:ss" : L"HH:mm");
    UpdateText();
}

void TimePicker::BuildPopup()
{
    auto panel = flyout_.GetContent();
    panel->SetAttribute(L"padding", L"8,6,8,8");
    panel->SetAttribute(L"childmargin", L"6");
    auto row = new HBox;
    row->SetAttribute(L"childmargin", L"4");
    panel->Add(row);
    const wchar_t* names[] = {L"time_hour", L"time_minute", L"time_second"};
    const wchar_t* labels[] = {L"\u65f6", L"\u5206", L"\u79d2"};
    for (int i = 0; i < 3; ++i) {
        auto column = columns_[i] = new VBox;
        row->Add(column);
        auto heading = new Label;
        heading->SetFixedHeight(26);
        heading->SetFixedWidth(DUI_LENGTH_STRETCH);
        heading->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        heading->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
        heading->SetText(labels[i]);
        column->Add(heading);
        auto list = lists_[i] = new ListBox(new VLayout);
        list->SetName(names[i]);
        list->EnableScrollBar();
        list->SetScrollBarFloat(false);
        auto bar = list->GetVerticalScrollBar();
        // Keep the thumb in its own hit area and reveal it when that area is hovered.
        bar->SetAutoHideScroll(false);
        if (bar->GetThumbStateImage(kControlStateHot).empty())
            bar->SetThumbStateImage(kControlStateHot, bar->GetThumbStateImage(kControlStateNormal));
        bar->SetThumbStateImage(kControlStateNormal, L"");
        heading->SetMargin(UiRect(0, 0, bar->GetFixedWidth(), 0), false);
        column->Add(list);
        list->AttachBubbledEvent(kEventKeyDown, [this, i](EventArgs* event) {
            int next = i;
            if (event->wParam == VK_LEFT) --next;
            else if (event->wParam == VK_RIGHT) ++next;
            else return true;
            if (next >= 0 && next < (show_seconds_ ? 3 : 2)) {
                auto selected = lists_[next]->GetItemAt(lists_[next]->GetCurSel());
                if (selected) selected->SetFocus();
            }
            return false;
        });
        for (int n = 0; n < (i == 0 ? 24 : 60); ++n) {
            auto item = new TimeRow;
            item->SetFixedHeight(28);
            item->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            item->SetBorderRound(CSize(4, 4));
            item->SetText(TwoDigits(n));
            item->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
            item->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
            item->SetSelectedStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
            item->SetSelectedTextColor(input_detail::SkinColor(input_detail::kWhite));
            item->AttachReturn([this](EventArgs*) { Confirm(); return true; });
            list->Add(item);
        }
    }
    confirm_ = new Button;
    confirm_->SetName(L"time_confirm");
    confirm_->SetFixedHeight(30);
    confirm_->SetFixedWidth(DUI_LENGTH_STRETCH);
    confirm_->SetText(confirm_text_);
    confirm_->SetCursorType(kCursorHand);
    confirm_->SetBorderRound(CSize(5, 5));
    confirm_->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    confirm_->SetStateColor(kControlStateHot, input_detail::SkinColor(L"#115340"));
    confirm_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kWhite));
    if (!confirm_class_.empty()) input_detail::SetPartClass(confirm_, this, confirm_class_);
    confirm_->AttachClick([this](EventArgs*) { Confirm(); return true; });
    panel->Add(confirm_);
    ApplyItemClass();
}

void TimePicker::ApplyItemClass()
{
    if (!confirm_ || item_class_.empty()) return;
    for (auto list : lists_) {
        for (int i = 0; i < list->GetCount(); ++i)
            input_detail::SetPartClass(list->GetItemAt(i), this, item_class_);
    }
}

void TimePicker::OpenDropDown()
{
    if (IsDropDownOpen() || !GetWindow() || !IsVisible() || !IsEnabled()) return;
    auto alive = GetWeakFlag();
    CommitEdit();
    if (alive.expired() || !IsVisible() || !IsEnabled()) return;
    if (!confirm_) BuildPopup();
    columns_[2]->SetVisible(show_seconds_);
    flyout_.SetPopupSize(show_seconds_ ? 216 : 166, 220);
    if (!flyout_.ShowAt(edit_) || alive.expired()) return;
    // Select after layout so a late hour or minute is scrolled into view on first open.
    RECT client = {};
    ::GetClientRect(GetPopupHWND(), &client);
    lists_[0]->GetWindow()->GetRoot()->SetPos(UiRect(client));
    SYSTEMTIME now;
    ::GetLocalTime(&now);
    int selection[] = {now.wHour, now.wMinute, now.wSecond};
    for (int i = 0; i < (show_seconds_ ? 3 : 2); ++i) {
        if (!full_value_.empty())
            selection[i] = (full_value_[i * 3] - L'0') * 10 + full_value_[i * 3 + 1] - L'0';
        lists_[i]->SelectItem(selection[i], i == 0, false);
    }
}

void TimePicker::Confirm()
{
    std::wstring value;
    for (int i = 0; i < (show_seconds_ ? 3 : 2); ++i) {
        int index = lists_[i]->GetCurSel();
        if (index < 0) return;
        if (i) value += L':';
        value += TwoDigits(index);
    }
    if (value == value_) CloseDropDown();
    else SetValue(value);
}

void TimePicker::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"value") SetValue(value, false);
    else if (name == L"showseconds") SetShowSeconds(value == L"true");
    else if (name == L"editclass") input_detail::SetPartClass(edit_, this, value);
    else if (name == L"buttonclass") input_detail::SetPartClass(arrow_, this, value);
    else if (name == L"itemclass") { item_class_ = value; ApplyItemClass(); }
    else if (name == L"confirmclass") {
        confirm_class_ = value;
        if (confirm_) input_detail::SetPartClass(confirm_, this, value);
    } else if (name == L"confirmtext") {
        confirm_text_ = value;
        if (confirm_) confirm_->SetText(value);
    } else if (name == L"font" || name == L"normaltextcolor" || name == L"promptcolor")
        edit_->SetAttribute(name, value);
    else HBox::SetAttribute(name, value);
}

void TimePicker::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

void TimePicker::SetVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetVisible(visible); }
void TimePicker::SetInternVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetInternVisible(visible); }
void TimePicker::SetEnabled(bool enabled) { if (!enabled) CloseDropDown(); HBox::SetEnabled(enabled); }

} // namespace ui
