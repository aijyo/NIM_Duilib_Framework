#include "ui_components/data_grid/data_grid.h"
#include "ui_components/pager/pager.h"
#include <cstdio>
#include <cstdlib>
#include <climits>

namespace {
void Check(bool passed, const char* message)
{
    if (passed) return;
    std::fprintf(stderr, "Paging: %s\n", message);
    std::exit(1);
}

class PageWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimPagingTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="540,250" shadowattached="false">
          <Class name="paging_test_button" width="75" height="28"/>
          <Class name="paging_test_item" height="30"/>
          <VBox><DataGrid name="grid" columns="Record,180;State,120" editors="0:text" pagesize="2"/>
          <Pager name="pager" page="2" pagesizes="2,4,8" pagesize="2" total="5"
                 buttonclass="paging_test_button" itemclass="paging_test_item"/></VBox></Window>)";
    }
};

void Click(ui::Window* window, ui::Control* control)
{
    const ui::UiRect rc = control->GetPosWithScrollOffset();
    const LPARAM point = MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
    ::SendMessage(window->GetHWND(), WM_MOUSEMOVE, 0, point);
    ::SendMessage(window->GetHWND(), WM_LBUTTONDOWN, MK_LBUTTON, point);
    ::SendMessage(window->GetHWND(), WM_LBUTTONUP, 0, point);
}

void CheckGrid(ui::DataGrid* grid)
{
    std::vector<ui::DataGrid::Row> records{
        {L"delta",L"seen"}, {L"alpha",L"seen"}, {L"foxtrot",L"seen"},
        {L"bravo",L"omit"}, {L"charlie",L"seen"}, {L"echo",L"omit"}, {L"golf",L"seen"}};
    int reads = 0;
    grid->SetVirtualRows(static_cast<int>(records.size()), [&](int row, int col) {
        ++reads;
        return records[row][col];
    });
    grid->SetVirtualRowMutators([&](const ui::DataGrid::Row& row) {
        records.push_back(row);
        return true;
    }, [&](const std::set<int>& rows) {
        for (auto it = rows.rbegin(); it != rows.rend(); ++it) records.erase(records.begin() + *it);
        return true;
    });
    Check(grid->GetPageSize() == 2 && grid->GetRowCount() == 2 && grid->GetFilteredRowCount() == 7,
          "initial XML page size and full matching count");
    grid->SetPage(3, 2);
    Check(reads == 0 && grid->GetSourceRow(0) == 4 && grid->GetDisplayRow(0) == -1,
          "unfiltered virtual paging reads no cells");
    grid->SortByColumn(0);
    Check(grid->GetCellText(0, 0) == L"echo" && grid->GetCellText(1, 0) == L"foxtrot",
          "sort is global before selecting the third page");
    grid->SetFilterText(L"SEEN");
    Check(grid->GetPage() == 1 && grid->GetFilteredRowCount() == 5 &&
          grid->GetCellText(0, 0) == L"alpha" && grid->GetCellText(1, 0) == L"charlie",
          "query filters every page and starts at page one");
    grid->SelectRow(0);
    grid->SelectRow(1, true);
    grid->SetPage(3, 2);
    Check(grid->GetSelectedRows().empty() && grid->GetRowCount() == 1 && grid->GetSourceRow(0) == 6,
          "new page excludes former selections");
    grid->SelectRow(0);
    Check(grid->RemoveRows(grid->GetSelectedRows()) && grid->GetPage() == 2 &&
          grid->GetFilteredRowCount() == 4 && records.back()[0] == L"echo",
          "deleting last-page final record repositions to the preceding page");
    int freshlyAdded = grid->AppendRow({L"aardvark", L"seen"});
    Check(grid->ShowSourceRow(freshlyAdded) && grid->GetPage() == 1 && grid->GetDisplayRow(freshlyAdded) == 0,
          "find a new immutable source under the combined filter and sort");
    int filteredOut = grid->AppendRow({L"hidden", L"omit"});
    Check(!grid->ShowSourceRow(filteredOut), "off-filter insertion remains hidden");
    grid->SetFilterText(L"nothing matches");
    Check(grid->GetPage() == 0 && grid->GetRowCount() == 0 && grid->GetFilteredRowCount() == 0,
          "empty results expose zero pages");
    grid->SetFilterText(L"");
    grid->SetRows({{L"A", L"one"}, {L"B", L"two"}, {L"C", L"three"}, {L"D", L"four"}, {L"E", L"five"}});
}

void CheckPager(PageWindow* host, ui::DataGrid* grid, ui::Pager* pager)
{
    int styleWidth = 75, rowHeight = 30;
    Check(pager->GetPage() == 2 && pager->GetPageCount() == 3 &&
          pager->GetPreviousButton()->GetFixedWidth() == ui::DpiManager::GetInstance()->ScaleInt(styleWidth),
          "XML order, configured classes and initial page");
    auto sync = [&] { pager->SetState(grid->GetFilteredRowCount(), grid->GetPage(), grid->GetPageSize()); };
    sync();
    int requests = 0;
    pager->SetPageRequest([&](int page, int size) {
        ++requests;
        const bool accepted = grid->SetPage(page, size);
        sync();
        return accepted;
    });
    grid->SetCellValidator([](int, int, const std::wstring& text) {
        return text.empty() ? std::wstring(L"required") : std::wstring();
    });
    Check(grid->BeginEdit(0, 0), "begin editable paged cell");
    grid->SetEditorText(L"");
    Click(host, pager->GetNextButton());
    Check(requests == 1 && grid->IsEditing() && grid->GetPage() == 1 && pager->GetPage() == 1 &&
          !grid->GetEditError().empty() && host->GetFocus() == grid->GetActiveEditor(),
          "real mouse click refuses to page and retains an invalid editable draft");
    grid->SetEditorText(L"saved");
    Click(host, pager->GetNextButton());
    Check(requests == 2 && grid->GetPage() == 2 && grid->GetCellText(0, 0) == L"C",
          "valid edit commits when a pager button takes focus");
    pager->GetPreviousButton()->Activate();
    Check(requests == 3 && grid->GetCellText(0, 0) == L"saved", "committed edit persists on return");

    pager->GetSizeButton()->Activate();
    HWND popup = nullptr;
    while ((popup = ::FindWindowExW(nullptr, popup, L"NimDuilibFlyout", nullptr)) != nullptr)
        if (::GetWindow(popup, GW_OWNER) == host->GetHWND() && ::IsWindowVisible(popup)) break;
    Check(popup != nullptr, "page-size button opens an anchored menu");
    auto popupWindow = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup, GWLP_USERDATA));
    RECT client;
    ::GetClientRect(popup, &client);
    popupWindow->GetRoot()->SetPos(ui::UiRect(client));
    auto root = dynamic_cast<ui::Box*>(popupWindow->GetRoot());
    auto content = dynamic_cast<ui::Box*>(root->GetItemAt(0));
    auto list = dynamic_cast<ui::ListBox*>(content->GetItemAt(0));
    Check(list && list->GetCount() == 3 && list->GetItemAt(1)->GetFixedHeight() ==
          ui::DpiManager::GetInstance()->ScaleInt(rowHeight), "all configured page-size options use the XML style");
    Click(popupWindow, list->GetItemAt(1));
    Check(requests == 4 && !::IsWindowVisible(popup) && grid->GetPageSize() == 4 &&
          grid->GetRowCount() == 4 && pager->GetPageCount() == 2, "page-size selection updates the bound grid");
    pager->SetState(0, 5, 4);
    Check(pager->GetPageCount() == 0 && !pager->GetPreviousButton()->IsEnabled() &&
          !pager->GetNextButton()->IsEnabled(), "empty navigation has disabled boundaries");
    pager->SetState(INT_MAX, INT_MAX, 1);
    Check(pager->GetPageCount() == INT_MAX && !pager->GetNextButton()->IsEnabled(), "page count cannot overflow");
    pager->SetPageRequest({});
    grid->SetCellValidator({});
}
} // namespace

void RunPagingTests()
{
    auto host = new PageWindow;
    HWND window = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(window != nullptr, "create paging test window");
    host->GetRoot()->SetPos(ui::UiRect(0, 0, 540, 250));
    auto grid = dynamic_cast<ui::DataGrid*>(host->FindControl(L"grid"));
    auto pager = dynamic_cast<ui::Pager*>(host->FindControl(L"pager"));
    Check(grid && pager, "registered XML controls");
    CheckGrid(grid);
    CheckPager(host, grid, pager);
    ::DestroyWindow(window);
    std::puts("PASS: global sorting and filtering with paged DataGrid CRUD, page-size menu, rejected edits");
}
