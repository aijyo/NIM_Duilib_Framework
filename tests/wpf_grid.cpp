#include "ui_components/data_grid/data_grid.h"
#include "ui_components/hot_key_box/hot_key_box.h"
#include <cstdio>
#include <cstdlib>

namespace {
using Grid = ui::DataGrid;

void Require(bool result, const char* message)
{
    if (!result) { std::fprintf(stderr, "WPF grid: %s\n", message); std::exit(1); }
}

class GridWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWpfGridTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override
    {
        return LR"(<Window size="410,175" shadowattached="false"><DataGrid name="grid"
           editors="1:check;2:hotkey" columns="Name,90;Enabled,75;Key,105;Caption,95" /></Window>)";
    }
};

void Mouse(Grid& grid, int display, int column, ui::EventType type, bool edge = false, bool cancelled = false)
{
    const auto cell = grid.GetVisibleCellRect(display, column);
    Require(!cell.IsRectEmpty(), "pointer target is visible");
    ui::EventArgs e;
    e.Type = type;
    e.ptMouse.x = edge ? cell.left + 1 : (cell.left + cell.right) / 2;
    e.ptMouse.y = (cell.top + cell.bottom) / 2;
    e.cancelled = cancelled;
    grid.HandleMessage(e);
}

void Click(Grid& grid, int display, int column, bool edge = false, bool cancelled = false)
{
    Mouse(grid, display, column, ui::kEventMouseButtonDown, edge);
    Mouse(grid, display, column, ui::kEventMouseButtonUp, edge, cancelled);
}

void Key(Grid& grid, TCHAR key)
{
    ui::EventArgs e;
    e.Type = ui::kEventKeyDown;
    e.chKey = key;
    grid.HandleMessage(e);
}
}

void RunWpfGridTests()
{
    BYTE saved[256], cleared[256] = {};
    Require(::GetKeyboardState(saved) && ::SetKeyboardState(cleared), "clear modifier keys");
    auto* window = new GridWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create XML window");
    window->ShowWindow(true, false);
    ::UpdateWindow(hwnd);
    auto* grid = dynamic_cast<Grid*>(window->FindControl(L"grid"));
    Require(grid && grid->GetColumns()[1].editor == Grid::EditorType::Check &&
            grid->GetColumns()[2].editor == Grid::EditorType::HotKey, "XML template editors");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 410, 175));
    grid->SetRows({{L"b", L"false", L"Ctrl+B", L"second"}, {L"a", L"0", L"Alt+A", L"first"}});
    grid->SortByColumn(0);
    Require(grid->MoveColumn(1, 0) && grid->GetSourceRow(0) == 1, "sort and move source column");

    Click(*grid, 0, 1, true);
    Require(grid->GetCellText(0, 1) == L"0", "outside checkbox selects without toggling");
    Click(*grid, 0, 1, false, true);
    Require(grid->GetCellText(0, 1) == L"0", "cancelled release never toggles");
    Click(*grid, 0, 1);
    Require(grid->GetCellText(0, 1) == L"true" && grid->GetCellText(1, 1) == L"false", "clicked sorted source row");
    Key(*grid, VK_SPACE);
    Require(grid->GetCellText(0, 1) == L"false", "Space toggles the focused checkbox");
    grid->SetCellCanEditCallback([](int source, int) { return source != 1; });
    Key(*grid, VK_RETURN);
    Require(grid->GetCellText(0, 1) == L"false", "read-only row respects can-edit");
    grid->SetCellCanEditCallback({});

    Grid::CellTemplate name;
    int paintCalls = 0, invoked = -1;
    name.toolTip = [](const Grid::CellContext& c) { return std::to_wstring(c.sourceRow) + L"/" + c.text; };
    name.paint = [&](ui::IRenderContext* r, const Grid::CellContext& c) {
        ++paintCalls;
        r->DrawColor(c.bounds, 0xff112233);
    };
    name.hitTest = [](const Grid::CellContext& c, ui::CPoint pt) { return pt.x < c.bounds.left + 4; };
    name.invoke = [&](const Grid::CellContext& c) { invoked = c.sourceRow; };
    Require(grid->SetColumnTemplate(0, name) && grid->GetCellToolTip(0, 0) == L"1/a", "cell tooltip follows source");
    Click(*grid, 0, 0);
    Require(invoked == -1, "template hit region excludes body");
    Click(*grid, 0, 0, true);
    Require(invoked == 1, "template hit invokes sorted row");
    auto tipCell = grid->GetVisibleCellRect(0, 0);
    ::SendMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(tipCell.left + 2, tipCell.top + 3));
    Require(grid->GetToolTipText() == L"1/a", "window tooltip lookup uses pointer cell");

    Require(grid->BeginEdit(0, 2), "begin shortcut edit");
    auto* hotkey = dynamic_cast<ui::HotKeyBox*>(grid->GetActiveEditor());
    Require(hotkey && hotkey->GetValue() == L"Alt+A", "native hotkey editor reads correct row");
    ::SendMessage(hwnd, WM_KEYDOWN, VK_F6, 0);
    Require(hotkey->GetValue() == L"F6", "keyboard records shortcut");
    ::SendMessage(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    Require(!grid->IsEditing() && grid->GetCellText(0, 2) == L"Alt+A", "Escape discards shortcut");
    Require(grid->BeginEdit(0, 2), "reopen shortcut editor");
    grid->SetEditorText(L"shift+f7");
    ::SendMessage(hwnd, WM_KEYDOWN, VK_RETURN, 0);
    Require(!grid->IsEditing() && grid->GetCellText(0, 2) == L"Shift+F7", "Enter commits canonical shortcut");

    int created = 0, icons = 0;
    const auto icon = ui::GlobalManager::GetImage(ui::GlobalManager::GetResourcePath() + L"controls\\logo_18x18.png");
    Require(icon && icon->GetFrameCount() > 0, "load template icon from skin");
    Grid::CellTemplate caption;
    caption.icon = [&](const Grid::CellContext&) { ++icons; return icon; };
    caption.createEditor = [&](const Grid::CellContext&) -> ui::Control* { ++created; return new ui::RichEdit; };
    Require(!grid->SetColumnTemplate(3, caption), "reject incomplete editor adapter");
    caption.writeEditor = [](ui::Control* c, const std::wstring& v) { static_cast<ui::RichEdit*>(c)->SetText(v); };
    caption.readEditor = [](ui::Control* c) { return static_cast<ui::RichEdit*>(c)->GetText(); };
    Require(grid->SetColumnTemplate(3, caption), "complete editor adapter");
    std::vector<Grid::Row> model(10000, {L"virtual", L"false", L"", L"old"});
    grid->SetVirtualRows(static_cast<int>(model.size()), [&](int row, int col) { return model[row][col]; });
    grid->SetCellCommitCallback([&](int row, int col, const std::wstring& v) { model[row][col] = v; return true; });
    grid->SetCellValidator([](int, int, const std::wstring& v) { return v == L"bad" ? L"Rejected" : L""; });
    grid->EnsureRowVisible(9010);
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(410, 175);
    grid->PaintText(render.get());
    Require(created == 0 && paintCalls > 0 && paintCalls < 20 && icons > 0 && icons < 20, "only visible cells drawn; no idle editors");
    Require(grid->BeginEdit(9010, 3) && created == 1 && grid->GetEditorText() == L"old", "create one custom editor on demand");
    grid->SetEditorText(L"bad");
    Require(!grid->CommitEdit() && grid->IsEditing() && grid->GetEditError() == L"Rejected", "validator preserves custom draft");
    grid->SetEditorText(L"new");
    Require(grid->MoveColumn(3, 1), "move column while editing");
    grid->SetScrollPosY(0);
    if (grid->IsEditing()) Require(grid->CommitEdit(), "commit offscreen draft");
    Require(model[9010][3] == L"new" && model[0][3] == L"old", "scrolled editor commits original record");
    grid->EnsureRowVisible(50);
    Click(*grid, 50, 1);
    Require(model[50][1] == L"true", "virtual checkbox writes via provider");

    Require(grid->BeginEdit(50, 3), "edit before provider replacement");
    grid->SetEditorText(L"stale draft");
    grid->SetCellCommitCallback([&](int, int, const std::wstring&) {
        grid->SetRows({{L"fresh", L"false", L"F1", L"replacement"}});
        return true;
    });
    Require(!grid->CommitEdit() && !grid->IsEditing() && grid->GetCellText(0, 3) == L"replacement",
            "synchronous provider replacement drops stale write");
    Mouse(*grid, 0, 1, ui::kEventMouseButtonDown);
    grid->SetRows({{L"new data", L"false"}});
    Mouse(*grid, 0, 1, ui::kEventMouseButtonUp);
    Require(grid->GetCellText(0, 1) == L"false", "rebind cancels captured checkbox");
    ::DestroyWindow(hwnd);
    ::SetKeyboardState(saved);
}
