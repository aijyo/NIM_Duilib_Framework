#include "ui_components/data_grid/data_grid.h"
#include "ui_components/chart/stock_chart.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "DataGrid: %s\n", message);
        std::exit(1);
    }
}

void Mouse(ui::DataGrid& grid, ui::EventType type, int x, int y, WPARAM flags = 0)
{
    ui::EventArgs event;
    event.Type = type;
    event.ptMouse.x = x;
    event.ptMouse.y = y;
    event.wParam = flags;
    grid.HandleMessage(event);
}

class TextProbe : public ui::RenderContext_GdiPlus {
public:
    std::map<std::wstring, ui::UiRect> drawn;
    std::map<std::wstring, std::pair<DWORD, std::wstring>> textStyles;
    std::vector<ui::UiRect> fills;
    int filledPaths = 0;
    void DrawText(const ui::UiRect& rc, const std::wstring& text, DWORD color, const std::wstring& font, UINT, BYTE, bool) override
    {
        drawn[text] = rc;
        textStyles[text] = std::make_pair(color, font);
    }
    void DrawColor(const ui::UiRect& rc, DWORD color, BYTE fade) override {
        fills.push_back(rc);
        ui::RenderContext_GdiPlus::DrawColor(rc, color, fade);
    }
    void FillPath(const ui::IPath* path, const ui::IBrush* brush) override {
        ++filledPaths;
        ui::RenderContext_GdiPlus::FillPath(path, brush);
    }
};

class PaletteWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimGridPaletteRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="300,240" shadowattached="false"><VBox>
            <DataGrid height="62" columns="ThemeHeader,140" headertextcolor="workspace_panel"/>
            <TabView height="66" accentcolor="workspace_panel"><TabPage title="ThemeTab"/></TabView>
            <StockChart name="chart" renderer="cpu" chartcolor="workspace_panel"/>
        </VBox></Window>)";
    }
};

void CheckReloadedColors()
{
    const auto resource = ui::GlobalManager::GetResourcePath();
    const DWORD restored = ui::GlobalManager::GetTextColor(L"workspace_panel");
    const DWORD initial = 0xff114477;
    Require(initial != restored, "use distinct colors for the two palettes");
    ui::GlobalManager::AddTextColor(L"workspace_panel", L"#ff114477");
    auto window = new PaletteWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create a window with named grid, tab and chart colors");
    auto chart = dynamic_cast<ui::StockChart*>(window->FindControl(L"chart"));
    Require(chart != nullptr, "create the chart from the window skin");
    TextProbe render;
    render.Resize(300, 240);
    auto paint = [&](DWORD color) {
        const ui::UiRect area(0, 0, 300, 240);
        window->GetRoot()->SetPos(area);
        window->GetRoot()->AlphaPaint(&render, area);
        Require(render.textStyles[L"ThemeHeader"].first == color &&
                render.textStyles[L"ThemeTab"].first == color, "open grid and tab draw the current named color");
        const auto rect = chart->GetPos();
        Require(::GetPixel(render.GetDC(), rect.left + 1, rect.top + 1) ==
                RGB((color >> 16) & 255, (color >> 8) & 255, color & 255),
                "open chart repaints the cached surface in the current named color");
    };
    paint(initial);
    ui::GlobalManager::ReloadSkin(resource);
    paint(restored);
    Require(chart->GetStyle().background == restored, "chart style exposes the current named color");
    auto style = chart->GetStyle();
    style.background = initial;
    chart->SetStyle(style);
    ui::GlobalManager::ReloadSkin(resource);
    Require(chart->GetStyle().background == initial, "explicit chart style replaces XML color bindings");
    ::DestroyWindow(hwnd);
}

void CheckLargeSelection()
{
    ui::DataGrid grid;
    int reads = 0;
    grid.SetVirtualRows(1000000, [&](int, int) { ++reads; return std::wstring(); });
    grid.SelectRow(0);
    grid.SelectRow(999999, false, true);
    Require(grid.GetSelectedRowCount() == 1000000 && grid.GetFirstSelectedRow() == 0 &&
            grid.IsSourceRowSelected(500000) && reads == 0, "select a contiguous virtual range without reading its cells");
    grid.SelectRow(500000, true);
    Require(!grid.IsSourceRowSelected(500000) && grid.GetSelectedRowCount() == 999999, "toggle a hole in a large range");
    grid.SelectRow(500000, true);
    Require(grid.IsSourceRowSelected(500000) && grid.GetSelectedRowCount() == 1000000, "join neighboring ranges");
    grid.SetVirtualRowMutators({}, [](const std::set<int>&) { return true; });
    Require(grid.RemoveRows({0, 500000, 999999}) && grid.GetSelectedRowCount() == 999997 &&
            grid.IsSourceRowSelected(999996), "compact selected source indices across deletion");
    grid.SelectRow(5);
    const auto& legacy = grid.GetSelectedRows();
    grid.SelectRow(7, false, true);
    Require(legacy == std::set<int>({5, 6, 7}), "an existing selection reference observes changes");
}

void CheckCellPresentation()
{
    ui::DataGrid grid;
    grid.SetColumns({{L"Title", 100}, {L"Status", 70}});
    grid.SetRows({{L"B", L"Waiting"}, {L"A", L"Ready"}});
    grid.SetAttribute(L"headerheight", L"30");
    grid.SetAttribute(L"rowheight", L"34");
    grid.SetAttribute(L"verticalgridlines", L"false");
    grid.SetAttribute(L"cellpadding", L"12");
    grid.SetAttribute(L"headerfont", L"system_bold_14");
    grid.SetAttribute(L"font", L"system_12");
    grid.SetAttribute(L"textcolor", L"#FF112233");
    grid.SetAttribute(L"headertextcolor", L"#FF445566");
    grid.SetAttribute(L"stretchlastcolumn", L"true");
    grid.SetPos(ui::UiRect(0, 0, 360, 140));
    grid.SortByColumn(0);

    grid.SetCellPresentation([](int source, int column, const std::wstring& text) -> ui::DataGrid::CellStyle {
        if (column == 1 && text == L"Ready") {
            Require(source == 1, "presentation sees stable source row after sorting");
            return {0xff227744, 0xffddffbb};
        }
        return {};
    });
    TextProbe render;
    render.Resize(360, 140);
    grid.PaintText(&render);
    Require(render.drawn[L"Status"].left == 112 && render.drawn[L"Status"].right == 348 &&
            render.drawn[L"Waiting"].right == 348 && grid.GetScrollRange().cx == 0,
            "last header and data cell absorb spare width and respect padding");
    Require(render.textStyles[L"Status"] == std::make_pair(DWORD(0xff445566), std::wstring(L"system_bold_14")) &&
            render.textStyles[L"A"] == std::make_pair(DWORD(0xff112233), std::wstring(L"system_12")),
            "header and body use independent colors and fonts");
    Require(render.textStyles[L"Ready"].first == 0xff227744 && render.filledPaths == 2 &&
            ::GetPixel(render.GetDC(), 128, 47) == RGB(0xdd, 0xff, 0xbb),
            "paint pill only for styled cell and keep its text color");
    bool horizontal = false;
    for (const auto& fill : render.fills) {
        Require(fill.GetWidth() != 1, "vertical dividers can be hidden");
        if (fill.GetHeight() == 1) horizontal = true;
    }
    Require(horizontal, "horizontal separators remain when vertical dividers are hidden");

    // TextProbe skips text drawing, so only the triangle changes these header pixels.
    auto arrowWidth = [&](int y) {
        const auto background = ::GetPixel(render.GetDC(), 1, y);
        int width = 0;
        for (int x = 12; x < 88; ++x)
            if (::GetPixel(render.GetDC(), x, y) != background) ++width;
        return width;
    };
    const int upper = arrowWidth(14), lower = arrowWidth(16);
    Require(lower > upper && upper > 0, "ascending sort arrow widens below its tip");
    grid.SortByColumn(0);
    grid.PaintText(&render);
    Require(arrowWidth(14) == lower && arrowWidth(16) == upper,
            "descending sort arrow mirrors the ascending arrow");

    int sorted = -1;
    grid.AttachSort([&](int col, bool) { sorted = col; });
    Mouse(grid, ui::kEventMouseButtonDown, 330, 12);
    Mouse(grid, ui::kEventMouseButtonUp, 330, 12);
    Require(sorted == 1, "entire stretched header is clickable");
    grid.SetCellPresentation({});
    grid.SetPos(ui::UiRect(0, 0, 140, 140));
    grid.SetScrollPosX(30);
    render.drawn.clear();
    render.filledPaths = 0;
    grid.PaintText(&render);
    Require(grid.GetScrollRange().cx == 30 && render.drawn[L"Waiting"].left == 82 &&
            render.filledPaths == 1 && render.textStyles[L"Ready"].first == 0xff112233,
            "narrow viewport retains minimum widths, scrolling and unstyled cells");

    grid.SetColumns({{L"ID", 100}, {L"Task", 80}, {L"State", 60}});
    grid.SetAttribute(L"stretchcolumn", L"1");
    grid.SetPos(ui::UiRect(0, 0, 360, 140));
    grid.PaintText(&render);
    Require(render.drawn[L"Task"].right == 288 && render.drawn[L"State"].left == 312,
            "named middle column absorbs spare room without expanding status");
    Mouse(grid, ui::kEventMouseButtonDown, 300, 12);
    Mouse(grid, ui::kEventMouseMove, 260, 12);
    Mouse(grid, ui::kEventMouseButtonUp, 260, 12);
    grid.PaintText(&render);
    Require(render.drawn[L"Task"].right == 248 && render.drawn[L"State"].left == 272 &&
            grid.GetScrollRange().cx == 0, "dragging a stretched interior column adjusts its visible divider");
    grid.SetPos(ui::UiRect(0, 0, 400, 140));
    grid.PaintText(&render);
    Require(render.drawn[L"Task"].right == 288 && render.drawn[L"State"].left == 312,
            "stretched column follows the viewport after a divider drag");
}

class GridWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimDataGridInputTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window size=\"240,180\" shadowattached=\"false\"><VBox>"
               L"<DataGrid name=\"grid\" columns=\"A,150;B,200\" rowheight=\"20\" headerheight=\"24\"/>"
               L"</VBox></Window>";
    }
};

void CheckInlinePopupSkin()
{
    auto* window = new GridWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create grid editor skin test window");
    auto* grid = static_cast<ui::DataGrid*>(window->FindControl(L"grid"));
    grid->SetAttribute(L"font", L"system_14");
    grid->SetRows({{L"second"}});
    grid->SetColumnEditor(0, ui::DataGrid::EditorType::Combo, {L"first", L"second"});
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 240, 180));
    Require(grid->BeginEdit(0, 0), "start combo cell edit before changing the skin");
    HWND list = nullptr;
    while ((list = ::FindWindowExW(nullptr, list, L"ListBox", nullptr)) && ::GetWindow(list, GW_OWNER) != hwnd) {}
    Require(list != nullptr, "find the active native list");
    ::ValidateRect(list, nullptr);
    ui::GlobalManager::ReloadSkin(ui::GlobalManager::GetResourcePath());

    // The owner notification is still queued; a synchronous query must return a live handle.
    HFONT font = reinterpret_cast<HFONT>(::SendMessage(list, WM_GETFONT, 0, 0));
    LOGFONTW descriptor = {};
    Require(font == ui::GlobalManager::GetFont(L"system_14") &&
        ::GetObjectW(font, sizeof(descriptor), &descriptor) == sizeof(descriptor), "list exposes the replacement font");
    const UINT message = ui::GlobalManager::GetSkinChangedMessage();
    MSG changed;
    Require(::PeekMessage(&changed, hwnd, message, message, PM_REMOVE) != FALSE, "owner was notified of the new skin");
    ::DispatchMessage(&changed);
    Require(::GetUpdateRect(list, nullptr, FALSE) != FALSE, "new skin requests native list repaint");
    Require(grid->IsEditing() && grid->GetEditorText() == L"second" &&
        ::SendMessage(list, LB_GETCURSEL, 0, 0) == 1, "open list and pending selection survive the skin change");
    grid->CancelEdit();
    ::DestroyWindow(hwnd);
}

void CheckWindowInput()
{
    auto* window = new GridWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create native grid test window");
    auto* grid = dynamic_cast<ui::DataGrid*>(window->FindControl(L"grid"));
    Require(grid != nullptr, "attach grid to the native window");
    grid->SetVirtualRows(100, [](int, int) { return std::wstring(); });
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 240, 180));
    auto click = [hwnd](int y, WPARAM flags) {
        ::SendMessage(hwnd, WM_LBUTTONDOWN, flags | MK_LBUTTON, MAKELPARAM(10, y));
        ::SendMessage(hwnd, WM_LBUTTONUP, flags, MAKELPARAM(10, y));
    };
    click(30, 0);
    click(70, MK_CONTROL);
    Require(grid->GetSelectedRows() == std::set<int>({0, 2}), "WM_LBUTTONDOWN forwards Ctrl to selection");
    click(110, MK_SHIFT);
    Require(grid->GetSelectedRows() == std::set<int>({2, 3, 4}), "WM_LBUTTONDOWN forwards Shift to selection");

    for (bool vertical : {true, false}) {
        auto* bar = vertical ? grid->GetVerticalScrollBar() : grid->GetHorizontalScrollBar();
        bar->SetAutoHideScroll(false);
        bar->SetVisible(true);
        const ui::UiRect pos = bar->GetPos();
        POINT start = {pos.left + 5, pos.top + 5};
        Require(window->FindControl(start) == bar, "scroll thumb receives the native hit test");
        const LPARAM end = MAKELPARAM(start.x + (vertical ? 0 : 48), start.y + (vertical ? 48 : 0));
        ::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(start.x, start.y));
        ::SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, end);
        // The shared scrollbar applies the captured drag on its 50ms timer.
        DWORD since = GetTickCount();
        while (!bar->GetScrollPos() && GetTickCount() - since < 1500) {
            MSG msg;
            while (::PeekMessage(&msg, nullptr, WM_USER, 0xbfff, PM_REMOVE))
                ::DispatchMessage(&msg);
            ::Sleep(1);
        }
        ::SendMessage(hwnd, WM_LBUTTONUP, 0, end);
        Require(bar->GetScrollPos() > 0, "drag scrollbar thumb through the native window");
    }
    ::DestroyWindow(hwnd);
}

void CheckColumnLayoutAndCopy()
{
    auto* window = new GridWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create column layout test window");
    auto grid = static_cast<ui::DataGrid*>(window->FindControl(L"grid"));
    grid->SetColumns({});
    grid->SetAttribute(L"frozencolumns", L"2,0");
    grid->SetAttribute(L"columns", L"Key,90;Title,100;State,80;Action,70");
    grid->SetAttribute(L"editors", L"1:text;3:action(Reset)");
    grid->SetAttribute(L"reorderable", L"true");
    grid->SetRows({{L"K2", L"two\tcells", L"C"}, {L"K1", L"a\"b\nc", L"B"},
                   {L"K3", L"", L"A"}, {L"K4", L"four", L"D"}});
    grid->SetPage(1, 2);
    const ui::UiRect wide(0, 0, 380, 152);
    grid->SetPos(wide);
    Require(grid->GetColumnOrder() == std::vector<int>({2, 0, 1, 3}) && grid->IsColumnFrozen(0),
            "freeze any source columns from XML before columns are defined");
    Require(!grid->SetFrozenColumns({1, 7}) && !grid->MoveColumn(0, 2) && grid->IsColumnFrozen(0),
            "invalid freeze request and cross-band drop preserve layout");
    Require(grid->SetFrozenColumns({2}), "thaw a column without disturbing data");
    int sorts = 0;
    grid->AttachSort([&](int col, bool asc) {
        Require(col == 0 && asc, "sort receives source column after moving a header");
        ++sorts;
    });
    const auto title = grid->GetCellRect(-1, 1), key = grid->GetCellRect(-1, 0);
    const int y = (key.top + key.bottom) / 2;
    const auto frozen = grid->GetCellRect(-1, 2);
    Mouse(*grid, ui::kEventMouseButtonDown, title.left + 15, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseMove, frozen.left + 10, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseButtonUp, frozen.left + 10, y);
    Mouse(*grid, ui::kEventMouseButtonDown, title.left + 15, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseMove, key.left + 10, y, MK_LBUTTON);
    ::SendMessage(hwnd, WM_CANCELMODE, 0, 0);
    Mouse(*grid, ui::kEventMouseButtonUp, key.left + 10, y);
    Require(grid->GetColumnOrder() == std::vector<int>({2, 0, 1, 3}) && sorts == 0,
            "cancelled drag and cross-band drag leave both ordering and sorting alone");
    Mouse(*grid, ui::kEventMouseButtonDown, title.left + 15, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseMove, key.left + 10, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseButtonUp, key.left + 10, y);
    Require(grid->GetColumnOrder() == std::vector<int>({2, 1, 0, 3}) && sorts == 0,
            "header drag changes only display order");
    const auto movedKey = grid->GetCellRect(-1, 0);
    Mouse(*grid, ui::kEventMouseButtonDown, movedKey.left + 15, y, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseButtonUp, movedKey.left + 15, y);
    Require(sorts == 1 && grid->GetSourceRow(0) == 1, "click sorts globally after a header drop");

    grid->SetPos(ui::UiRect(0, 0, 215, 152));
    const auto pinned = grid->GetCellRect(0, 2), loose = grid->GetCellRect(0, 1);
    grid->SetScrollPosX(56);
    Require(grid->GetCellRect(0, 2).left == pinned.left && grid->GetCellRect(-1, 2).right == pinned.right &&
            grid->GetCellRect(0, 1).left == loose.left - 56, "pinned header and body share stationary geometry");
    Mouse(*grid, ui::kEventMouseButtonDown, pinned.left + 12, pinned.top + 5, MK_LBUTTON);
    Mouse(*grid, ui::kEventMouseButtonUp, pinned.left + 12, pinned.top + 5);
    Require(grid->GetFocusedColumn() == 2 && grid->GetSelectionText() == L"B", "pinned cell wins overlapped hit test");
    grid->SetPos(wide);
    grid->SelectCell(0, 1);
    grid->SelectCell(1, 0, false, true);
    Require(grid->GetSelectionText() == L"\"a\"\"b\nc\"\tK1\r\n\"two\tcells\"\tK2",
            "rectangle exports current row and column order with Excel TSV escaping");
    grid->SelectRow(1);
    grid->SelectRow(0, true);
    Require(grid->GetSelectionText() == L"B\t\"a\"\"b\nc\"\tK1\r\nC\t\"two\tcells\"\tK2",
            "whole-row copy skips action columns");
    grid->SetPage(2, 2);
    Require(grid->GetSelectedRows().empty() && grid->GetSelectionText().empty(), "copy drops off-page records");
    Require(grid->BeginEdit(0, 1), "edit the original title column after paging");
    grid->SetEditorText(L"updated");
    Require(grid->CommitEdit() && grid->GetCellText(0, 1) == L"updated" &&
            grid->GetCellText(0, 0) == L"K3", "edit targets the intended field");
    Require(grid->SetFilterText(L"updated") && grid->GetFilteredRowCount() == 1, "search updated source field");
    const int added = grid->AppendRow({L"K5", L"updated again", L"E"});
    Require(added == 4 && grid->ShowSourceRow(added), "insert a filtered row after reordering");
    grid->SelectCell(grid->GetDisplayRow(added), 1);
    Require(grid->GetSelectionText() == L"updated again" && grid->RemoveRows(grid->GetSelectedRows()) &&
            grid->GetCellText(0, 0) == L"K3" && grid->IsColumnFrozen(2), "delete selected records while retaining frozen layout");
    ::DestroyWindow(hwnd);
}

void CheckRowOperations()
{
    auto window = new GridWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create CRUD window");
    auto grid = dynamic_cast<ui::DataGrid*>(window->FindControl(L"grid"));
    grid->SetRows({{L"03", L"Alpha"}, {L"01", L"Beta"}, {L"02", L"alpha two"}});
    grid->SetColumnEditor(1, ui::DataGrid::EditorType::Text);
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 240, 180));
    grid->SortByColumn(0);
    grid->SelectRow(0);
    Require(grid->SetFilterText(L"ALPHA") && grid->GetRowCount() == 2 && grid->GetSelectedRows().empty(),
            "case insensitive query drops hidden selection");
    Require(grid->GetSourceRow(0) == 2 && grid->GetDisplayRow(1) == -1, "sorted query maps to source records");
    const int appended = grid->AppendRow({L"00", L"alpha new"});
    Require(appended == 3 && grid->GetDisplayRow(appended) == 0, "insert into sorted filtered view");
    Require(grid->BeginEdit(0, 1), "edit inserted row");
    grid->SetEditorText(L"finished");
    Require(grid->CommitEdit() && grid->GetRowCount() == 2 && grid->GetDisplayRow(appended) == -1,
            "updated record leaves query when the edited value no longer matches");
    grid->SelectRow(0);
    Require(grid->RemoveRows(grid->GetSelectedRows()) && grid->GetRowCount() == 1 &&
            grid->GetCellText(0, 0) == L"03", "delete selected source from a reordered view");
    Require(!grid->RemoveRows({0, 8}) && grid->GetSourceRowCount() == 3, "reject entire invalid batch");
    grid->SetFilterText(L"");
    Require(grid->GetRowCount() == 3 && grid->GetCellText(0, 1) == L"finished", "clear query restores remaining rows");

    grid->SortByColumn(1);
    Require(grid->BeginEdit(0, 1), "edit a sorted field");
    grid->SetEditorText(L"zzz");
    const int target = grid->GetSourceRow(1);
    Require(grid->BeginEdit(1, 1) && grid->GetSourceRow(grid->GetEditingRow()) == target,
            "switching editors follows the intended record when the previous edit reorders the table");
    grid->CancelEdit();

    std::vector<ui::DataGrid::Row> model{{L"B", L"one"}, {L"A", L"two"}};
    grid->SetVirtualRows(2, [&](int row, int col) { return model.at(row).at(col); });
    Require(grid->AppendRow({L"C", L"three"}) == -1 && !grid->RemoveRows({0}), "read-only virtual provider");
    grid->SetVirtualRowMutators({}, [](const std::set<int>&) { return false; });
    Require(grid->BeginEdit(0, 1), "create a draft before a rejected delete");
    grid->SetEditorText(L"draft");
    Require(!grid->RemoveRows({0}) && grid->IsEditing() && grid->GetEditorText() == L"draft",
            "rejected virtual deletion preserves the uncommitted editor");
    grid->CancelEdit();
    grid->SetVirtualRowMutators([&](const ui::DataGrid::Row& row) {
        if (row.empty()) return false;
        model.push_back(row); return true;
    }, [&](const std::set<int>& indices) {
        for (auto it = indices.rbegin(); it != indices.rend(); ++it) model.erase(model.begin() + *it);
        return true;
    });
    Require(grid->AppendRow({}) == -1 && grid->GetSourceRowCount() == 2, "provider rejects append");
    grid->SortByColumn(0);
    Require(grid->AppendRow({L"AB", L"two more"}) == 2 && grid->GetDisplayRow(2) == 1, "virtual insertion");
    grid->SetFilterText(L"two");
    grid->SelectRow(0);
    grid->SelectRow(1, true);
    Require(grid->RemoveRows(grid->GetSelectedRows()) && model.size() == 1 && model[0][0] == L"B" &&
            grid->GetRowCount() == 0, "filtered virtual bulk delete and empty results");
    ::DestroyWindow(hwnd);
}
}

void RunDataGridTests()
{
    ui::WindowBuilder builder;
    std::unique_ptr<ui::Box> root(builder.Create(
        L"<Window><DataGrid columns=\"Name,100;Count,100;State,100\" rowheight=\"20\" headerheight=\"24\"/></Window>"));
    auto* grid = dynamic_cast<ui::DataGrid*>(root.get());
    Require(grid && grid->GetColumns().size() == 3, "create grid and column definitions from XML");
    grid->SetRows({{L"c"}, {L"b"}, {L"a"}, {L"d"}, {L"e"}});
    grid->SetPos(ui::UiRect(0, 0, 175, 120));
    Require(grid->GetCellText(0, 1).empty(), "short rows expose empty cells");
    Mouse(*grid, ui::kEventMouseButtonDown, 5, 32);
    Mouse(*grid, ui::kEventMouseButtonDown, 5, 72, MK_CONTROL);
    Require(grid->GetSelectedRows() == std::set<int>({0, 2}), "Ctrl adds a disjoint row");
    Mouse(*grid, ui::kEventMouseButtonDown, 5, 92, MK_SHIFT);
    Require(grid->GetSelectedRows() == std::set<int>({2, 3}), "Shift range uses the preceding anchor");
    Mouse(*grid, ui::kEventMouseButtonDown, 5, 92, MK_CONTROL);
    Require(grid->GetSelectedRows() == std::set<int>({2}), "Ctrl removes a selected row");
    std::vector<std::pair<int, bool>> sorts;
    grid->AttachSort([&](int col, bool asc) { sorts.emplace_back(col, asc); });
    Mouse(*grid, ui::kEventMouseButtonDown, 12, 8);
    Mouse(*grid, ui::kEventMouseButtonUp, 12, 8);
    Require(grid->GetCellText(0, 0) == L"a" && grid->GetSourceRow(0) == 2, "sort ascending by clicked header");
    Require(grid->GetSelectedRows() == std::set<int>({2}), "selection follows records after sorting");
    Mouse(*grid, ui::kEventMouseButtonDown, 12, 8);
    Mouse(*grid, ui::kEventMouseButtonUp, 12, 8);
    Require(grid->GetCellText(0, 0) == L"e" && sorts.size() == 2 && !sorts.back().second, "descending sort notification");
    grid->SetScrollPosX(30);
    Mouse(*grid, ui::kEventMouseButtonDown, 70, 6);
    Mouse(*grid, ui::kEventMouseMove, 92, 6);
    Mouse(*grid, ui::kEventMouseButtonUp, 92, 6);
    Require(grid->GetColumns()[0].width == 122 && sorts.size() == 2, "drag divider after horizontal scrolling without sorting");
    Mouse(*grid, ui::kEventMouseButtonDown, 120, 6);
    Mouse(*grid, ui::kEventMouseButtonUp, 120, 6);
    Require(sorts.back().first == 1, "scrolled header hit maps to correct column");
    std::vector<int> reads;
    grid->SetVirtualRows(100000, [&](int row, int column) {
        reads.push_back(row);
        return std::to_wstring(row) + L"-" + std::to_wstring(column);
    });
    Require(reads.empty() && grid->GetCount() == 0, "virtual setup allocates no row controls and reads no cells");
    grid->SetScrollPosY(200005);
    TextProbe render;
    render.Resize(180, 140);
    grid->PaintText(&render);
    Require(!reads.empty() && reads.front() == 10000 && reads.back() <= 10005 && reads.size() <= 18,
            "painting a partial viewport reads only the visible slice");
    Require(render.drawn.count(L"10000-1") && render.drawn.count(L"Count") &&
            render.drawn[L"Count"].left == render.drawn[L"10000-1"].left,
            "header and body share the resized and horizontally scrolled column geometry");
    Mouse(*grid, ui::kEventMouseButtonDown, 40, 26);
    Require(grid->GetSelectedRows() == std::set<int>({10000}), "scrolled row hit returns logical source index");
    ui::EventArgs key;
    key.Type = ui::kEventKeyDown;
    key.chKey = VK_END;
    grid->HandleMessage(key);
    Require(grid->GetFocusedRow() == 99999 && grid->GetScrollPos().cy == grid->GetScrollRange().cy,
            "keyboard End reaches the last virtual row");
    grid->SetRows({});
    Require(grid->GetRowCount() == 0 && grid->GetFocusedRow() == -1 && grid->GetSelectedRows().empty() &&
            grid->GetScrollPos().cy == 0, "shrinking resets scroll, focus and selection");
    CheckLargeSelection();
    CheckReloadedColors();
    CheckInlinePopupSkin();
    CheckWindowInput();
    CheckRowOperations();
    CheckCellPresentation();
    CheckColumnLayoutAndCopy();
    std::puts("PASS: DataGrid frozen columns, header reorder, Excel TSV selection and paged CRUD");
}
