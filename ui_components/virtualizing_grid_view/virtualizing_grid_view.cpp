#include "stdafx.h"
#include "virtualizing_grid_view.h"
#include "../input_popup.h"
#include <algorithm>
#include <climits>

namespace ui {
namespace {

int ColumnsFor(int width, int minimum, int gap)
{
    return static_cast<int>((std::max)(1LL, (static_cast<long long>(width) + gap) / (minimum + gap)));
}

long long GridHeight(int count, int columns, int height, int gap)
{
    if (count == 0) return 0;
    const long long rows = 1 + (count - 1) / columns;
    return rows * (height + gap) - gap;
}

int Pixels(int logical)
{
    return DpiManager::GetInstance()->ScaleInt(logical);
}

// The native scrollbar is 32-bit. Leave room for client coordinates when the
// last row is positioned and map exceptionally tall collections onto its range.
constexpr int kMaximumExtent = INT_MAX / 2;

} // namespace

VirtualizingGridView::VirtualizingGridView()
    : ScrollableBox(new Layout), selection_color_(input_detail::SkinColor(input_detail::kAccent))
{
    SetMouseChildEnabled(false);
    EnableScrollBar(true, false);
    SetScrollBarFloat(false);
}

void VirtualizingGridView::SetItems(int count, BindItem bind)
{
    bind_ = std::move(bind);
    SetItemCount(count);
}

void VirtualizingGridView::SetItemCount(int count)
{
    count_ = (std::max)(0, count);
    const int previous = selected_;
    if (selected_ >= count_) selected_ = -1;
    Refresh();
    if (previous != selected_ && GetWindow())
        GetWindow()->SendNotify(this, kEventSelect, selected_, previous);
}

void VirtualizingGridView::Refresh()
{
    for (auto& slot : slots_) slot.index = -1;
    UpdateLayout();
}

void VirtualizingGridView::UpdateLayout()
{
    if (GetWindow() && !GetPos().IsRectEmpty()) SetPos(GetPos());
    Invalidate();
}

void VirtualizingGridView::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"itemwidth" || name == L"itemheight" || name == L"gap") {
        int& metric = name == L"itemwidth" ? item_width_ : name == L"itemheight" ? item_height_ : gap_;
        metric = (std::max)(name == L"gap" ? 0 : 1, (std::min)(65535, _wtoi(value.c_str())));
        UpdateLayout();
    } else if (name == L"itemtemplate") {
        if (template_path_ == value) return;
        template_path_ = value;
        template_builder_.reset();
        template_loaded_ = false;
        slots_.clear();
        UpdateLayout();
    } else if (name == L"selectioncolor") {
        selection_color_ = input_detail::SkinColor(value);
        Invalidate();
    } else if (name == L"itemcount") {
        SetItemCount(_wtoi(value.c_str()));
    } else {
        ScrollableBox::SetAttribute(name, value);
    }
}

void VirtualizingGridView::SetWindow(Window* window, Box* parent, bool init)
{
    if (GetWindow() != window) {
        slots_.clear();
        template_builder_.reset();
        template_loaded_ = false;
    }
    ScrollableBox::SetWindow(window, parent, init);
}

CSize VirtualizingGridView::CalcRequiredSize(const UiRect& available)
{
    viewport_ = available;
    int width = (std::max)(0, available.GetWidth());
    const int minimum = (std::max)(1, Pixels(item_width_));
    height_ = (std::max)(1, Pixels(item_height_));
    spacing_ = (std::max)(0, Pixels(gap_));
    columns_ = ColumnsFor(width, minimum, spacing_);
    content_height_ = GridHeight(count_, columns_, height_, spacing_);
    // Decide whether the bar is needed at the full width. Consulting its
    // previous visibility here would keep it present after growing the view.
    if (!GetScrollBarFloat() && GetVerticalScrollBar() && content_height_ > available.GetHeight()) {
        width = (std::max)(0, width - GetVerticalScrollBar()->GetFixedWidth());
        viewport_.right = viewport_.left + width;
        columns_ = ColumnsFor(width, minimum, spacing_);
        content_height_ = GridHeight(count_, columns_, height_, spacing_);
    }
    return CSize(width, static_cast<int>((std::min)(content_height_, static_cast<long long>(kMaximumExtent))));
}

void VirtualizingGridView::SetPos(UiRect rect)
{
    const int old_columns = columns_;
    const long long old_offset = ContentOffset();
    const long long old_stride = height_ + spacing_;
    const long long first = old_offset / old_stride * old_columns;
    const long long selection_top = selected_ < 0 ? -1 : selected_ / old_columns * old_stride;
    const bool selection_visible = selection_top >= old_offset &&
        selection_top + height_ <= old_offset + viewport_.GetHeight();
    ScrollableBox::SetPos(rect);
    if (old_columns != columns_ && first < count_ && old_offset > 0) {
        ScrollToOffset((first / columns_) * (height_ + spacing_) + old_offset % old_stride);
        if (selection_visible) EnsureVisible(selected_);
    }
    LayoutCards();
}

void VirtualizingGridView::SetScrollPos(CSize pos)
{
    ScrollableBox::SetScrollPos(pos);
    LayoutCards();
}

long long VirtualizingGridView::ContentOffset() const
{
    const int pos = GetScrollPos().cy;
    if (content_height_ <= kMaximumExtent) return pos;
    const int range = GetScrollRange().cy;
    return range <= 0 ? 0 : static_cast<long long>(
        static_cast<double>(pos) / range * (content_height_ - viewport_.GetHeight()) + 0.5);
}

void VirtualizingGridView::ScrollToOffset(long long target)
{
    const long long range = (std::max)(0LL, content_height_ - viewport_.GetHeight());
    if (range == 0) return;
    target = (std::max)(0LL, (std::min)(target, range));
    int pos = content_height_ <= kMaximumExtent ? static_cast<int>(target) : static_cast<int>(
        static_cast<double>(target) / range * GetScrollRange().cy + 0.5);
    SetScrollPosY(pos);
}

UiRect VirtualizingGridView::CardRect(int index) const
{
    const int column = index % columns_;
    const long long span = static_cast<long long>(viewport_.GetWidth()) + spacing_;
    const int left = viewport_.left + static_cast<int>(span * column / columns_);
    const int right = viewport_.left + static_cast<int>(span * (column + 1) / columns_) - spacing_;
    // ScrollableBox normally paints children at their logical position with
    // the DC origin shifted by the scrollbar offset. Use the same convention.
    const long long row_top = static_cast<long long>(index / columns_) * (height_ + spacing_);
    const int top = static_cast<int>(viewport_.top + row_top - ContentOffset() + GetScrollPos().cy);
    return UiRect(left, top, right, top + height_);
}

std::unique_ptr<Box> VirtualizingGridView::CreateCard()
{
    std::unique_ptr<Control> root;
    if (!template_path_.empty()) {
        if (!template_builder_) {
            template_builder_.reset(new WindowBuilder(GetWindow()));
            std::wstring path = GetWindow()->GetWindowResourcePath() + template_path_;
            root.reset(template_builder_->Create(path.c_str()));
            template_loaded_ = root != nullptr;
        } else if (template_loaded_) {
            root.reset(template_builder_->Create());
        }
    }
    if (!dynamic_cast<Box*>(root.get())) {
        auto box = new Box;
        auto label = new Label;
        label->SetName(L"title");
        label->SetTextPadding(UiRect(12, 0, 12, 0));
        box->Add(label);
        root.reset(box);
    }
    auto card = std::unique_ptr<Box>(static_cast<Box*>(root.release()));
    // Template part names are local to a recycled card. Initializing it
    // directly avoids inserting repeated names into Window::FindControl.
    card->SetWindow(GetWindow(), this, true);
    return card;
}

void VirtualizingGridView::LayoutCards()
{
    if (!GetWindow() || viewport_.IsRectEmpty() || count_ == 0) {
        slots_.clear();
        return;
    }
    if (!template_path_.empty() && template_skin_version_ != GlobalManager::GetSkinVersion()) {
        template_skin_version_ = GlobalManager::GetSkinVersion();
        template_builder_.reset();
        template_loaded_ = false;
        slots_.clear();
    }
    const int stride = height_ + spacing_;
    const long long rows = 1 + (static_cast<long long>(viewport_.GetHeight()) + stride - 1) / stride;
    const int capacity = static_cast<int>((std::min)(static_cast<long long>(count_), rows * columns_));
    const int first = static_cast<int>((std::min)(ContentOffset() / stride * columns_,
                                                 static_cast<long long>(count_ - capacity)));
    slots_.resize(capacity);
    for (int i = 0; i < capacity; ++i) {
        const int index = first + i;
        auto& slot = slots_[index % capacity];
        if (!slot.card) slot.card = CreateCard();
        if (slot.index != index) {
            slot.index = index;
            if (bind_) bind_(slot.card.get(), index);
            else if (auto label = dynamic_cast<Label*>(slot.card->FindSubControl(L"title")))
                label->SetText(std::to_wstring(index + 1));
        }
        slot.card->SetPos(CardRect(index));
    }
}

bool VirtualizingGridView::EnsureVisible(int index)
{
    if (index < 0 || index >= count_ || viewport_.IsRectEmpty()) return false;
    const long long top = static_cast<long long>(index / columns_) * (height_ + spacing_);
    const long long offset = ContentOffset();
    long long target = offset;
    if (top < offset || height_ > viewport_.GetHeight()) target = top;
    else if (top + height_ > offset + viewport_.GetHeight()) target = top + height_ - viewport_.GetHeight();
    if (target != offset) ScrollToOffset(target);
    return true;
}

bool VirtualizingGridView::SelectItem(int index, bool notify)
{
    if (index < -1 || index >= count_) return false;
    int previous = selected_;
    selected_ = index;
    EnsureVisible(index);
    if (previous != index) {
        Invalidate();
        if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventSelect, selected_, previous);
    }
    return true;
}

int VirtualizingGridView::HitItem(CPoint point) const
{
    if (!viewport_.IsPointIn(point)) return -1;
    point.y += GetScrollPos().cy;
    for (const auto& slot : slots_)
        if (slot.card && slot.card->GetPos().IsPointIn(point)) return slot.index;
    return -1;
}

UINT VirtualizingGridView::GetControlFlags() const
{
    return IsEnabled() && IsKeyboardEnabled() ? UIFLAG_TABSTOP : UIFLAG_DEFAULT;
}

void VirtualizingGridView::HandleMessage(EventArgs& event)
{
    if (IsEnabled() && IsMouseEnabled() && event.Type == kEventMouseButtonDown) {
        CPoint point(event.ptMouse);
        point.Offset(GetScrollOffset());
        const int index = HitItem(point);
        if (index >= 0) {
            SetFocus();
            SelectItem(index);
            return;
        }
    }
    if (IsEnabled() && IsKeyboardEnabled() && event.Type == kEventKeyDown && count_ > 0) {
        long long next = selected_;
        int page_rows = (std::max)(1, viewport_.GetHeight() / (height_ + spacing_));
        switch (event.chKey) {
        case VK_LEFT:  --next; break;
        case VK_RIGHT: ++next; break;
        case VK_UP:    next -= columns_; break;
        case VK_DOWN:  next += columns_; break;
        case VK_PRIOR: next -= static_cast<long long>(page_rows) * columns_; break;
        case VK_NEXT:  next += static_cast<long long>(page_rows) * columns_; break;
        case VK_HOME:  next = 0; break;
        case VK_END:   next = count_ - 1; break;
        default: ScrollableBox::HandleMessage(event); return;
        }
        if (selected_ < 0 && event.chKey != VK_END) next = 0;
        SelectItem(static_cast<int>((std::max)(0LL, (std::min)(next, static_cast<long long>(count_ - 1)))));
        return;
    }
    ScrollableBox::HandleMessage(event);
}

void VirtualizingGridView::PaintChild(IRenderContext* render, const UiRect& paint)
{
    UiRect visible;
    if (::IntersectRect(&visible, &viewport_, &paint)) {
        input_detail::EnsurePalette();
        AutoClip clip(render, visible);
        const int scroll = GetScrollPos().cy;
        const CPoint origin = render->OffsetWindowOrg(CPoint(0, scroll));
        visible.Offset(0, scroll);
        for (const auto& slot : slots_) {
            const UiRect rect = slot.card->GetPos();
            UiRect intersection;
            if (!::IntersectRect(&intersection, &visible, &rect)) continue;
            slot.card->AlphaPaint(render, visible);
            if (slot.index == selected_ && !selection_color_.empty()) {
                UiRect outline(rect);
                const int inset = (std::max)(1, Pixels(1));
                outline.Deflate(inset, inset);
                render->DrawRoundRect(outline, slot.card->GetBorderRound(), inset * 2,
                                      GlobalManager::GetTextColor(selection_color_));
            }
        }
        render->SetWindowOrg(origin);
    }
    ScrollableBox::PaintChild(render, paint);
}

void VirtualizingGridView::ClearImageCache()
{
    ScrollableBox::ClearImageCache();
    for (const auto& slot : slots_)
        if (slot.card) slot.card->ClearImageCache();
}

} // namespace ui
