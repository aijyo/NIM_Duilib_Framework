#include "ui_components/advanced_controls.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool success, const char* detail)
{
    if (!success) {
        std::fprintf(stderr, "FormGrid: %s\n", detail);
        std::exit(1);
    }
}

ui::GridCell* Cell(ui::FormGrid& grid, int row, int col, int rs = 1, int cs = 1)
{
    auto cell = new ui::GridCell;
    cell->SetPlacement(row,col,rs,cs);
    grid.Add(cell);
    return cell;
}

class Gallery : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimAdvancedGalleryRegression"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"advanced.xml"; }
};

class WrappedField : public ui::Control {
public:
    ui::CSize EstimateSize(ui::CSize available) override
    {
        return ui::CSize(DUI_LENGTH_STRETCH, available.cx >= 100 ? 20 : 40);
    }
};
}

void RunAdvancedLayoutTests()
{
    ui::FormGrid grid;
    Require(grid.SetColumns(L"auto, 40, *,2*") && grid.SetRows(L"auto,*,20"), "read track definitions");
    grid.SetAttribute(L"childmargin", L"2");
    auto label = Cell(grid, 0, 0);
    auto sample = new ui::Control;
    sample->SetFixedWidth(70);
    sample->SetFixedHeight(30);
    label->Add(sample);
    auto fixed = Cell(grid, 0, 1);
    auto star = Cell(grid, 0, 2);
    auto wide = Cell(grid, 1, 0, 2, 2);
    auto last = new ui::Control;
    grid.Add(last);
    Require(!grid.SetColumns(L"auto,broken"), "reject invalid replacement");
    grid.SetPos(ui::UiRect(10, 10, 426, 134));
    Require(label->GetWidth() == 70 && label->GetHeight() == 30, "measure shared content tracks");
    Require(fixed->GetWidth() == 40 && fixed->GetPos().left == 82, "fixed track with gap");
    Require(star->GetWidth() == 100 && last->GetWidth() == 200, "weighted spare width and auto-placement");
    Require(wide->GetWidth() == 112 && wide->GetHeight() == 92, "span both axes and include interior gaps");
    grid.SetPos(ui::UiRect(0,0,716,154));
    Require(star->GetWidth() == 200 && last->GetWidth() == 400, "resize both shared star columns");
    grid.SetFixedHeight(DUI_LENGTH_AUTO);
    grid.SetAttribute(L"padding", L"3,5,3,5");
    Require(grid.EstimateSize(ui::CSize(716,154)).cy == 64, "measure intrinsic height with gaps and padding");

    ui::FormGrid weighted;
    weighted.SetFixedWidth(DUI_LENGTH_AUTO);
    weighted.SetColumns(L"*,2*");
    auto first = new ui::Control;
    first->SetFixedWidth(60);
    weighted.Add(first);
    Require(weighted.EstimateSize(ui::CSize(500,100)).cx == 180, "auto width accounts for star ratios");

    ui::FormGrid wrapping;
    wrapping.SetRows(L"auto");
    wrapping.SetFixedHeight(DUI_LENGTH_AUTO);
    wrapping.Add(new WrappedField);
    Require(wrapping.EstimateSize(ui::CSize(110,100)).cy == 20 &&
            wrapping.EstimateSize(ui::CSize(80,100)).cy == 40, "remeasure auto height after width changes");

    auto gallery = new Gallery;
    HWND window = gallery->Create(nullptr,L"",WS_POPUP,0,false);
    Require(window != nullptr, "create the controls example via the public XML factory");
    gallery->GetRoot()->SetPos(ui::UiRect(0,0,900,520));
    auto table = dynamic_cast<ui::DataGrid*>(gallery->FindControl(L"tasks"));
    auto split = dynamic_cast<ui::SplitView*>(gallery->FindControl(L"split"));
    auto picker = dynamic_cast<ui::DatePicker*>(gallery->FindControl(L"deadline"));
    auto combo = dynamic_cast<ui::SearchComboBox*>(gallery->FindControl(L"project"));
    auto tabs = dynamic_cast<ui::TabView*>(gallery->FindControl(L"tabs"));
    auto form = dynamic_cast<ui::FormGrid*>(gallery->FindControl(L"form"));
    Require(table && split && picker && combo && tabs && form, "resolve all six public XML components");
    Require(table->GetWidth() > 200 && picker->GetWidth() > 80 && combo->GetHeight() > 0, "layout composite skin");
    Require(dynamic_cast<ui::Calendar*>(gallery->FindControl(L"calendar")) && tabs->GetCount() == 3 &&
            dynamic_cast<ui::TreeGrid*>(gallery->FindControl(L"inspect_tree")) &&
            dynamic_cast<ui::LogView*>(gallery->FindControl(L"inspect_log")),
            "resolve standalone calendar and tab pages");
    Require(nim_comp::CreateAdvancedControl(L"AppSpecificControl") == nullptr, "allow host factory fallback");
    ::DestroyWindow(window);
    std::puts("PASS: form grid tracks, spans, resize, measurement and six-component XML gallery");
}
