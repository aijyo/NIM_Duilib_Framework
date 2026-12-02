#include "stock/ui_duilib.hpp"
#include <algorithm>
#include <ctime>
#include <iterator>
#include <stdexcept>

namespace stock::dui {
namespace {
std::wstring number(const std::optional<Decimal> &d) { return d ? Wide(d->str()) : L"—"; }
std::wstring stamp(Time at) {
    auto t = at / 1000000;
    int fraction = int(at % 1000000);
    if (fraction < 0) {
        --t;
        fraction += 1000000;
    }
    tm utc{};
    if (_gmtime64_s(&utc, &t) != 0)
        return std::to_wstring(at);
    wchar_t buf[32];
    swprintf_s(buf, L"%02d:%02d:%02d.%06d", utc.tm_hour, utc.tm_min, utc.tm_sec, fraction);
    return buf;
}
int order(const std::optional<Decimal> &a, const std::optional<Decimal> &b) {
    if (a && b)
        return compare(*a, *b);
    return int(bool(a)) - int(bool(b));
}
} // namespace
QuoteGrid::QuoteGrid() {
    SetColumns({{L"证券", 110},
                {L"名称", 120},
                {L"最新价", 92},
                {L"涨跌幅", 90},
                {L"行情 UTC", 150},
                {L"状态", 100}});
    SetProjectionReader([this](int i, int col) {
        const auto &r = rows_.at(i);
        switch (col) {
        case 0:
            return Wide(r.instrument);
        case 1:
            return r.name;
        case 2:
            return number(r.price);
        case 3:
            return r.change_percent
                       ? (r.change_percent->units > 0 ? L"+" : L"") + number(r.change_percent) + L"%"
                       : std::wstring(L"—");
        case 4:
            return stamp(r.time);
        default:
            return r.status;
        }
    });
    SetCellPresentation([this](int row, int col, const std::wstring &) {
        const auto &change = rows_.at(row).change_percent;
        DWORD color = 0;
        if (col == 3 && change && change->units)
            color = change->units > 0 ? 0xffb33a37 : 0xff14735e;
        return CellStyle{color, 0};
    });
}
void QuoteGrid::SetQuotes(std::vector<QuoteRow> rows) {
    if (rows.size() > size_t(MaxProjectedRows()))
        throw std::length_error("too many quote rows");
    std::set<std::string> keys;
    for (const auto &r : rows)
        if (r.instrument.empty() || !keys.insert(r.instrument).second)
            throw std::invalid_argument("missing or duplicate quote row key");
    Project(std::move(rows));
}
void QuoteGrid::Project(std::vector<QuoteRow> rows) {
    std::set<std::string> selected;
    for (int i : GetSelectedRows())
        if (i >= 0 && size_t(i) < rows_.size())
            selected.insert(rows_[i].instrument);
    const std::string focus = SelectedInstrument();
    if (sort_column_ >= 0) {
        std::stable_sort(rows.begin(), rows.end(), [this](const QuoteRow &a, const QuoteRow &b) {
            int result = 0;
            switch (sort_column_) {
            case 0:
                result = a.instrument.compare(b.instrument);
                break;
            case 1:
                result = a.name.compare(b.name);
                break;
            case 2:
                result = order(a.price, b.price);
                break;
            case 3:
                result = order(a.change_percent, b.change_percent);
                break;
            case 4:
                result = (a.time > b.time) - (a.time < b.time);
                break;
            case 5:
                result = a.status.compare(b.status);
                break;
            }
            if (!result)
                return a.instrument < b.instrument;
            return ascending_ ? result < 0 : result > 0;
        });
    }
    rows_ = std::move(rows);
    std::vector<int> indices;
    int focused = -1;
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (selected.count(rows_[i].instrument))
            indices.push_back(int(i));
        if (focus == rows_[i].instrument)
            focused = int(i);
    }
    RefreshProjectedRows(int(rows_.size()), &indices, focused, focused);
    UpdateVisible();
}
void QuoteGrid::SortByColumn(int column) {
    if (column < 0 || column >= 6)
        return;
    ascending_ = sort_column_ != column || !ascending_;
    sort_column_ = column;
    Project(rows_);
    NotifySorted(column, ascending_);
}
std::string QuoteGrid::SelectedInstrument() const {
    int i = GetFocusedRow();
    if (i < 0)
        i = GetFirstSelectedRow();
    return i >= 0 && size_t(i) < rows_.size() ? rows_[i].instrument : std::string();
}
std::vector<std::vector<std::wstring>> QuoteGrid::VisibleText() const {
    std::vector<int> columns;
    std::vector<std::vector<std::wstring>> result(1);
    for (int c : GetColumnOrder()) {
        if (GetVisibleCellRect(-1, c).IsRectEmpty())
            continue;
        columns.push_back(c);
        result.front().push_back(GetColumns().at(c).title);
    }
    const int top = GetCellRect(-1, 0).bottom;
    for (int i = RowAt(top); i >= 0 && i < GetRowCount(); ++i) {
        const auto cell = GetCellRect(i, 0);
        if (RowAt((std::max)(int(cell.top), top)) != i)
            break;
        result.emplace_back();
        for (int c : columns)
            result.back().push_back(GetCellText(i, c));
    }
    return result;
}
void QuoteGrid::SetVisibleListener(VisibleChanged listener) {
    if (visible_changed_ && !visible_.empty())
        visible_changed_({}, visible_);
    visible_changed_ = std::move(listener);
    visible_.clear();
    UpdateVisible();
}
void QuoteGrid::SetPos(ui::UiRect rc) {
    DataGrid::SetPos(rc);
    UpdateVisible();
}
void QuoteGrid::SetScrollPos(ui::CSize pos) {
    DataGrid::SetScrollPos(pos);
    UpdateVisible();
}
void QuoteGrid::SetVisible(bool visible) {
    DataGrid::SetVisible(visible);
    UpdateVisible();
}
void QuoteGrid::SetInternVisible(bool visible) {
    DataGrid::SetInternVisible(visible);
    UpdateVisible();
}
void QuoteGrid::UpdateVisible() {
    if (!visible_changed_)
        return;
    std::set<std::string> next, added, removed;
    if (!GetPos().IsRectEmpty() && IsVisible()) {
        const int top = GetCellRect(-1, 0).bottom;
        const int first = RowAt(top);
        for (int i = first; i >= 0 && size_t(i) < rows_.size(); ++i) {
            const auto cell = GetCellRect(i, 0);
            if (RowAt((std::max)(int(cell.top), top)) != i)
                break;
            next.insert(rows_[i].instrument);
        }
    }
    std::set_difference(next.begin(), next.end(), visible_.begin(), visible_.end(),
                        std::inserter(added, added.end()));
    std::set_difference(visible_.begin(), visible_.end(), next.begin(), next.end(),
                        std::inserter(removed, removed.end()));
    visible_.swap(next);
    if (!added.empty() || !removed.empty())
        visible_changed_(added, removed);
}
DepthGrid::DepthGrid() {
    SetColumns({{L"档", 44}, {L"买价", 84}, {L"买量", 76}, {L"卖价", 84}, {L"卖量", 76}});
}
void DepthGrid::Present(const Book &book) {
    const auto count = (std::max)(book.bids.size(), book.asks.size());
    if (count > size_t(MaxProjectedRows()))
        throw std::length_error("too many book levels");
    SetVirtualRows(int(count), [book](int i, int c) {
        if (!c)
            return std::to_wstring(i + 1);
        const auto &levels = c <= 2 ? book.bids : book.asks;
        if (size_t(i) >= levels.size())
            return std::wstring(L"—");
        return Wide((c % 2 ? levels[i].price : levels[i].volume).str());
    });
}
TradesGrid::TradesGrid() {
    SetColumns({{L"成交 UTC", 148}, {L"价格", 80}, {L"数量", 70}, {L"方向", 74}, {L"成交 ID", 116}});
}
void TradesGrid::Present(const std::vector<Trade> &trades) {
    if (trades.size() > size_t(MaxProjectedRows()))
        throw std::length_error("too many trades");
    SetVirtualRows(int(trades.size()), [trades](int i, int c) {
        const auto &t = trades[trades.size() - 1 - size_t(i)];
        switch (c) {
        case 0:
            return stamp(t.time);
        case 1:
            return Wide(t.price.str());
        case 2:
            return Wide(t.volume.str());
        case 3:
            if (t.side == "buy")
                return std::wstring(L"买入");
            if (t.side == "sell")
                return std::wstring(L"卖出");
            return t.side.empty() ? std::wstring(L"—") : Wide(t.side);
        default:
            return Wide(t.id);
        }
    });
}
ui::Control *CreateControl(const std::wstring &name) {
    if (name == L"MarketChart")
        return new MarketChart;
    if (name == L"QuoteGrid")
        return new QuoteGrid;
    if (name == L"DepthGrid")
        return new DepthGrid;
    if (name == L"TradesGrid")
        return new TradesGrid;
    return nullptr;
}
} // namespace stock::dui
