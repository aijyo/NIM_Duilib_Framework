#include "stdafx.h"
#include "split_view.h"

namespace ui {
namespace {
int Pixels(int logical)
{
    return DpiManager::GetInstance()->ScaleInt(logical);
}

int Logical(int pixels)
{
    return ::MulDiv(pixels, 100, DpiManager::GetInstance()->GetScale());
}
}

bool SplitView::Add(Control* pane)
{
    return AddAt(pane, GetCount());
}

bool SplitView::AddAt(Control* pane, std::size_t index)
{
    return pane && pane != this && GetCount() < 2 && index <= static_cast<std::size_t>(GetCount())
        && GetItemIndex(pane) == -1 && Box::AddAt(pane, index);
}

void SplitView::SetHorizontal(bool horizontal)
{
    horizontal_ = horizontal;
    dragging_ = false;
    hovered_ = false;
    SetPos(GetPos());
    Invalidate();
}

void SplitView::SetPosition(int position)
{
    position_ = (std::max)(-1, position);
    SetPos(GetPos());
}

int SplitView::GetPosition() const
{
    if (::IsRectEmpty(&divider_)) return position_;
    UiRect content = GetPaddingPos();
    return Logical(horizontal_ ? divider_.left - content.left : divider_.top - content.top);
}

void SplitView::SetMinimumSizes(int first, int second)
{
    first_min_ = (std::max)(0, first);
    second_min_ = (std::max)(0, second);
    SetPos(GetPos());
}

void SplitView::SetDividerWidth(int width)
{
    divider_width_ = (std::max)(1, width);
    SetPos(GetPos());
}

void SplitView::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"orientation") SetHorizontal(value != L"vertical");
    else if (name == L"position") SetPosition(_wtoi(value.c_str()));
    else if (name == L"firstmin") SetMinimumSizes(_wtoi(value.c_str()), second_min_);
    else if (name == L"secondmin") SetMinimumSizes(first_min_, _wtoi(value.c_str()));
    else if (name == L"dividerwidth") SetDividerWidth(_wtoi(value.c_str()));
    else if (name == L"dividercolor") { divider_color_ = value; Invalidate(); }
    else Box::SetAttribute(name, value);
}

void SplitView::SetPos(UiRect rect)
{
    Control::SetPos(rect);
    UiRect content = GetPaddingPos();
    content.right = (std::max)(content.left, content.right);
    content.bottom = (std::max)(content.top, content.bottom);
    Control* first = GetItemAt(0);
    Control* second = GetItemAt(1);
    UiRect previous = divider_;
    divider_ = UiRect();
    if (!first || !second || !first->IsVisible() || !second->IsVisible()) {
        dragging_ = false;
        hovered_ = false;
        if (!previous.Equal(divider_)) Invalidate();
        if (first && first->IsVisible()) first->SetPos(content);
        if (second && second->IsVisible()) second->SetPos(content);
        return;
    }
    int length = horizontal_ ? content.GetWidth() : content.GetHeight();
    int gap = (std::min)(length, Pixels(divider_width_));
    int available = length - gap;
    int low = (std::max)(Pixels(first_min_), horizontal_ ? first->GetMinWidth() : first->GetMinHeight());
    int tail = (std::max)(Pixels(second_min_), horizontal_ ? second->GetMinWidth() : second->GetMinHeight());
    long long minimum = static_cast<long long>(low) + tail;
    int extent = minimum > available
        ? static_cast<int>(static_cast<long long>(available) * low / minimum)
        : (std::max)(low, (std::min)(available - tail, position_ < 0 ? available / 2 : Pixels(position_)));
    UiRect a = content, b = content;
    divider_ = content;
    if (horizontal_) {
        a.right = divider_.left = content.left + extent;
        b.left = divider_.right = a.right + gap;
    } else {
        a.bottom = divider_.top = content.top + extent;
        b.top = divider_.bottom = a.bottom + gap;
    }
    first->SetPos(a);
    second->SetPos(b);
    if (!previous.Equal(divider_)) Invalidate();
}

void SplitView::PaintChild(IRenderContext* render, const UiRect& clip)
{
    Box::PaintChild(render, clip);
    UiRect paint;
    if (!::IntersectRect(&paint, &divider_, &clip)) return;

    int across = horizontal_ ? divider_.GetWidth() : divider_.GetHeight();
    int along = horizontal_ ? divider_.GetHeight() : divider_.GetWidth();
    int midpoint = across / 2;
    bool highlighted = IsEnabled() && IsMouseEnabled() && (dragging_ || hovered_);
    if (highlighted) render->DrawColor(paint, dragging_ ? 0xffcce9da : 0xffe4f2e9);

    // The line and grip stay centered within the full divider hit target.
    int thickness = (std::min)(across, Pixels(highlighted ? 3 : 1));
    int length = highlighted ? (std::min)(along, Pixels(28)) : along;
    int start = midpoint - thickness / 2;
    int end = (along - length) / 2;
    UiRect line = horizontal_
        ? UiRect(divider_.left + start, divider_.top + end, divider_.left + start + thickness, divider_.top + end + length)
        : UiRect(divider_.left + end, divider_.top + start, divider_.left + end + length, divider_.top + start + thickness);
    DWORD color = highlighted ? (dragging_ ? 0xff17624e : 0xff649b82)
        : (divider_color_.empty() ? 0xffdce4e0 : GlobalManager::GetTextColor(divider_color_));
    if (::IntersectRect(&paint, &line, &clip)) render->DrawColor(paint, color);
}

void SplitView::HandleMessage(EventArgs& event)
{
    if (event.Type == kEventInternalKillFocus || !IsEnabled() || !IsMouseEnabled()) {
        if (dragging_ || hovered_) Invalidate();
        dragging_ = false;
        hovered_ = false;
    }
    if (event.pSender != this || !IsMouseEnabled() || !IsEnabled()) {
        Box::HandleMessage(event);
        return;
    }
    CPoint point = event.ptMouse;
    point.Offset(GetScrollOffset());
    bool on_divider = divider_.IsPointIn(point);
    if (event.Type == kEventMouseMove || event.Type == kEventMouseEnter || event.Type == kEventMouseLeave) {
        bool hovered = on_divider && event.Type != kEventMouseLeave;
        if (hovered_ != hovered) { hovered_ = hovered; Invalidate(); }
    }
    int coordinate = horizontal_ ? point.x : point.y;
    if (event.Type == kEventSetCursor && (on_divider || dragging_)) {
        ::SetCursor(::LoadCursor(nullptr, horizontal_ ? IDC_SIZEWE : IDC_SIZENS));
        return;
    }
    if ((event.Type == kEventMouseButtonDown || event.Type == kEventPointDown ||
         event.Type == kEventInternalDoubleClick) && on_divider) {
        drag_offset_ = coordinate - (horizontal_ ? divider_.left : divider_.top);
        dragging_ = true;
        Invalidate();
        return;
    }
    bool released = event.Type == kEventMouseButtonUp || event.Type == kEventPointUp;
    if (dragging_ && (released || event.Type == kEventMouseMove || event.Type == kEventPointMove)) {
        UiRect content = GetPaddingPos();
        int pixels = coordinate - (horizontal_ ? content.left : content.top) - drag_offset_;
        SetPosition((std::max)(0, Logical(pixels)));
        position_ = GetPosition(); // Persist the clamped drag position when the window grows.
        if (released) {
            dragging_ = false;
            hovered_ = event.Type == kEventMouseButtonUp && divider_.IsPointIn(point);
            Invalidate();
            if (m_pWindow) m_pWindow->SendNotify(this, kEventValueChange, position_);
        }
        return;
    }
    Box::HandleMessage(event);
}

}
