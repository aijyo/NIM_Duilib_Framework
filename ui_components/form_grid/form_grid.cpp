#include "stdafx.h"
#include "form_grid.h"
#include <cerrno>
#include <climits>
#include <cmath>

namespace ui {
namespace {

enum LengthMode { Fixed, Content, Star };
struct Track {
    LengthMode mode;
    int value;
};

bool ReadNumber(const std::wstring& text, int& value)
{
    wchar_t* end = nullptr;
    errno = 0;
    long number = wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end || errno == ERANGE || number < 0) return false;
    value = static_cast<int>(number);
    return true;
}

bool ParseTracks(const std::wstring& text, std::vector<Track>& tracks)
{
    std::vector<Track> result;
    size_t start = 0;
    for (;;) {
        size_t comma = text.find(L',', start);
        std::wstring token = text.substr(start, comma - start);
        size_t first = token.find_first_not_of(L" \t");
        if (first == std::wstring::npos) return false;
        token = token.substr(first, token.find_last_not_of(L" \t") - first + 1);
        Track track = { Fixed, 0 };
        if (token == L"auto") track.mode = Content;
        else if (token.back() == L'*') {
            track.mode = Star;
            track.value = 1;
            if (token.size() > 1 && (!ReadNumber(token.substr(0, token.size()-1), track.value) || !track.value))
                return false;
        } else if (!ReadNumber(token, track.value)) return false;
        result.push_back(track);
        if (comma == std::wstring::npos) break;
        start = comma + 1;
    }
    tracks.swap(result);
    return true;
}

struct Placement {
    Control* control;
    int row, column, rows, columns;
};

// Reserve the named cells first, then flow plain children through the free cells.
std::vector<Placement> Place(const std::vector<Control*>& items, int rows, int columns)
{
    std::vector<Placement> placed;
    std::vector<Control*> pending;
    for (Control* item : items) {
        if (!item->IsVisible() || item->IsFloat()) continue;
        GridCell* cell = dynamic_cast<GridCell*>(item);
        if (cell) {
            int row = cell->GetRow(), column = cell->GetColumn();
            if (row >= rows || column >= columns) continue;
            Placement p = {item, row, column, (std::min)(rows-row,cell->GetRowSpan()),
                               (std::min)(columns-column,cell->GetColumnSpan())};
            placed.push_back(p);
        } else pending.push_back(item);
    }
    const size_t reserved = placed.size();
    int r = 0, c = 0;
    for (Control* item : pending) {
        while (r < rows) {
            int next = c;
            for (size_t i = 0; i < reserved; ++i) {
                const Placement& p = placed[i];
                if (r >= p.row && r < p.row+p.rows && c >= p.column && c < p.column+p.columns)
                    next = (std::max)(next, p.column+p.columns);
            }
            bool free = next == c;
            if (free) {
                Placement p = {item,r,c,1,1};
                placed.push_back(p);
                ++next;
            }
            c = next;
            if (c == columns) { ++r; c = 0; }
            if (free) break;
        }
    }
    return placed;
}

int Dimension(long long value)
{
    return static_cast<int>((std::min)(static_cast<long long>(INT_MAX), (std::max)(0LL, value)));
}

struct Axis {
    const std::vector<Track>& tracks;
    std::vector<int> sizes;
    int gap;

    Axis(const std::vector<Track>& definitions, int spacing)
        : tracks(definitions), sizes(definitions.size(), 0), gap(spacing)
    {
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].mode != Fixed) continue;
            sizes[i] = tracks[i].value;
            DpiManager::GetInstance()->ScaleInt(sizes[i]);
        }
    }

    int Length(int first, int count) const
    {
        long long size = static_cast<long long>((std::max)(0, count-1)) * gap;
        for (int i = first; i < first+count; ++i) size += sizes[i];
        return Dimension(size);
    }

    void Allocate(int first, int count, LengthMode mode, int extra)
    {
        long long weight = 0;
        for (int i = first; i < first+count; ++i)
            if (tracks[i].mode == mode) weight += mode == Star ? tracks[i].value : 1;
        for (int i = first; i < first+count && weight > 0; ++i) {
            if (tracks[i].mode != mode) continue;
            int share = mode == Star ? tracks[i].value : 1;
            int delta = static_cast<int>(static_cast<long long>(extra) * share / weight);
            sizes[i] += delta;
            extra -= delta;
            weight -= share;
        }
    }

    void Fit(int first, int count, int desired, bool intrinsic)
    {
        int deficit = desired - Length(first, count);
        if (deficit <= 0) return;
        for (int i = first; i < first+count; ++i) {
            if (tracks[i].mode == Star) {
                if (intrinsic) Allocate(first, count, Star, deficit);
                return;
            }
        }
        Allocate(first, count, Content, deficit);
    }

    void Fill(int available)
    {
        int count = static_cast<int>(sizes.size());
        Allocate(0, count, Star, (std::max)(0, available-Length(0, count)));
    }

    // An auto-sized grid must still leave space for the other weighted tracks.
    // For example, a 60px item in the first of "*,2*" needs a 180px grid.
    void ResolveStars(int available, bool intrinsic)
    {
        if (!intrinsic) {
            Fill(available);
            return;
        }
        long long totalWeight = 0;
        for (const auto& track : tracks)
            if (track.mode == Star) totalWeight += track.value;
        int required = 0;
        for (size_t i = 0; i < sizes.size(); ++i) {
            if (tracks[i].mode != Star) continue;
            const long double share = static_cast<long double>(sizes[i]) * totalWeight / tracks[i].value;
            const int extent = static_cast<int>(std::ceil((std::min)(share, static_cast<long double>(INT_MAX))));
            required = (std::max)(required, extent);
            sizes[i] = 0;
        }
        Allocate(0, static_cast<int>(sizes.size()), Star, required);
    }
    std::vector<int> Offsets() const
    {
        std::vector<int> offsets(sizes.size(), 0);
        for (size_t i = 1; i < sizes.size(); ++i)
            offsets[i] = Dimension(static_cast<long long>(offsets[i-1]) + sizes[i-1] + gap);
        return offsets;
    }
};

CSize Desired(Control* item, CSize available)
{
    UiRect margin = item->GetMargin();
    available.cx = Dimension(static_cast<long long>(available.cx) - margin.left - margin.right);
    available.cy = Dimension(static_cast<long long>(available.cy) - margin.top - margin.bottom);
    GridCell* cell = dynamic_cast<GridCell*>(item);
    CSize size = cell ? cell->MeasureContent(available) : item->EstimateSize(available);
    size.cx = (std::max)(static_cast<int>(size.cx), item->GetMinWidth());
    size.cy = (std::max)(static_cast<int>(size.cy), item->GetMinHeight());
    if (item->GetMaxWidth() >= 0) size.cx = (std::min)(static_cast<int>(size.cx),item->GetMaxWidth());
    if (item->GetMaxHeight() >= 0) size.cy = (std::min)(static_cast<int>(size.cy),item->GetMaxHeight());
    return CSize(Dimension(static_cast<long long>(size.cx)+margin.left+margin.right),
                 Dimension(static_cast<long long>(size.cy)+margin.top+margin.bottom));
}

class FormLayout : public Layout {
public:
    FormLayout() : columns(1, Track{Star, 1}), rows(1, Track{Star, 1}) {}
    std::vector<Track> columns, rows;

    CSize ArrangeChild(const std::vector<Control*>& items, UiRect rc) override
    {
        return Compute(items, CSize(rc.GetWidth(), rc.GetHeight()), &rc);
    }
    CSize AjustSizeByChild(const std::vector<Control*>& items, CSize available) override
    {
        if (m_pOwner->GetFixedWidth() >= 0)
            available.cx = m_pOwner->GetFixedWidth() - m_rcPadding.left - m_rcPadding.right;
        CSize size = Compute(items, available, nullptr);
        size.cx += m_rcPadding.left + m_rcPadding.right;
        size.cy += m_rcPadding.top + m_rcPadding.bottom;
        return size;
    }
private:
    CSize Compute(const std::vector<Control*>& items, CSize available, const UiRect* bounds)
    {
        int nr = static_cast<int>(rows.size()), nc = static_cast<int>(columns.size());
        std::vector<Placement> cells = Place(items, nr, nc);
        Axis x(columns, m_iChildMargin), y(rows, m_iChildMargin);
        const bool intrinsicX = !bounds && m_pOwner->GetFixedWidth() == DUI_LENGTH_AUTO;
        const bool intrinsicY = !bounds && m_pOwner->GetFixedHeight() == DUI_LENGTH_AUTO;
        std::stable_sort(cells.begin(), cells.end(), [](const Placement& a, const Placement& b) {
            return a.columns < b.columns;
        });
        for (const auto& cell : cells)
            x.Fit(cell.column, cell.columns, Desired(cell.control, available).cx, intrinsicX);
        x.ResolveStars((std::max)(0L, available.cx), intrinsicX);
        std::stable_sort(cells.begin(), cells.end(), [](const Placement& a, const Placement& b) {
            return a.rows < b.rows;
        });
        for (const auto& cell : cells) {
            CSize space(x.Length(cell.column,cell.columns), available.cy);
            y.Fit(cell.row, cell.rows, Desired(cell.control, space).cy, intrinsicY);
        }
        y.ResolveStars((std::max)(0L, available.cy), intrinsicY);
        if (bounds) {
            auto left = x.Offsets(), top = y.Offsets();
            std::set<Control*> positioned;
            for (const auto& cell : cells) {
                int x0 = bounds->left + left[cell.column], y0 = bounds->top + top[cell.row];
                SetFloatPos(cell.control, UiRect(x0, y0, x0+x.Length(cell.column,cell.columns),
                                                 y0+y.Length(cell.row,cell.rows)));
                positioned.insert(cell.control);
            }
            for (Control* item : items) {
                if (!item->IsVisible()) continue;
                if (item->IsFloat()) SetFloatPos(item, *bounds);
                else if (!positioned.count(item)) item->SetPos(UiRect());
            }
        }
        return CSize(x.Length(0,nc), y.Length(0,nr));
    }
};
} // namespace

GridCell::GridCell() : row_(0), column_(0), rowSpan_(1), columnSpan_(1) {}

void GridCell::SetPlacement(int row, int column, int rowSpan, int columnSpan)
{
    if (row < 0 || column < 0 || rowSpan < 1 || columnSpan < 1) return;
    row_ = row;
    column_ = column;
    rowSpan_ = rowSpan;
    columnSpan_ = columnSpan;
    if (GetParent()) GetParent()->Arrange();
}

CSize GridCell::MeasureContent(CSize available)
{
    UiRect pad = GetLayout()->GetPadding();
    available.cx = (std::max)(0L, available.cx-pad.left-pad.right);
    available.cy = (std::max)(0L, available.cy-pad.top-pad.bottom);
    CSize size = GetLayout()->AjustSizeByChild(m_items, available);
    if (GetFixedWidth() >= 0) size.cx = GetFixedWidth();
    if (GetFixedHeight() >= 0) size.cy = GetFixedHeight();
    return size;
}

void GridCell::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name != L"row" && name != L"column" && name != L"rowspan" && name != L"colspan") {
        Box::SetAttribute(name,value);
        return;
    }
    int n;
    if (!ReadNumber(value,n)) return;
    SetPlacement(name == L"row" ? n : row_, name == L"column" ? n : column_,
                 name == L"rowspan" ? n : rowSpan_, name == L"colspan" ? n : columnSpan_);
}

FormGrid::FormGrid() : Box(new FormLayout) {}

CSize FormGrid::EstimateSize(CSize available)
{
    if (available.cx != lastAvailable_.cx || available.cy != lastAvailable_.cy) {
        SetReEstimateSize(true);
        lastAvailable_ = available;
    }
    return Box::EstimateSize(available);
}

bool FormGrid::SetColumns(const std::wstring& value)
{
    if (!ParseTracks(value, static_cast<FormLayout*>(GetLayout())->columns)) return false;
    Arrange();
    return true;
}

bool FormGrid::SetRows(const std::wstring& value)
{
    if (!ParseTracks(value, static_cast<FormLayout*>(GetLayout())->rows)) return false;
    Arrange();
    return true;
}

void FormGrid::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"columns") SetColumns(value);
    else if (name == L"rows") SetRows(value);
    else Box::SetAttribute(name,value);
}

} // namespace ui
