#pragma once

#include "../skin_color_bindings.h"
#include <functional>
#include <map>
#include <set>

namespace ui {

// Virtualized report and editable data grid. Column widths and XML sizes are in 96-DPI units.
class DataGrid : public ScrollableBox, private IUIMessageFilter
{
public:
    enum class EditorType {
        None,
        Text,
        Number,
        Combo,
        Action,
        Check,
        HotKey,
        Custom
    };

    enum class EditTrigger {
        DoubleClick,
        SingleClick
    };

    struct CellContext {
        int sourceRow;
        int column; // Source column
        UiRect bounds; // Full cell rectangle, in grid paint coordinates
        std::wstring text;
        bool selected, focused, hot, pressed;
    };
    // Paint/hit/read callbacks query the view. Only invoke and commit callbacks mutate the model.
    struct CellTemplate {
        std::function<void(IRenderContext*, const CellContext&)> paint;
        std::function<std::shared_ptr<ImageInfo>(const CellContext&)> icon;
        std::function<std::wstring(const CellContext&)> toolTip;
        std::function<bool(const CellContext&, CPoint)> hitTest;
        std::function<void(const CellContext&)> invoke;
        // Return a newly allocated, unattached, focusable control; ownership transfers to the grid.
        std::function<Control*(const CellContext&)> createEditor;
        std::function<std::wstring(Control*)> readEditor;
        std::function<void(Control*, const std::wstring&)> writeEditor;
    };
    struct Column {
        std::wstring title;
        int width;
        EditorType editor = EditorType::None;
        std::vector<std::wstring> options;
        std::wstring actionText;
        CellTemplate cellTemplate;
    };
    struct CellStyle {
        DWORD textColor;   // AARRGGBB, or zero to use the grid text color
        DWORD pillColor;   // AARRGGBB, or zero for ordinary text
    };
    typedef std::vector<std::wstring> Row;
    typedef std::function<std::wstring(int sourceRow, int column)> CellText;
    typedef std::function<void(int column, bool ascending)> SortCallback;
    typedef std::function<CellStyle(int sourceRow, int column, const std::wstring& text)> CellPresentation;
    typedef std::function<std::wstring(int sourceRow, int column, const std::wstring& newValue)> CellValidator;
    typedef std::function<bool(int sourceRow, int column, const std::wstring& newValue)> CellCommitCallback;
    typedef std::function<void(int sourceRow, int column)> CellActionCallback;
    typedef std::function<bool(int sourceRow, int column)> CellCanEditCallback;

    DataGrid();
    ~DataGrid() override;

    void SetColumns(std::vector<Column> columns);
    const std::vector<Column>& GetColumns() const { return columns_; }
    // Data APIs and callbacks always use source column indices. This vector maps
    // left-to-right display positions to those indices.
    const std::vector<int>& GetColumnOrder() const { return column_order_; }
    int GetColumnDisplayIndex(int sourceColumn) const;
    bool IsColumnFrozen(int sourceColumn) const;
    bool SetFrozenColumns(const std::vector<int>& sourceColumns);
    // Move to a final display position in the same frozen/unfrozen group.
    bool MoveColumn(int sourceColumn, int targetDisplayIndex);
    bool IsColumnReorderable() const { return reorderable_; }
    // Row -1 refers to the header. This form excludes the fixed band and scroll gutters.
    UiRect GetVisibleCellRect(int displayRow, int sourceColumn) const;
    void SetColumnWidth(int column, int width);
    void SetColumnEditor(int column, EditorType type,
                         std::vector<std::wstring> options = {},
                         const std::wstring& actionText = L"");

    bool SetColumnTemplate(int sourceColumn, CellTemplate cellTemplate);
    std::wstring GetCellToolTip(int displayRow, int sourceColumn) const;
    std::wstring GetToolTipText() const override;

    void SetRows(std::vector<Row> rows);
    // Painting reads visible cells. Sorting and filtering also read the indexed columns.
    // The provider owns the source sequence and applies structural changes through the mutators.
    void SetVirtualRows(int count, CellText reader);
    // Virtual providers apply the whole operation before returning true. Set these after SetVirtualRows.
    using RowAppender = std::function<bool(const Row&)>;
    using RowRemover = std::function<bool(const std::set<int>&)>;
    void SetVirtualRowMutators(RowAppender append, RowRemover remove);
    int AppendRow(Row row); // New source index, or -1 when rejected.
    bool RemoveRows(std::set<int> sourceRows);
    bool SetFilterText(const std::wstring& query);
    const std::wstring& GetFilterText() const { return filter_; }
    int GetSourceRowCount() const { return source_count_; }
    int GetFilteredRowCount() const { return filtered_count_; }
    // Display indices are relative to the current page. Size 0 disables paging.
    // Empty results have page 0; all other page numbers start at 1.
    bool SetPage(int page, int pageSize);
    int GetPage() const { return filtered_count_ ? page_ : 0; }
    int GetPageSize() const { return page_size_; }
    bool ShowSourceRow(int sourceRow);
    int GetDisplayRow(int sourceRow) const;
    // Re-evaluate the current query and order after an external change to a cell.
    void RefreshView();
    int GetRowCount() const { return row_count_; }
    int GetSourceRow(int displayRow) const;
    std::wstring GetCellText(int displayRow, int column) const;
    virtual void SortByColumn(int column);
    void AttachSort(SortCallback callback) { on_sort_ = std::move(callback); }
    // Invoked for visible data cells. The row is a source index even after sorting.
    void SetCellPresentation(CellPresentation callback);

    // Inline editing & validation
    void SetEditable(bool editable);
    bool IsEditable() const { return editable_; }
    void SetEditTrigger(EditTrigger trigger) { edit_trigger_ = trigger; }
    EditTrigger GetEditTrigger() const { return edit_trigger_; }
    void SetCellValidator(CellValidator callback) { validator_ = std::move(callback); }
    void SetCellCommitCallback(CellCommitCallback callback) { on_commit_ = std::move(callback); }
    void SetCellActionCallback(CellActionCallback callback) { on_action_ = std::move(callback); }
    void SetCellCanEditCallback(CellCanEditCallback callback) { can_edit_ = std::move(callback); }
    void AttachCellEdit(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

    virtual bool BeginEdit(int displayRow, int column);
    bool CommitEdit();
    void CancelEdit();
    bool IsEditing() const { return active_editor_ != nullptr; }
    int GetEditingRow() const { return edit_row_; }
    int GetEditingColumn() const { return edit_column_; }
    const std::wstring& GetEditError() const { return edit_error_; }
    Control* GetActiveEditor() const { return active_editor_; }
    std::wstring GetEditorText() const;
    void SetEditorText(const std::wstring& text);
    UiRect GetCellRect(int displayRow, int column) const;

    // Selection keys are source row indices, stable across sorts and scrolling.
    // The compatibility view stays live once requested. Counts and membership do not expand ranges.
    const std::set<int>& GetSelectedRows() const;
    size_t GetSelectedRowCount() const { return selection_.count; }
    int GetFirstSelectedRow() const { return selection_.ranges.empty() ? -1 : selection_.ranges.begin()->first; }
    bool IsSourceRowSelected(int sourceRow) const { return selection_.Contains(sourceRow); }
    int GetFocusedRow() const { return focus_; }  // display row
    int GetFocusedColumn() const { return focus_column_; }
    void SelectRow(int displayRow, bool ctrl = false, bool shift = false);
    // Shift extends through the columns in display order. Ctrl toggles whole source rows.
    void SelectCell(int displayRow, int sourceColumn, bool ctrl = false, bool shift = false);
    bool IsCellSelection() const { return anchor_column_ >= 0 && selection_column_ >= 0; }
    bool IsCellSelected(int displayRow, int sourceColumn) const;
    // Unicode TSV in visible row/column order, with action buttons omitted from whole rows.
    std::wstring GetSelectionText() const;
    virtual bool CopySelectionToClipboard() const;
    void AttachSelect(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }
    void EnsureRowVisible(int displayRow);
    void EnsureColumnVisible(int column);

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetPos(UiRect rc) override;
    using ScrollableBox::SetWindow;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetEnabled(bool enabled) override;
    void HandleMessage(EventArgs& event) override;
    UINT GetControlFlags() const override;
    void PaintText(IRenderContext* render) override;
    void PaintChild(IRenderContext* render, const UiRect& rcPaint) override;

protected:
    CSize CalcRequiredSize(const UiRect& viewport) override;
    // Derived views can supply an already filtered/ordered projection to their virtual reader.
    // A null selection keeps existing indices (append-only). Other projections remap by stable key.
    void SetProjectionReader(CellText reader);
    void RefreshProjectedRows(int count, const std::vector<int>* selected, int focus, int anchor);
    int MaxProjectedRows() const;
    virtual int ReservedRows() const { return source_count_; }
    void NotifySorted(int column, bool ascending) { if (on_sort_) on_sort_(column, ascending); }
    int GetAnchorRow() const { return anchor_; }
    int GetCellPaddingPixels() const { return cell_padding_; }
    int GetRowPixelHeight() const { return row_height_; }
    int RowAt(int y) const;
    virtual void OnSelecting(bool, bool) {}
    virtual void OnClosingEditor() {}
    virtual void PaintCellPrefix(IRenderContext*, int, int, UiRect&, DWORD, const std::wstring&) {}
    virtual std::wstring GetHeaderText(int column) const;
    enum class SortIndicator { None, Ascending, Descending };
    virtual SortIndicator GetSortIndicator(int column) const;
    bool CopyTextToClipboard(const std::wstring& text) const;

private:
    class InlineComboEditor;

    void ResetRows(int count);
    void UpdateSelection(int row, int column, bool ctrl, bool shift);
    bool BuildSelectionText(std::wstring& text) const;
    void RebuildView(int focusedSource, int anchorSource);
    void UpdatePage(int page, int focusedSource, int anchorSource);
    int FindFilteredRow(int sourceRow) const;
    bool LeaveCell();
    void SortView();
    void UpdateExtent();
    void ApplyEditorsSpec(const std::wstring& spec);
    UiRect Viewport() const;
    UiRect ActionButtonRect(const UiRect& cell, const std::wstring& label, IRenderContext* render = nullptr) const;
    bool IsStretchColumn(size_t column) const;
    void ApplyFrozenOrder();
    void UpdateColumnMetrics();
    int ColumnOffset(int displayIndex, int viewportWidth) const;
    int ColumnAtOffset(int offset, int viewportWidth) const;
    int FixedColumnCount(int viewportWidth) const;
    UiRect ColumnBand(int sourceColumn, UiRect viewport) const;
    void PaintCell(IRenderContext* render, const UiRect& cell, int row, int sourceColumn);
    int ColumnWidth(size_t column, int viewportWidth) const;
    int ColumnAt(int x, bool divider) const;
    void PaintLine(IRenderContext* render, const UiRect& line, int displayRow);
    void PaintEditError(IRenderContext* render);
    bool HandleKey(TCHAR key, bool ctrl, bool shift);
    std::wstring ReadSourceCell(int sourceRow, int column) const;
    CellContext DescribeCell(int displayRow, int column, const UiRect& bounds, const std::wstring* text = nullptr) const;
    bool HitCellAction(int row, int column, CPoint point) const;
    bool CanToggleCheck(int row, int column) const;
    bool InvokeCell(int row, int column);
    bool StoreCellValue(int sourceRow, int column, const std::wstring& value);
    bool CanEditCell(int displayRow, int column) const;
    void UpdateEditorPos();
    void UpdateEditorBorder();
    void CloseEditor(bool restoreFocus);
    void MoveEditByTab(int direction);
    void ClearEditError();

    std::vector<Column> columns_;
    std::vector<int> column_order_, display_indices_, column_offsets_, frozen_columns_;
    bool reorderable_ = false;
    std::vector<Row> rows_;
    CellText reader_;
    bool projected_ = false;
    SortCallback on_sort_;
    CellPresentation presentation_;
    CellValidator validator_;
    CellCommitCallback on_commit_;
    CellActionCallback on_action_;
    CellCanEditCallback can_edit_;
    std::vector<int> order_;
    RowAppender append_;
    RowRemover remove_;
    std::wstring filter_;
    int source_count_ = 0;
    int filtered_count_ = 0;
    int page_size_ = 0;
    int page_ = 1;
    int page_start_ = 0;
    // Disjoint, nonadjacent source-row ranges [first, end).
    struct RowSelection {
        std::map<int, int> ranges;
        size_t count = 0;
        bool Contains(int row) const;
        void Add(int first, int end);
        void Toggle(int row);
    };
    RowSelection selection_;
    mutable std::unique_ptr<std::set<int>> selected_rows_;
    void UpdateSelectedRows() const;
    int anchor_column_ = -1;
    int selection_column_ = -1;
    int row_count_;
    int row_height_;
    int header_height_;
    int focus_;
    int focus_column_;
    int anchor_;
    int sort_column_;
    bool ascending_;
    int pressed_column_;
    int drag_column_;
    int header_press_y_ = 0;
    int drop_display_index_ = -1;
    bool reordering_ = false;
    bool extending_cells_ = false;
    bool native_button_up_ = false;
    int column_scroll_step_ = 0;
    CPoint drop_point_;
    nbase::WeakCallbackFlag column_scroll_timer_;
    Window* gesture_window_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> gesture_window_life_;
    void ResetPointerGesture();
    void UpdateColumnDrop(CPoint point);
    void PaintColumnDropMarker(IRenderContext* render);
    LRESULT MessageHandler(UINT message, WPARAM, LPARAM, BOOL& handled) override;
    int drag_x_;
    int drag_width_;
    SkinColorBindings skin_colors_;
    DWORD header_color_;
    DWORD selection_color_;
    DWORD text_color_;
    DWORD line_color_;
    DWORD header_text_color_;
    DWORD hover_row_color_;
    DWORD active_cell_border_color_;
    DWORD editor_bk_color_;
    DWORD editor_border_color_;
    DWORD editor_error_border_color_;
    DWORD editor_error_bk_color_;
    DWORD editor_error_text_color_;
    DWORD action_text_color_;
    DWORD action_bk_color_;
    DWORD action_hot_color_;
    DWORD action_pushed_color_;
    DWORD action_border_color_;
    int cell_padding_;
    bool vertical_lines_;
    int stretch_column_;   // -1 for none, -2 for the last column
    int natural_width_;
    int drag_neighbor_width_;
    std::wstring font_;
    std::wstring header_font_;

    // Editing & action state
    bool editable_;
    bool editable_explicit_;
    EditTrigger edit_trigger_;
    std::wstring pending_editors_;
    std::wstring editor_class_;
    std::wstring combo_editor_class_;
    std::wstring drop_selection_color_;
    std::wstring drop_text_color_;
    std::wstring drop_bk_color_;

    Control* active_editor_;
    RichEdit* active_text_editor_;
    InlineComboEditor* active_combo_editor_;
    EditorType active_editor_type_;
    unsigned long long binding_version_ = 0;
    bool committing_ = false;
    int edit_source_ = -1;
    int edit_row_;
    int edit_column_;
    bool closing_editor_;
    std::wstring edit_error_;

    int hover_row_;
    int hover_action_row_;
    int hover_action_col_;
    int pressed_action_row_;
    int pressed_action_col_;
};

} // namespace ui
