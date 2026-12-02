#include "stdafx.h"
#include "badge.h"

namespace ui {

Badge::Badge()
{
    SetMouseEnabled(false);
    SetAttribute(L"align", L"center,vcenter");
    SetAttribute(L"textpadding", L"5,1,5,1");
    SetAttribute(L"borderround", L"10,10");
    const auto style = GlobalManager::GetClassAttributes(L"advanced_badge");
    if (!style.empty()) ApplyAttributeList(style);
    Refresh();
}

void Badge::SetValue(int value)
{
    value = (std::max)(0, value);
    if (value_ != value) { value_ = value; Refresh(); }
}

void Badge::SetMaximum(int maximum)
{
    maximum = (std::max)(1, maximum);
    if (maximum_ != maximum) { maximum_ = maximum; Refresh(); }
}

void Badge::SetDot(bool dot)
{
    if (dot_ != dot) { dot_ = dot; Refresh(); }
}

void Badge::SetShowZero(bool show)
{
    if (show_zero_ != show) { show_zero_ = show; Refresh(); }
}

bool Badge::IsVisible() const
{
    return Label::IsVisible() && (dot_ || value_ > 0 || show_zero_);
}

void Badge::Refresh()
{
    std::wstring text;
    if (!dot_) text = value_ > maximum_ ? std::to_wstring(maximum_) + L"+" : std::to_wstring(value_);
    Label::SetText(text);
    ArrangeAncestor();
    Invalidate();
}

CSize Badge::EstimateText(CSize available, bool& reestimate)
{
    if (dot_) {
        int size = dot_size_;
        DpiManager::GetInstance()->ScaleInt(size);
        return CSize(size, size);
    }
    CSize size = Label::EstimateText(available, reestimate);
    if (GetFixedWidth() == DUI_LENGTH_AUTO) {
        const int height = GetFixedHeight() > 0 ? GetFixedHeight() : size.cy;
        size.cx = (std::max<LONG>)(size.cx, height);
    }
    return size;
}

void Badge::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"value") SetValue(_wtoi(value.c_str()));
    else if (name == L"max") SetMaximum(_wtoi(value.c_str()));
    else if (name == L"dot") SetDot(value == L"true");
    else if (name == L"showzero") SetShowZero(value == L"true");
    else if (name == L"dotsize") {
        dot_size_ = (std::max)(1, _wtoi(value.c_str()));
        ArrangeAncestor();
    }
    else Label::SetAttribute(name, value);
}

} // namespace ui
