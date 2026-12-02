#include "stdafx.h"
#include "panel_layouts.h"
#include <climits>
#include <cmath>

namespace ui {
namespace {

int Length(long long n) { return static_cast<int>((std::max)(0LL, (std::min)(n, static_cast<long long>(INT_MAX)))); }

bool InLayout(Control* item) { return item->IsVisible() && !item->IsFloat(); }

CSize OuterSize(Control* child, CSize available)
{
    const UiRect margin = child->GetMargin();
    const int mx = margin.left + margin.right, my = margin.top + margin.bottom;
    const CSize desired = child->EstimateSize(CSize(Length(available.cx - mx), Length(available.cy - my)));
    auto dimension = [](int value, int minimum, int maximum, int margin) {
        int size = (std::max)(value, minimum);
        if (maximum >= 0) size = (std::min)(size, maximum);
        return Length(static_cast<long long>(size) + margin);
    };
    return CSize(dimension(desired.cx, child->GetMinWidth(), child->GetMaxWidth(), mx),
                 dimension(desired.cy, child->GetMinHeight(), child->GetMaxHeight(), my));
}

CSize WithPadding(CSize size, UiRect padding)
{
    return CSize(Length(static_cast<long long>(size.cx) + padding.left + padding.right),
                 Length(static_cast<long long>(size.cy) + padding.top + padding.bottom));
}

CSize ContentRoom(Box* panel, CSize available, UiRect padding)
{
    if (panel->GetFixedWidth() >= 0) available.cx = panel->GetFixedWidth() - padding.left - padding.right;
    if (panel->GetFixedHeight() >= 0) available.cy = panel->GetFixedHeight() - padding.top - padding.bottom;
    return CSize(Length(available.cx), Length(available.cy));
}

void CheckRoom(Box* panel, CSize& last, CSize next)
{
    if (next.cx != last.cx || next.cy != last.cy) {
        panel->SetReEstimateSize(true);
        last = next;
    }
}

class DockLayout : public Layout {
public:
    CSize ArrangeChild(const std::vector<Control*>& children, UiRect bounds) override {
        return Dock(children, bounds, true);
    }
    CSize AjustSizeByChild(const std::vector<Control*>& children, CSize room) override {
        room = ContentRoom(m_pOwner, room, m_rcPadding);
        return WithPadding(Dock(children, UiRect(0, 0, room.cx, room.cy), false), m_rcPadding);
    }
private:
    CSize Dock(const std::vector<Control*>& children, UiRect bounds, bool arrange)
    {
        UiRect remaining = bounds;
        int left = 0, top = 0, width = 0, height = 0;
        auto count = std::count_if(children.begin(), children.end(), InLayout);
        for (Control* child : children) {
            if (!child->IsVisible()) continue;
            if (child->IsFloat()) {
                if (arrange) SetFloatPos(child, bounds);
                continue;
            }
            const bool last = --count == 0;
            const auto pane = dynamic_cast<DockPane*>(child);
            const DockSide side = pane ? pane->GetDock() : DockSide::Left;
            const CSize size = OuterSize(child, CSize(remaining.GetWidth(), remaining.GetHeight()));
            width = (std::max)(width, Length(static_cast<long long>(left) + size.cx));
            height = (std::max)(height, Length(static_cast<long long>(top) + size.cy));
            UiRect slot = remaining;
            if (!last || !static_cast<DockPanel*>(m_pOwner)->GetLastChildFill()) {
                const int gap = last ? 0 : Length(m_iChildMargin);
                if (side == DockSide::Left || side == DockSide::Right) {
                    const int room = Length(remaining.GetWidth());
                    const int strip = (std::min<int>)(room, size.cx);
                    const int used = Length(static_cast<long long>(size.cx) + gap);
                    if (side == DockSide::Left) {
                        slot.right = slot.left + strip;
                        remaining.left += (std::min)(room, used);
                    } else {
                        slot.left = slot.right - strip;
                        remaining.right -= (std::min)(room, used);
                    }
                    left = Length(static_cast<long long>(left) + used);
                } else {
                    const int room = Length(remaining.GetHeight());
                    const int strip = (std::min<int>)(room, size.cy);
                    const int used = Length(static_cast<long long>(size.cy) + gap);
                    if (side == DockSide::Top) {
                        slot.bottom = slot.top + strip;
                        remaining.top += (std::min)(room, used);
                    } else {
                        slot.top = slot.bottom - strip;
                        remaining.bottom -= (std::min)(room, used);
                    }
                    top = Length(static_cast<long long>(top) + used);
                }
            }
            if (arrange) SetFloatPos(child, slot);
        }
        return CSize(width, height);
    }
};

int CeilDivide(int value, int divisor) { return value / divisor + (value % divisor != 0); }

struct GridAxis {
    int origin, cells, gap, space;
    GridAxis(int start, int length, int count, int spacing) : origin(start), cells(count) {
        length = Length(length);
        gap = cells <= 1 ? 0 : (std::min)(Length(spacing), length / (cells - 1));
        space = length - gap * (cells - 1);
    }
    int Edge(int i) const { return static_cast<int>(static_cast<long long>(i) * space / cells); }
    int Start(int i) const { return origin + Edge(i) + i * gap; }
    int End(int i) const { return origin + Edge(i + 1) + i * gap; }
};

class UniformLayout : public Layout {
public:
    CSize ArrangeChild(const std::vector<Control*>& children, UiRect bounds) override {
        return Grid(children, bounds, true);
    }
    CSize AjustSizeByChild(const std::vector<Control*>& children, CSize room) override {
        room = ContentRoom(m_pOwner, room, m_rcPadding);
        return WithPadding(Grid(children, UiRect(0, 0, room.cx, room.cy), false), m_rcPadding);
    }
private:
    CSize Grid(const std::vector<Control*>& children, UiRect bounds, bool arrange)
    {
        auto panel = static_cast<UniformGrid*>(m_pOwner);
        const int count = Length(std::count_if(children.begin(), children.end(), InLayout));
        int rows = panel->GetRows(), cols = panel->GetColumns();
        if (!rows && !cols) rows = cols = (std::max)(1, static_cast<int>(std::ceil(std::sqrt(double(count)))));
        else if (!cols) cols = (std::max)(1, CeilDivide(count, rows));
        rows = (std::max)((std::max)(rows, 1), CeilDivide(count, cols));
        GridAxis x(bounds.left, bounds.GetWidth(), cols, m_iChildMargin);
        GridAxis y(bounds.top, bounds.GetHeight(), rows, m_iChildMargin);
        int i = 0, width = 0, height = 0;
        for (Control* child : children) {
            if (!child->IsVisible()) continue;
            if (child->IsFloat()) {
                if (arrange) SetFloatPos(child, bounds);
                continue;
            }
            const int col = i % cols, row = i / cols;
            UiRect slot(x.Start(col), y.Start(row), x.End(col), y.End(row));
            if (arrange) SetFloatPos(child, slot);
            else {
                CSize size = OuterSize(child, CSize(slot.GetWidth(), slot.GetHeight()));
                width = (std::max<int>)(width, size.cx);
                height = (std::max<int>)(height, size.cy);
            }
            ++i;
        }
        if (!count) return CSize(0, 0);
        if (arrange) return CSize(bounds.GetWidth(), bounds.GetHeight());
        const long long gap = Length(m_iChildMargin);
        return CSize(Length(static_cast<long long>(width) * cols + (cols - 1) * gap),
                     Length(static_cast<long long>(height) * rows + (rows - 1) * gap));
    }
};
} // namespace

void DockPane::SetDock(DockSide side) {
    if (side_ != side) {
        side_ = side;
        ArrangeAncestor();
    }
}
void DockPane::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name != L"dock") Box::SetAttribute(name, value);
    else if (value == L"left") SetDock(DockSide::Left);
    else if (value == L"right") SetDock(DockSide::Right);
    else if (value == L"top") SetDock(DockSide::Top);
    else if (value == L"bottom") SetDock(DockSide::Bottom);
}
DockPanel::DockPanel() : Box(new DockLayout) {}
void DockPanel::SetLastChildFill(bool fill) {
    if (fill_ != fill) { fill_ = fill; Arrange(); }
}
void DockPanel::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"lastchildfill") SetLastChildFill(value == L"true");
    else Box::SetAttribute(name, value);
}
CSize DockPanel::EstimateSize(CSize available) {
    CheckRoom(this, lastAvailable_, available);
    return Box::EstimateSize(available);
}

UniformGrid::UniformGrid() : Box(new UniformLayout) {}
void UniformGrid::SetDimensions(int rows, int columns) {
    rows = Length(rows);
    columns = Length(columns);
    if (rows_ != rows || columns_ != columns) {
        rows_ = rows;
        columns_ = columns;
        Arrange();
    }
}
void UniformGrid::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"rows") SetDimensions(_wtoi(value.c_str()), columns_);
    else if (name == L"columns") SetDimensions(rows_, _wtoi(value.c_str()));
    else Box::SetAttribute(name, value);
}
CSize UniformGrid::EstimateSize(CSize available) {
    CheckRoom(this, lastAvailable_, available);
    return Box::EstimateSize(available);
}

} // namespace ui
