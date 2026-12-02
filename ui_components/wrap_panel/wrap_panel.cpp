#include "stdafx.h"
#include "wrap_panel.h"
#include <climits>

namespace ui {
namespace {

int Dimension(long long value)
{
    return static_cast<int>((std::max)(0LL, (std::min)(value, static_cast<long long>(INT_MAX))));
}

int Limit(int value, int minimum, int maximum)
{
    value = (std::max)(value, (std::max)(0, minimum));
    return maximum < 0 ? value : (std::min)(value, maximum);
}

class WrapLayout : public Layout {
public:
    CSize ArrangeChild(const std::vector<Control*>& items, UiRect rect) override
    {
        return Flow(items, CSize(rect.GetWidth(), rect.GetHeight()), &rect);
    }

    CSize AjustSizeByChild(const std::vector<Control*>& items, CSize available) override
    {
        if (m_pOwner->GetFixedWidth() >= 0)
            available.cx = m_pOwner->GetFixedWidth() - m_rcPadding.left - m_rcPadding.right;
        CSize size = Flow(items, available, nullptr);
        return CSize(Dimension(static_cast<long long>(size.cx) + m_rcPadding.left + m_rcPadding.right),
                     Dimension(static_cast<long long>(size.cy) + m_rcPadding.top + m_rcPadding.bottom));
    }

private:
    struct Cell { Control* child; int x, width, height; UiRect margin; };

    CSize Flow(const std::vector<Control*>& items, CSize available, const UiRect* bounds)
    {
        const int width = Dimension(available.cx);
        const int gap = (std::max)(0, m_iChildMargin);
        std::vector<Cell> row;
        int rowWidth = 0, rowHeight = 0, y = 0, widest = 0;
        auto finishRow = [&]() {
            widest = (std::max)(widest, rowWidth);
            if (bounds) {
                for (const auto& cell : row) {
                    const int x = bounds->left + cell.x + cell.margin.left;
                    const int heightRoom = Dimension(static_cast<long long>(rowHeight) - cell.margin.top - cell.margin.bottom);
                    const int h = cell.height == DUI_LENGTH_STRETCH
                        ? Limit(heightRoom, cell.child->GetMinHeight(), cell.child->GetMaxHeight()) : cell.height;
                    int top = bounds->top + y + cell.margin.top;
                    if (cell.child->GetVerAlignType() == kVerAlignBottom) top += heightRoom - h;
                    if (cell.child->GetVerAlignType() == kVerAlignCenter) top += (heightRoom - h) / 2;
                    cell.child->SetPos(UiRect(x, top, x + cell.width, top + h));
                }
            }
            y = Dimension(static_cast<long long>(y) + rowHeight);
            row.clear();
            rowWidth = rowHeight = 0;
        };

        for (auto child : items) {
            if (!child->IsVisible()) continue;
            if (child->IsFloat()) {
                if (bounds) SetFloatPos(child, *bounds);
                continue;
            }
            const UiRect margin = child->GetMargin();
            const int room = Dimension(static_cast<long long>(width) - margin.left - margin.right);
            CSize desired = child->EstimateSize(CSize(room, available.cy));
            const int w = Limit(desired.cx == DUI_LENGTH_STRETCH ? room : desired.cx,
                                child->GetMinWidth(), child->GetMaxWidth());
            const int occupied = Dimension(static_cast<long long>(w) + margin.left + margin.right);
            if (!row.empty() && static_cast<long long>(rowWidth) + gap + occupied > width) {
                finishRow();
                y = Dimension(static_cast<long long>(y) + gap);
            }
            if (child->GetFixedHeight() == DUI_LENGTH_AUTO && room != w)
                desired = child->EstimateSize(CSize(w, available.cy));
            const int h = desired.cy == DUI_LENGTH_STRETCH ? DUI_LENGTH_STRETCH
                : Limit(desired.cy, child->GetMinHeight(), child->GetMaxHeight());
            const int x = Dimension(static_cast<long long>(rowWidth) + (row.empty() ? 0 : gap));
            row.push_back({child, x, w, h, margin});
            rowWidth = Dimension(static_cast<long long>(x) + occupied);
            rowHeight = (std::max)(rowHeight, Dimension(static_cast<long long>(
                h == DUI_LENGTH_STRETCH ? (std::max)(0, child->GetMinHeight()) : h) + margin.top + margin.bottom));
        }
        if (!row.empty()) finishRow();
        return CSize(widest, y);
    }
};
} // namespace

WrapPanel::WrapPanel() : Box(new WrapLayout)
{
    SetFixedHeight(DUI_LENGTH_AUTO);
}

CSize WrapPanel::EstimateSize(CSize available)
{
    if (available.cx != lastAvailable_.cx || available.cy != lastAvailable_.cy) {
        SetReEstimateSize(true);
        lastAvailable_ = available;
    }
    return Box::EstimateSize(available);
}

} // namespace ui
