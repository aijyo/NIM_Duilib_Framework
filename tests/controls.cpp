#include "duilib/UIlib.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

struct NumberFilterProbe : ui::NumberEdit {
    using ui::RichEdit::FilterNumberText;
};

void CheckNumberFilter()
{
    // The remaining text excludes the selected range.
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", false, true, L"-1.34", 2) == L"89",
          "keep the existing minus and decimal point");
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", false, true, L"-134", 2) == L".89",
          "allow replacing the selected decimal point");
    Check(NumberFilterProbe::FilterNumberText(L"-.5", false, true, L"", 0) == L"-0.5",
          "normalize a leading decimal in an empty selection");
    Check(NumberFilterProbe::FilterNumberText(L"-.8ab.9", true, false, L"", 0) == L"89",
          "keep only digits in integer mode");
    Check(NumberFilterProbe::FilterNumberText(L"1", false, true, L"-5", 0).empty(),
          "do not place digits before an existing minus");
}

void CheckPages(bool fade)
{
    ui::Box first, second, inserted;
    ui::TabBox tabs;
    tabs.SetAutoDestroy(false);
    tabs.SetFadeSwitch(fade);
    Check(tabs.Add(&first) && tabs.Add(&second) && tabs.AddAt(&inserted, 0), "add tab pages");
    Check(tabs.GetCurSel() == 1 && tabs.GetItemAt(1) == &first, "insert should preserve selected page");
    Check(inserted.GetAlpha() == 0 && !inserted.IsMouseEnabled() && !inserted.IsMouseChildEnabled(),
          "inserted page should not cover the selected page");
    Check(inserted.IsVisible() == fade, "inserted page should follow fade visibility mode");
    Check(tabs.RemoveAt(1) && tabs.GetCurSel() == 0, "remove current tab");
    Check(inserted.IsVisible() && inserted.GetAlpha() == 255 && inserted.IsMouseEnabled()
          && inserted.IsMouseChildEnabled(), "replacement tab must be visible and interactive");
    Check(tabs.RemoveAt(0) && tabs.RemoveAt(0) && tabs.GetCurSel() == -1, "remove all tabs");
}

void CheckAnimatedMutation()
{
    ui::Box first, next, inserted;
    ui::TabBox tabs;
    tabs.SetAutoDestroy(false);
    tabs.SetFadeSwitch(true);
    tabs.Add(&first);
    tabs.Add(&next);
    tabs.SetPos(ui::UiRect(0, 0, 100, 50));
    Check(tabs.SelectItem(1) && tabs.AddAt(&inserted, 0), "switch then insert");
    MSG message;
    const DWORD start = GetTickCount();
    while (first.IsMouseEnabled() && GetTickCount() - start < 4000) {
        while (PeekMessage(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
        Sleep(5);
    }
    Check(!first.IsMouseEnabled() && next.IsMouseEnabled(), "animation must hide the original leaving page");
    Check(tabs.Remove(&inserted) && tabs.SelectItem(0) && tabs.SelectItem(1), "reverse animated selection");
    Check(tabs.Remove(&next), "remove selected page during animation");
    Check(first.GetAlpha() == 255 && first.IsMouseEnabled() && first.GetRenderOffset().x == 0,
          "fallback cancels its outgoing slide and is immediately interactive");
}

void CheckTiles()
{
    ui::Control floating, hidden, shortItem, tallItem, last;
    ui::TileBox tiles;
    tiles.SetAutoDestroy(false);
    tiles.SetFixedWidth(110, false, false);
    tiles.SetFixedHeight(DUI_LENGTH_AUTO, false);
    auto layout = static_cast<ui::TileLayout*>(tiles.GetLayout());
    layout->SetPadding(ui::UiRect(3, 4, 5, 6), false);
    layout->SetChildMargin(4);
    layout->SetItemSize(ui::CSize(50, 0));
    floating.SetFloat(true);
    floating.SetFixedHeight(200, false);
    hidden.SetVisible(false);
    hidden.SetFixedHeight(150, false);
    shortItem.SetFixedHeight(10, false);
    shortItem.SetMaxHeight(12);
    tallItem.SetFixedHeight(10, false);
    tallItem.SetMinHeight(40);
    tallItem.SetMargin(ui::UiRect(0, 3, 0, 7), false);
    last.SetFixedHeight(11, false);
    tiles.Add(&floating);
    tiles.Add(&shortItem);
    tiles.Add(&hidden);
    tiles.Add(&tallItem);
    tiles.Add(&last);
    ui::CSize measured = tiles.EstimateSize(ui::CSize(300, 200));
    Check(measured.cy == 75 && layout->GetColumns() == 2, "tile auto-height must sum each row using its own child bounds");
    tiles.SetPos(ui::UiRect(0, 0, 110, measured.cy));
    Check(tallItem.GetPos().top == 7 && tallItem.GetPos().bottom == 47, "tile must respect both vertical margins");
    Check(last.GetPos().top == 58 && last.GetPos().bottom + 6 == measured.cy, "measured and arranged final row must agree");
}

struct Provider : ui::VirtualListInterface {
    int count = 30;
    ui::Control* CreateElement() override {
        ui::Control* row = new ui::Control;
        row->SetFixedHeight(20, false);
        return row;
    }
    void FillElement(ui::Control* row, int index) override {
        Check(index >= 0 && index < count, "provider received invalid index");
        row->SetDataID(std::to_wstring(index));
    }
    int GetElementtCount() override { return count; }
};

struct Rows : ui::VirtualListBox {
    using ui::VirtualListBox::SetPos;
};

void CheckRows()
{
    ui::GlobalManager::AddClass(L"vscrollbar", L"width=\"12\"");
    Provider provider;
    Rows rows;
    rows.SetDataProvider(&provider);
    rows.SetElementHeight(20);
    rows.InitElement(4);
    rows.SetPos(ui::UiRect(0, 0, 100, 160));
    rows.EnsureVisible(3);
    Check(rows.GetCount() == 4 && rows.GetItemAt(3)->GetPos().top == 60,
          "missing scrollbar and a viewport taller than the pool are supported");
    rows.EnableScrollBar(true, false);
    rows.SetPos(ui::UiRect(0, 0, 100, 40));
    std::vector<int> visible;
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({0,1}), "exclude row on bottom edge");
    rows.SetScrollPosY(19);
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({0,1,2}), "include partially visible rows");
    rows.EnsureVisible(29, true);
    Check(rows.GetScrollPos().cy == 560, "last row must scroll to the reachable endpoint");
    Check(rows.GetItemAt(3)->GetDataID() == L"29", "last pooled control is rebound to last record");
    rows.SetScrollPosY(219);
    rows.GetDisplayCollection(visible);
    Check(visible == std::vector<int>({10,11,12}), "scroll back to a partial viewport");
    for (int record : visible) {
        bool mapped = false;
        for (int i = 0; i < rows.GetCount(); ++i) {
            auto row = rows.GetItemAt(i);
            if (row->GetPos().top == record * 20 && row->GetDataID() == std::to_wstring(record))
                mapped = true;
        }
        Check(mapped, "visible rows must have a matching control");
    }
    provider.count = 2;
    rows.Refresh();
    rows.SetPos(ui::UiRect(0, 0, 100, 40));
    rows.GetDisplayCollection(visible);
    Check(rows.GetCount() == 2 && visible == std::vector<int>({0,1}), "return to default layout after shrinking");
}
}

void RunControlChecks()
{
    CheckNumberFilter();
    CheckPages(false);
    CheckPages(true);
    CheckAnimatedMutation();
    CheckRows();
    CheckTiles();
    std::puts("PASS: tab insertion/removal and fade completion; virtual row layout, scrolling, refresh; mixed-height tiles");
}
