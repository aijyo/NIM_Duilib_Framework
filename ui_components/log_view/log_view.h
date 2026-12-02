#pragma once
#include "../data_grid/data_grid.h"
#include <deque>

namespace ui {

// Bounded, chronological log. Invoke the mutation methods on the UI thread.
class LogView : public DataGrid {
public:
    enum class Level { Debug, Info, Warning, Error };
    struct Entry { Level level; std::wstring text; };
    LogView();
    void AppendBatch(std::vector<Entry> entries);
    void Clear();
    bool SetCapacity(int capacity);
    int GetCapacity() const { return capacity_; }
    int GetEntryCount() const { return static_cast<int>(entries_.size()); }
    void SetFilter(Level minimum, const std::wstring& contains);
    void SetFollowTail(bool follow);
    bool IsFollowingTail() const { return follow_enabled_ && at_tail_; }
    std::wstring GetAllText() const;       // All retained entries, including filtered ones.
    std::wstring GetSelectedText() const;  // Text selection in a line takes priority.
    bool CopyAllToClipboard() const;
    bool CopySelectionToClipboard() const override;
    bool BeginEdit(int displayRow, int column) override; // Opens a read-only text selection.
    void SortByColumn(int) override {} // Chronological order.
    void SetPos(UiRect rect) override;
    void SetScrollPos(CSize pos) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    using DataGrid::SetRows;
    using DataGrid::SetVirtualRows;
    using DataGrid::SetVirtualRowMutators;
    using DataGrid::AppendRow;
    using DataGrid::RemoveRows;
    using DataGrid::SetFilterText;
    using DataGrid::SetPage;
    using DataGrid::SetEditable;
    using DataGrid::SetColumns;
    using DataGrid::SetColumnEditor;
    void OnSelecting(bool, bool) override;
    void OnClosingEditor() override;
    int ReservedRows() const override { return capacity_; }
    using Id = uint64_t; // Zero is reserved for "no entry".
    struct Bookmark {
        std::vector<Id> selected;
        Id focused = 0, anchor = 0, top = 0, editing = 0;
        int topOffset = 0;
        CHARRANGE selection = {};
    };
    Bookmark SaveBookmark() const;
    void Restore(const Bookmark& state);
    void Trim();
    void RefreshTail();
    bool Matches(const Entry& entry) const;
    Id IdAt(int row) const;
    int RowFor(Id id) const;
    std::wstring GetHeaderText(int column) const override;
    std::wstring header_text_ = L"Log";
    int capacity_ = 10000;
    Id first_ = 1, edited_id_ = 0, copied_id_ = 0;
    std::wstring copied_part_;
    std::deque<Entry> entries_;
    std::deque<Id> visible_;
    Level minimum_ = Level::Debug;
    std::wstring query_;
    bool follow_enabled_ = true, at_tail_ = true, updating_ = false;
};
} // namespace ui
