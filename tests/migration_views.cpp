#include "ui_components/tree_grid/tree_grid.h"
#include "ui_components/log_view/log_view.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "TreeGrid/LogView: %s\n", message); std::exit(1); }
}

void Mouse(ui::TreeGrid& tree, ui::EventType type, int x, int y)
{
    ui::EventArgs event;
    event.Type = type;
    event.ptMouse = ui::CPoint(x, y);
    tree.HandleMessage(event);
}

class ViewWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimMigrationViewRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="400,300" shadowattached="false"><VBox><TreeGrid name="tree" height="150" columns="Name,160;Status,100" indent="20"/><LogView name="log" capacity="12"/></VBox></Window>)";
    }
};

void CheckTree(ui::TreeGrid& tree)
{
    using Node = ui::TreeGrid::Node;
    std::vector<Node> nodes = {
        {L"c", L"p", {L"z", L"1"}}, {L"p", L"", {L"B", L"3"}, true},
        {L"d", L"p", {L"a", L"4"}}, {L"r", L"", {L"A", L"2"}}
    };
    Check(tree.SetNodes(nodes) && tree.GetRowCount() == 4, "out-of-order parent links");
    ui::DataGrid* base = &tree;
    base->SetRows({{L"unrelated"}});
    base->SetVirtualRows(100, [](int, int) { return L"unrelated"; });
    base->SetVirtualRowMutators([](const ui::DataGrid::Row&) { return true; },
                                [](const std::set<int>&) { return true; });
    Check(base->AppendRow({L"raw"}) == -1 && !base->RemoveRows({0}) &&
          !base->SetFilterText(L"only a") && !base->SetPage(1, 1) && base->GetRowCount() == 4,
          "base-pointer mutations cannot invalidate the tree projection");
    int sorted = 0;
    tree.AttachSort([&](int column, bool ascending) { if (column == 0 && ascending) ++sorted; });
    Check(tree.SelectNode(L"c") && tree.GetRowForKey(L"c") == 1, "select a stable child key");
    auto cell = tree.GetVisibleCellRect(0, 0);
    const int arrowX = cell.left + MulDiv(12, ui::DpiManager::GetInstance()->GetScale(), 100);
    Mouse(tree, ui::kEventMouseButtonDown, arrowX, (cell.top + cell.bottom) / 2);
    Check(tree.GetRowCount() == 2 && !tree.IsExpanded(L"p") &&
          tree.GetSelectedKeys() == std::set<std::wstring>({L"c"}), "disclosure clicks retain hidden selection");
    Mouse(tree, ui::kEventMouseButtonDown, arrowX, (cell.top + cell.bottom) / 2);
    Check(tree.GetRowCount() == 4 && tree.IsSourceRowSelected(1), "restore child selection when revealed");
    auto header = tree.GetVisibleCellRect(-1, 0);
    Mouse(tree, ui::kEventMouseButtonDown, (header.left + header.right) / 2, (header.top + header.bottom) / 2);
    Mouse(tree, ui::kEventMouseButtonUp, (header.left + header.right) / 2, (header.top + header.bottom) / 2);
    Check(tree.GetKeyAtRow(0) == L"r" && tree.GetKeyAtRow(1) == L"p" &&
          tree.GetKeyAtRow(2) == L"d" && tree.GetKeyAtRow(3) == L"c" &&
          tree.GetCellText(3, 0) == L"z" && tree.IsSourceRowSelected(3) && sorted == 1, "header sorts siblings and preserves selection");
    Check(!tree.SetNodes({{L"x", L"y", {}}, {L"y", L"x", {}}}) &&
          !tree.SetNodes({{L"x", L"missing", {}}}) && !tree.SetNodes({{L"k", {}, {}}, {L"k", {}, {}}}) &&
          tree.GetRowCount() == 4, "reject malformed trees atomically");
    tree.SetExpanded(L"p", false);
    tree.SelectNode(L"r");
    tree.SetExpanded(L"p", true);
    Check(tree.GetSelectedKeys() == std::set<std::wstring>({L"r"}), "a new selection replaces the hidden selection");
    tree.SetExpanded(L"p", false);
    Check(tree.SelectNode(L"d") && tree.IsExpanded(L"p"), "selection reveals ancestors");
    std::vector<Node> deep;
    for (int i = 0; i < 5000; ++i)
        deep.push_back({std::to_wstring(i), i ? std::to_wstring(i - 1) : std::wstring(), {L"item"}, true});
    Check(tree.SetNodes(std::move(deep)) && tree.GetRowCount() == 5000 && tree.GetCount() < 10,
          "deep hierarchies use iterative traversal and virtual rows");
}

void CheckLog(ui::LogView& log)
{
    using Level = ui::LogView::Level;
    Check(log.GetCapacity() == 12 && !log.SetCapacity(0), "XML capacity and invalid setting");
    std::vector<ui::LogView::Entry> batch;
    for (int i = 0; i < 12; ++i)
        batch.push_back({i % 2 ? Level::Error : Level::Info, L"line " + std::to_wstring(i)});
    log.AppendBatch(batch);
    Check(log.GetEntryCount() == 12 && log.GetScrollRange().cy > 0 &&
          log.GetScrollPos().cy == log.GetScrollRange().cy, "follow the last entry");
    log.SelectRow(3);
    log.SelectRow(5, true);
    log.SetScrollPosY(2 * log.GetCellRect(0, 0).GetHeight());
    Check(!log.IsFollowingTail(), "scrolling away pauses following");
    log.AppendBatch({{Level::Info, L"new"}});
    Check(log.GetSelectedText() == L"line 3\r\n\r\nline 5" &&
          log.GetScrollPos().cy == log.GetCellRect(0, 0).GetHeight(), "retention preserves selection and reading position");
    log.SetFilter(Level::Error, L"LINE");
    Check(log.GetRowCount() == 6 && log.GetSelectedText() == L"line 3\r\n\r\nline 5" &&
          log.GetAllText().find(L"new") != std::wstring::npos, "level/text filter and copy-all scope");
    int row = log.GetFocusedRow();
    Check(row >= 0 && log.BeginEdit(row, 0), "open line text selection");
    auto* editor = dynamic_cast<ui::RichEdit*>(log.GetActiveEditor());
    Check(editor && editor->IsReadOnly(), "line selection remains read-only");
    editor->SetSel(0, 4);
    Check(log.GetSelectedText() == L"line", "selected substring takes precedence");
    Check(log.CommitEdit() && log.GetSelectedText() == L"line", "toolbar copy retains a substring after editor focus leaves");
    log.SelectRow(0);
    Check(log.GetSelectedText() == L"line 1", "explicit row selection clears the old text selection");
    ui::DataGrid* base = &log;
    base->SetRows({});
    base->SetVirtualRows(300, [](int, int) { return L"other"; });
    Check(!base->SetFilterText(L"broken") && !base->SetPage(1, 1) && log.GetRowCount() == 6 &&
          log.GetCellText(0, 0) == L"line 1", "base-pointer writes preserve filtered log indices");
    log.SetFollowTail(true);
    log.SetFilter(Level::Debug, L"");
    log.AppendBatch({{Level::Warning, L"end"}});
    Check(log.IsFollowingTail() && log.GetScrollPos().cy == log.GetScrollRange().cy, "resume following");
    Check(log.SetCapacity(2) && log.GetAllText() == L"new\r\n\r\nend", "shrink to most recent entries");
    log.Clear();
    log.AppendBatch({{Level::Debug, L"restart"}});
    Check(log.GetEntryCount() == 1 && log.GetCellText(0, 0) == L"restart", "clear then continue");
}
}

void RunMigrationViewTests()
{
    auto* window = new ViewWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create XML window");
    auto* tree = dynamic_cast<ui::TreeGrid*>(window->FindControl(L"tree"));
    auto* log = dynamic_cast<ui::LogView*>(window->FindControl(L"log"));
    Check(tree && log, "registered controls in window skin");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 400, 300));
    CheckTree(*tree);
    CheckLog(*log);
    ::DestroyWindow(hwnd);
}
