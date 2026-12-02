#pragma once
#include "duilib/UIlib.h"

namespace ui {

enum class DockSide { Left, Top, Right, Bottom };

class DockPane : public Box {
public:
    DockSide GetDock() const { return side_; }
    void SetDock(DockSide side);
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    DockSide side_ = DockSide::Left;
};

class DockPanel : public Box {
public:
    DockPanel();
    bool GetLastChildFill() const { return fill_; }
    void SetLastChildFill(bool fill);
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    CSize EstimateSize(CSize available) override;
private:
    bool fill_ = true;
    CSize lastAvailable_;
};

class UniformGrid : public Box {
public:
    UniformGrid();
    int GetRows() const { return rows_; }
    int GetColumns() const { return columns_; }
    void SetDimensions(int rows, int columns);
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    CSize EstimateSize(CSize available) override;
private:
    int rows_ = 0, columns_ = 0;
    CSize lastAvailable_;
};

} // namespace ui
