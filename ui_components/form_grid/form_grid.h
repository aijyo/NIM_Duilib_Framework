#pragma once
#include "duilib/UIlib.h"

namespace ui {

// A cell can contain ordinary controls or a nested layout. Coordinates are zero-based.
class GridCell : public Box {
public:
    GridCell();
    void SetPlacement(int row, int column, int rowSpan = 1, int columnSpan = 1);
    int GetRow() const { return row_; }
    int GetColumn() const { return column_; }
    int GetRowSpan() const { return rowSpan_; }
    int GetColumnSpan() const { return columnSpan_; }
    CSize MeasureContent(CSize available);
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    int row_, column_, rowSpan_, columnSpan_;
};

class FormGrid : public Box {
public:
    FormGrid();
    // Comma-separated logical pixels, auto, *, or weighted stars (for example 2*).
    // Invalid definitions leave the current tracks intact.
    bool SetColumns(const std::wstring& definitions);
    bool SetRows(const std::wstring& definitions);
    CSize EstimateSize(CSize available) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    CSize lastAvailable_;
};

} // namespace ui
