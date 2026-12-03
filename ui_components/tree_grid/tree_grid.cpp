#include "stdafx.h"
#include "tree_grid.h"

namespace ui {
TreeGrid::TreeGrid()
{
    SetColumns({{L"Name", 200}});
    SetProjectionReader([this](int row, int column) {
        const auto& cells = nodes_[visible_[row]].cells;
        return static_cast<size_t>(column) < cells.size() ? cells[column] : std::wstring();
    });
}

int TreeGrid::Find(const std::wstring& key) const
{
    auto it = indices_.find(key);
    return it == indices_.end() ? -1 : it->second;
}

std::wstring TreeGrid::GetKeyAtRow(int row) const
{
    return row >= 0 && static_cast<size_t>(row) < visible_.size() ? nodes_[visible_[row]].key : std::wstring();
}

int TreeGrid::GetRowForKey(const std::wstring& key) const
{
    int index = Find(key);
    return index < 0 ? -1 : rows_[index];
}

std::set<std::wstring> TreeGrid::GetSelectedKeys() const
{
    auto keys = hidden_.keys;
    for (int row : GetSelectedRows()) keys.insert(GetKeyAtRow(row));
    return keys;
}

TreeGrid::Selection TreeGrid::SaveSelection() const
{
    Selection state;
    state.keys = GetSelectedKeys();
    state.focus = hidden_.focus.empty() ? GetKeyAtRow(GetFocusedRow()) : hidden_.focus;
    state.anchor = hidden_.anchor.empty() ? GetKeyAtRow(GetAnchorRow()) : hidden_.anchor;
    return state;
}

void TreeGrid::OnSelecting(bool ctrl, bool shift)
{
    if (!ctrl) hidden_.keys.clear();
    hidden_.focus.clear();
    if (!shift) hidden_.anchor.clear();
}

bool TreeGrid::SetNodes(std::vector<Node> nodes)
{
    if (nodes.size() > static_cast<size_t>(MaxProjectedRows())) return false;
    const int n = static_cast<int>(nodes.size());
    std::unordered_map<std::wstring, int> keys;
    std::vector<std::vector<int>> children(nodes.size() + 1);
    for (int i = 0; i < n; ++i) {
        if (nodes[i].key.empty() || !keys.emplace(nodes[i].key, i).second) return false;
        const int old = Find(nodes[i].key);
        if (old >= 0) nodes[i].expanded = nodes_[old].expanded;
    }
    for (int i = 0; i < n; ++i) {
        int parent = n;
        if (!nodes[i].parent.empty()) {
            auto it = keys.find(nodes[i].parent);
            if (it == keys.end()) return false;
            parent = it->second;
        }
        children[parent].push_back(i);
    }
    // Each node has exactly one parent. All nodes are reachable from the roots iff no cycle exists.
    std::vector<int> pending = children.back();
    for (size_t i = 0; i < pending.size(); ++i) {
        const auto& descendants = children[pending[i]];
        pending.insert(pending.end(), descendants.begin(), descendants.end());
    }
    if (pending.size() != nodes.size()) return false;

    auto selection = SaveSelection();
    nodes_ = std::move(nodes);
    children_ = std::move(children);
    indices_ = std::move(keys);
    SortSiblings();
    Rebuild(selection);
    return true;
}

void TreeGrid::SortSiblings()
{
    if (sort_ < 0) return;
    const std::wstring empty;
    auto value = [&](int i) -> const std::wstring& {
        const auto& row = nodes_[i].cells;
        return static_cast<size_t>(sort_) < row.size() ? row[sort_] : empty;
    };
    for (auto& group : children_) {
        std::stable_sort(group.begin(), group.end(), [&](int left, int right) {
            return ascending_ ? value(left) < value(right) : value(right) < value(left);
        });
    }
}

void TreeGrid::SortByColumn(int column)
{
    if (column < 0 || static_cast<size_t>(column) >= GetColumns().size()) return;
    const auto selection = SaveSelection();
    ascending_ = column != sort_ || !ascending_;
    sort_ = column;
    SortSiblings();
    Rebuild(selection);
    NotifySorted(column, ascending_);
}

DataGrid::SortIndicator TreeGrid::GetSortIndicator(int column) const
{
    if (column != sort_) return SortIndicator::None;
    return ascending_ ? SortIndicator::Ascending : SortIndicator::Descending;
}

void TreeGrid::Rebuild(const Selection& state)
{
    visible_.clear();
    depths_.assign(nodes_.size(), 0);
    rows_.assign(nodes_.size(), -1);
    if (!children_.empty()) {
        std::vector<int> stack(children_.back().rbegin(), children_.back().rend());
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            rows_[i] = static_cast<int>(visible_.size());
            visible_.push_back(i);
            if (nodes_[i].expanded) {
                for (auto it = children_[i].rbegin(); it != children_[i].rend(); ++it) {
                    depths_[*it] = depths_[i] + 1;
                    stack.push_back(*it);
                }
            }
        }
    }
    hidden_ = Selection();
    std::vector<int> selected;
    for (const auto& key : state.keys) {
        int i = Find(key);
        if (i < 0) continue;
        if (rows_[i] >= 0) selected.push_back(rows_[i]);
        else hidden_.keys.insert(key);
    }
    const int focus = GetRowForKey(state.focus), anchor = GetRowForKey(state.anchor);
    if (focus < 0 && Find(state.focus) >= 0) hidden_.focus = state.focus;
    if (anchor < 0 && Find(state.anchor) >= 0) hidden_.anchor = state.anchor;
    RefreshProjectedRows(static_cast<int>(visible_.size()), &selected, focus, anchor);
}

bool TreeGrid::IsExpanded(const std::wstring& key) const
{
    const int i = Find(key);
    return i >= 0 && nodes_[i].expanded && !children_[i].empty();
}

bool TreeGrid::SetExpanded(const std::wstring& key, bool expanded)
{
    int i = Find(key);
    if (i < 0 || children_[i].empty()) return false;
    if (nodes_[i].expanded != expanded) {
        auto selection = SaveSelection();
        nodes_[i].expanded = expanded;
        Rebuild(selection);
    }
    return true;
}

bool TreeGrid::SelectNode(const std::wstring& key)
{
    const int i = Find(key);
    if (i < 0) return false;
    if (rows_[i] < 0) {
        for (int p = Find(nodes_[i].parent); p >= 0; p = Find(nodes_[p].parent))
            nodes_[p].expanded = true;
        Rebuild(Selection());
    }
    SelectRow(rows_[i]);
    return true;
}

int TreeGrid::ArrowLeft(int row, int contentLeft) const
{
    const int indent = (std::max)(1, MulDiv(indent_, DpiManager::GetInstance()->GetScale(), 100));
    // Extra depth remains navigable by keyboard in a narrow column.
    return static_cast<int>((std::min)(static_cast<int64_t>(INT_MAX),
        static_cast<int64_t>(contentLeft) + static_cast<int64_t>(indent) * depths_[visible_[row]]));
}

void TreeGrid::PaintCellPrefix(IRenderContext* render, int row, int column, UiRect& text,
                               DWORD color, const std::wstring& font)
{
    if (column != 0 || row < 0 || static_cast<size_t>(row) >= visible_.size()) return;
    const int i = visible_[row];
    UiRect arrow = text;
    arrow.left = (std::min<LONG>)(ArrowLeft(row, text.left), text.right);
    const int width = (std::max)(1, MulDiv(indent_, DpiManager::GetInstance()->GetScale(), 100));
    arrow.right = arrow.left + (std::min<LONG>)(width, text.right - arrow.left);
    if (!children_[i].empty() && !arrow.IsRectEmpty())
        render->DrawText(arrow, nodes_[i].expanded ? L"\u25be" : L"\u25b8", color, font,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    text.left = arrow.right;
}

void TreeGrid::HandleMessage(EventArgs& e)
{
    if (IsEnabled() && IsMouseEnabled() && e.Type == kEventMouseButtonDown && !GetColumns().empty()) {
        CPoint pt(e.ptMouse);
        pt.Offset(GetScrollOffset());
        const int row = RowAt(pt.y);
        if (row >= 0 && GetVisibleCellRect(row, 0).IsPointIn(pt)) {
            const int left = ArrowLeft(row, GetCellRect(row, 0).left + GetCellPaddingPixels());
            const int width = (std::max)(1, MulDiv(indent_, DpiManager::GetInstance()->GetScale(), 100));
            if (pt.x >= left && pt.x - left < width) {
                const auto key = GetKeyAtRow(row);
                if (SetExpanded(key, !IsExpanded(key))) return;
            }
        }
    }
    if (IsEnabled() && IsKeyboardEnabled() && e.Type == kEventKeyDown && !GetKeyAtRow(GetFocusedRow()).empty() &&
        (e.chKey == VK_LEFT || e.chKey == VK_RIGHT) && GetFocusedColumn() <= 0) {
        const int node = visible_[GetFocusedRow()];
        if (e.chKey == VK_LEFT) {
            if (IsExpanded(nodes_[node].key)) SetExpanded(nodes_[node].key, false);
            else if (!nodes_[node].parent.empty()) SelectNode(nodes_[node].parent);
        } else if (!children_[node].empty()) {
            if (!nodes_[node].expanded) SetExpanded(nodes_[node].key, true);
            else SelectNode(nodes_[children_[node].front()].key);
        }
        return;
    }
    DataGrid::HandleMessage(e);
}

void TreeGrid::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"indent") {
        wchar_t* end = nullptr;
        long n = std::wcstol(value.c_str(), &end, 10);
        if (end != value.c_str() && !*end && n >= 8 && n <= 256) {
            indent_ = static_cast<int>(n);
            Invalidate();
        }
    } else if (name != L"pagesize" && name != L"editors" && name != L"editable") {
        DataGrid::SetAttribute(name, value);
    }
}
} // namespace ui
