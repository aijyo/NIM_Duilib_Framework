#include "stdafx.h"
#include "date_range_picker.h"
#include "../input_popup.h"

namespace ui {
namespace {

std::wstring FormatRange(const std::wstring& start, const std::wstring& end)
{
    return start + L"  –  " + end;
}

Button* Action(const std::wstring& name, const std::wstring& text, int width, bool primary)
{
    auto button = new Button;
    button->SetName(name);
    button->SetText(text);
    button->SetFixedWidth(width);
    button->SetFixedHeight(30);
    button->SetVerAlignType(kVerAlignCenter);
    button->SetBorderRound(CSize(5, 5));
    button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(
        primary ? input_detail::kWhite : input_detail::kAccent));
    button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    button->SetStateColor(kControlStateNormal, input_detail::SkinColor(
        primary ? input_detail::kAccent : input_detail::kSurface));
    button->SetStateColor(kControlStateHot, input_detail::SkinColor(
        primary ? L"#115340" : input_detail::kMist));
    button->SetStateColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMist));
    return button;
}

} // namespace

DateRangePicker::DateRangePicker() : calendar_(new Calendar), summary_(new Label),
    apply_(Action(L"range_apply", L"确定", 60, true)), prompt_(L"选择日期范围"),
    value_color_(input_detail::SkinColor(input_detail::kInk)),
    prompt_color_(input_detail::SkinColor(input_detail::kMuted))
{
    SetFixedHeight(36);
    SetBorderSize(1);
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBorderRound(CSize(6, 6));
    SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kSurface));
    SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    SetTextPadding(UiRect(10, 0, 28, 0));
    SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    UpdateText();
    AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
    AttachAllEvents([this](EventArgs* e) {
        if (e->Type != kEventKeyDown || e->wParam != VK_F4) return true;
        OpenDropDown();
        return false;
    });

    flyout_.SetPopupSize(314, 324);
    VBox* panel = flyout_.GetContent();
    panel->GetLayout()->SetPadding(UiRect(10, 6, 10, 6));
    summary_->SetName(L"range_summary");
    summary_->SetFixedWidth(DUI_LENGTH_STRETCH);
    summary_->SetFixedHeight(32);
    summary_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    summary_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    panel->Add(summary_);
    calendar_->SetName(L"range_calendar");
    calendar_->SetFixedWidth(DUI_LENGTH_STRETCH);
    calendar_->SetFixedHeight(DUI_LENGTH_STRETCH);
    calendar_->SetBorderSize(0);
    panel->Add(calendar_);
    auto footer = new HBox;
    footer->SetFixedHeight(40);
    footer->GetLayout()->SetChildMargin(4);
    auto clear = Action(L"range_clear", L"清空", 48, false);
    auto cancel = Action(L"range_cancel", L"取消", 48, false);
    footer->Add(clear);
    footer->Add(new Control);
    footer->Add(cancel);
    footer->Add(apply_);
    panel->Add(footer);

    calendar_->AttachSelect([this](EventArgs*) { PickDate(); return true; });
    clear->AttachClick([this](EventArgs*) {
        draft_start_.clear();
        draft_end_.clear();
        choosing_end_ = false;
        calendar_->SetValue(L"", false);
        UpdateDraft();
        return true;
    });
    cancel->AttachClick([this](EventArgs*) { CloseDropDown(); return true; });
    apply_->AttachClick([this](EventArgs*) {
        if (!choosing_end_) SetValue(draft_start_, draft_end_);
        return true;
    });
}

void DateRangePicker::UpdateText()
{
    SetText(start_.empty() ? prompt_ : FormatRange(start_, end_));
    SetStateTextColor(kControlStateNormal, start_.empty() ? prompt_color_ : value_color_);
}

void DateRangePicker::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    Button::Paint(render, rect);
}

void DateRangePicker::PaintText(IRenderContext* render)
{
    Button::PaintText(render);
    const auto rect = GetPos();
    const int x = rect.right - input_detail::Scaled(15), y = (rect.top + rect.bottom) / 2;
    const int dx = input_detail::Scaled(4), dy = input_detail::Scaled(2);
    auto color = GetStateTextColor(GetState());
    if (color.empty()) color = GetStateTextColor(kControlStateNormal);
    auto pen = GlobalManager::CreatePen(GlobalManager::GetTextColor(color), input_detail::Scaled(2));
    render->DrawLine(pen.get(), x - dx, y - dy, x, y + dy);
    render->DrawLine(pen.get(), x, y + dy, x + dx, y - dy);
}

void DateRangePicker::StyleActions()
{
    if (!button_class_.empty()) {
        input_detail::SetPartClass(flyout_.FindContent(L"range_clear"), this, button_class_);
        input_detail::SetPartClass(flyout_.FindContent(L"range_cancel"), this, button_class_);
        input_detail::SetPartClass(apply_, this, button_class_);
    }
    if (!apply_class_.empty()) input_detail::SetPartClass(apply_, this, apply_class_);
}

bool DateRangePicker::InBounds(const std::wstring& date) const
{
    return Calendar::IsValidDate(date) && (minimum_.empty() || minimum_ <= date) &&
           (maximum_.empty() || date <= maximum_);
}

std::wstring DateRangePicker::GetValueText() const
{
    return start_.empty() ? std::wstring() : start_ + L"/" + end_;
}

bool DateRangePicker::ParseValueText(const std::wstring& text, std::wstring& start, std::wstring& end) const
{
    if (text.empty()) {
        start.clear();
        end.clear();
        return true;
    }
    if (text.size() != 21 || text[10] != L'/') return false;
    const auto first = text.substr(0, 10), last = text.substr(11);
    if (!InBounds(first) || !InBounds(last) || first > last) return false;
    start = first;
    end = last;
    return true;
}

bool DateRangePicker::SetValueText(const std::wstring& text, bool notify)
{
    std::wstring start, end;
    return ParseValueText(text, start, end) && SetValue(start, end, notify);
}

bool DateRangePicker::SetValue(const std::wstring& start, const std::wstring& end, bool notify)
{
    if (!(start.empty() && end.empty()) && (!InBounds(start) || !InBounds(end) || start > end))
        return false;
    const bool changed = start != start_ || end != end_;
    start_ = start;
    end_ = end;
    xml_start_ = start_;
    xml_end_ = end_;
    UpdateText();
    auto alive = GetWeakFlag();
    CloseDropDown();
    if (!alive.expired() && changed && notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
    return true;
}

bool DateRangePicker::SetRange(const std::wstring& minimum, const std::wstring& maximum)
{
    if (!calendar_->SetRange(minimum, maximum)) return false;
    minimum_ = minimum;
    maximum_ = maximum;
    if (start_.empty()) { CloseDropDown(); return true; }
    auto clamp = [&](const std::wstring& value) {
        if (!minimum.empty() && value < minimum) return minimum;
        if (!maximum.empty() && value > maximum) return maximum;
        return value;
    };
    return SetValue(clamp(start_), clamp(end_), false);
}

void DateRangePicker::PickDate()
{
    const auto date = calendar_->GetValue();
    if (!choosing_end_) {
        draft_start_ = date;
        draft_end_.clear();
        choosing_end_ = true;
    } else {
        draft_end_ = date;
        if (draft_end_ < draft_start_) draft_start_.swap(draft_end_);
        choosing_end_ = false;
    }
    UpdateDraft();
}

void DateRangePicker::UpdateDraft()
{
    calendar_->SetHighlightedRange(draft_start_, draft_end_);
    if (choosing_end_) summary_->SetText(draft_start_ + L"  ·  选择结束日期");
    else if (draft_start_.empty()) summary_->SetText(L"选择起始日期");
    else summary_->SetText(FormatRange(draft_start_, draft_end_));
    apply_->SetEnabled(!choosing_end_);
}

void DateRangePicker::OpenDropDown()
{
    if (flyout_.IsOpen() || !GetWindow() || !IsVisible() || !IsEnabled()) return;
    draft_start_ = start_;
    draft_end_ = end_;
    choosing_end_ = false;
    calendar_->SetValue(start_, false);
    UpdateDraft();
    if (flyout_.ShowAt(this)) calendar_->FocusDate();
}

void DateRangePicker::CloseDropDown() { flyout_.Close(); }
void DateRangePicker::SetInternVisible(bool visible) { if (!visible) CloseDropDown(); Button::SetInternVisible(visible); }
void DateRangePicker::SetVisible(bool visible) { if (!visible) CloseDropDown(); Button::SetVisible(visible); }
void DateRangePicker::SetEnabled(bool enabled) { if (!enabled) CloseDropDown(); Button::SetEnabled(enabled); }

void DateRangePicker::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"startdate" || name == L"enddate") {
        if (!value.empty() && !Calendar::IsValidDate(value)) return;
        (name == L"startdate" ? xml_start_ : xml_end_) = value;
        SetValue(xml_start_, xml_end_, false);
    } else if (name == L"value") SetValueText(value, false);
    else if (name == L"mindate") SetRange(value, maximum_);
    else if (name == L"maxdate") SetRange(minimum_, value);
    else if (name == L"prompttext") { prompt_ = value; UpdateText(); }
    else if (name == L"normaltextcolor") { value_color_ = input_detail::SkinColor(value); UpdateText(); }
    else if (name == L"promptcolor") { prompt_color_ = input_detail::SkinColor(value); UpdateText(); }
    else if (name == L"buttonclass") { button_class_ = value; StyleActions(); }
    else if (name == L"applybuttonclass") { apply_class_ = value; StyleActions(); }
    else if (name == L"calendarclass") input_detail::SetPartClass(calendar_, this, value);
    else if (name == L"rangecolor") calendar_->SetAttribute(name, value);
    else Button::SetAttribute(name, value);
}

} // namespace ui
