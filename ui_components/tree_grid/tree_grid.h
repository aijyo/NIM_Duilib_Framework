#pragma once
#include "../data_grid/data_grid.h"
#include <unordered_map>

namespace ui {

// The host supplies stable keys and raw cell data. An empty parent denotes a root.
class TreeGrid : public DataGrid {
public:
    struct Node {
        std::wstring key, parent;
        Row cells;
        bool expanded = false; // Initial state for a previously unseen key.
    };
    TreeGrid();
    // Any input order is accepted. Duplicate/missing keys, cycles and missing parents reject the batch.
    bool SetNodes(std::vector<Node> nodes);
    bool SetExpanded(const std::wstring& key, bool expanded);
    bool IsExpanded(const std::wstring& key) const;
    bool SelectNode(const std::wstring& key); // Expands its ancestors if necessary.
    std::set<std::wstring> GetSelectedKeys() const;
    std::wstring GetKeyAtRow(int row) const;
    int GetRowForKey(const std::wstring& key) const;
    void SortByColumn(int column) override;
    void HandleMessage(EventArgs& event) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

protected:
    void PaintCellPrefix(IRenderContext* render, int row, int column, UiRect& text,
                         DWORD color, const std::wstring& font) override;
    SortIndicator GetSortIndicator(int column) const override;
    void OnSelecting(bool ctrl, bool shift) override;
    int ReservedRows() const override { return static_cast<int>(nodes_.size()); }

private:
    using DataGrid::SetRows;
    using DataGrid::SetVirtualRows;
    using DataGrid::SetVirtualRowMutators;
    using DataGrid::AppendRow;
    using DataGrid::RemoveRows;
    using DataGrid::SetFilterText;
    using DataGrid::SetPage;
    using DataGrid::SetEditable;
    using DataGrid::SetColumnEditor;
    bool BeginEdit(int, int) override { return false; }
    struct Selection { std::set<std::wstring> keys; std::wstring focus, anchor; };
    Selection SaveSelection() const;
    void Rebuild(const Selection& selection);
    void SortSiblings();
    int Find(const std::wstring& key) const;
    int ArrowLeft(int row, int contentLeft) const;
    int indent_ = 16;
    int sort_ = -1;
    bool ascending_ = true;
    std::vector<Node> nodes_;
    std::unordered_map<std::wstring, int> indices_;
    std::vector<std::vector<int>> children_; // Last list contains the roots.
    std::vector<int> visible_, depths_, rows_;
    Selection hidden_;
};
} // namespace ui
