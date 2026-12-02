#include "stdafx.h"
#include "toggle_switch.h"
#include "../input_popup.h"

namespace ui {

ToggleSwitch::ToggleSwitch()
    : on_color_(input_detail::SkinColor(input_detail::kAccent)),
      off_color_(input_detail::SkinColor(L"#778981")),
      thumb_color_(input_detail::SkinColor(input_detail::kWhite)),
      disabled_color_(input_detail::SkinColor(L"#bfcac4")),
      focus_color_(on_color_)
{
    SetFixedWidth(DUI_LENGTH_AUTO);
    SetFixedHeight(32);
    SetCursorType(kCursorHand);
    SetTextStyle(DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_SINGLELINE);
    SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
}

void ToggleSwitch::Selected(bool selected, bool notify)
{
    if (selected == IsSelected()) return;
    CheckBox::Selected(selected, false);
    const double start = position_, target = selected ? 1.0 : 0.0;
    BOOL animate = TRUE;
    const bool visible = GetWindow() && IsVisible() && GetPos().GetWidth() > 0;
    if (visible && duration_) ::SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
    motion_.Play(visible && animate ? duration_ : 0, MotionEasing::EaseOut,
        [this, start, target](double progress) {
            position_ = start + (target - start) * progress;
            Invalidate();
        });
    if (notify && GetWindow()) GetWindow()->SendNotify(this, selected ? kEventSelect : kEventUnSelect);
}

CSize ToggleSwitch::EstimateText(CSize available, bool& reestimate)
{
    CSize size = CheckBox::EstimateText(available, reestimate);
    const int inset = input_detail::Scaled(3);
    if (GetFixedWidth() == DUI_LENGTH_AUTO)
        size.cx += 2 * inset + input_detail::Scaled(track_width_ + (GetText().empty() ? 0 : label_gap_));
    if (GetFixedHeight() == DUI_LENGTH_AUTO)
        size.cy = (std::max)(static_cast<int>(size.cy), 2 * inset + input_detail::Scaled(track_height_));
    return size;
}

void ToggleSwitch::PaintText(IRenderContext* render)
{
    input_detail::EnsurePalette();
    const UiRect bounds = GetPos();
    const int inset = input_detail::Scaled(3);
    const int width = (std::min)(input_detail::Scaled(track_width_), bounds.GetWidth() - 2 * inset);
    const int height = (std::min)(width, (std::min)(input_detail::Scaled(track_height_), bounds.GetHeight() - 2 * inset));
    if (height <= 0) return;
    const int x = bounds.left + inset;
    const int y = bounds.top + (bounds.GetHeight() - height) / 2;
    auto track = GlobalManager::CreatePath();
    track->AddArc(x, y, height, height, 90, 180);
    track->AddArc(x + width - height, y, height, height, 270, 180);
    track->CloseFigure();
    const auto& fill = !IsEnabled() ? disabled_color_ : IsSelected() ? on_color_ : off_color_;
    auto brush = GlobalManager::CreateBrush(GlobalManager::GetTextColor(fill));
    render->FillPath(track.get(), brush.get());
    int gap = (std::min)(input_detail::Scaled(thumb_gap_), (height - 1) / 2);
    if (GetState() == kControlStateHot || GetState() == kControlStatePushed)
        gap = (std::max)(0, gap - input_detail::Scaled(1));
    const int diameter = height - 2 * gap;
    const int left = x + gap + static_cast<int>((width - height) * position_ + 0.5);
    render->FillEllipse(UiRect(left, y + gap, left + diameter, y + gap + diameter),
                        GlobalManager::GetTextColor(thumb_color_));
    if (IsFocused() && IsEnabled()) {
        UiRect focus(x, y, x + width, y + height);
        const int padding = input_detail::Scaled(2);
        focus.Inflate(padding, padding);
        render->DrawRoundRect(focus, CSize(focus.GetHeight(), focus.GetHeight()), input_detail::Scaled(1),
                              GlobalManager::GetTextColor(focus_color_));
    }
    if (!GetText().empty()) {
        // Let CheckBox paint its selected, disabled and text style exactly as for its other skins.
        const int original = m_rcTextPadding.left;
        m_rcTextPadding.left += inset + width + input_detail::Scaled(label_gap_);
        CheckBox::PaintText(render);
        m_rcTextPadding.left = original;
    }
}

void ToggleSwitch::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"oncolor") on_color_ = input_detail::SkinColor(value);
    else if (name == L"offcolor") off_color_ = input_detail::SkinColor(value);
    else if (name == L"thumbcolor") thumb_color_ = input_detail::SkinColor(value);
    else if (name == L"disabledtrackcolor") disabled_color_ = input_detail::SkinColor(value);
    else if (name == L"focuscolor") focus_color_ = input_detail::SkinColor(value);
    else if (name == L"duration") duration_ = (std::max)(0, _wtoi(value.c_str()));
    else if (name == L"trackwidth" || name == L"trackheight" || name == L"thumbgap" || name == L"labelgap") {
        const int size = (std::min)(32767, (std::max)(0, _wtoi(value.c_str())));
        if (name == L"trackwidth") track_width_ = (std::max)(1, size);
        if (name == L"trackheight") track_height_ = (std::max)(1, size);
        if (name == L"thumbgap") thumb_gap_ = size;
        if (name == L"labelgap") label_gap_ = size;
        ArrangeAncestor();
    } else {
        CheckBox::SetAttribute(name, value);
        return;
    }
    Invalidate();
}

} // namespace ui
