#include "ui_components/split_view/split_view.h"
#include "base/win32/path_util.h"
#include "ui_components/tab_view/tab_view.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "Workspace controls: %s\n", message);
        std::exit(1);
    }
}

class WorkspaceWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWorkspaceRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="300,180" shadowattached="false"><VBox>
          <SplitView name="split" height="80" position="60" firstmin="30" secondmin="40" dividerwidth="6">
            <VBox/><VBox/>
          </SplitView>
          <TabView name="tabs" tabwidth="100" selectedindex="2" transition="slide" transitionduration="80">
            <TabPage title="Fixed" closable="false"/>
            <TabPage title="Two"><Button name="two" width="120" height="30"/></TabPage>
            <TabPage title="Three"><Button name="three" width="120" height="30"/></TabPage>
            <TabPage title="Four"><Button name="four" width="120" height="30"/><Label name="nested" text="Child"/></TabPage>
          </TabView></VBox></Window>)";
    }
};

void CheckCloseDuringSplitDrag()
{
    auto* win = new WorkspaceWindow;
    HWND hwnd = win->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create window for interrupted drag");
    win->SetWindowResourcePath(L"controls");
    win->GetRoot()->SetPos(ui::UiRect(0, 0, 300, 180));
    auto split = dynamic_cast<ui::SplitView*>(win->FindControl(L"split"));
    Check(split && win->FindControl(POINT{63, 30}) == split, "hit divider in closing window");
    const std::wstring key = L"regression.close." + std::to_wstring(GetCurrentProcessId()) + L"." +
                             std::to_wstring(GetTickCount());
    split->SetPersistKey(key);
    win->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(63, 30));
    win->SendMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(123, 30));
    const int last = split->GetPosition();
    win->SendMessage(WM_CLOSE);
    ui::SplitView next;
    next.SetPersistKey(key);
    const std::wstring settingsPath = L"Software\\NIM_Duilib_Framework\\Splitters\\" +
                                      nbase::win32::GetCurrentModuleName();
    HKEY settings = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, settingsPath.c_str(), 0, KEY_SET_VALUE, &settings) == ERROR_SUCCESS) {
        ::RegDeleteValueW(settings, key.c_str());
        ::RegCloseKey(settings);
    }
    Check(last == 120 && next.GetPosition() == last, "closing while dragging saves last actual pointer position");
}

void CheckCloseDuringButtonPress()
{
    auto* win = new WorkspaceWindow;
    HWND hwnd = win->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create window for interrupted button press");
    win->SetWindowResourcePath(L"controls");
    win->GetRoot()->SetPos(ui::UiRect(0, 0, 300, 180));
    auto button = dynamic_cast<ui::Button*>(win->FindControl(L"three"));
    Check(button != nullptr, "find visible command in selected page");
    const auto bounds = button->GetPosWithScrollOffset();
    const POINT point = {bounds.left + 5, bounds.top + 5};
    Check(win->FindControl(point) == button, "command receives press before close");
    int clicks = 0;
    button->AttachClick([&](ui::EventArgs*) { ++clicks; return true; });
    win->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y));
    Check(button->IsMouseFocused(), "command is still pressed");
    win->SendMessage(WM_CLOSE);
    Check(clicks == 0, "closing a window cancels an ordinary pressed command");
}

void CheckSplitView(WorkspaceWindow& window)
{
    auto split = dynamic_cast<ui::SplitView*>(window.FindControl(L"split"));
    Check(split && split->GetCount() == 2, "load both XML panes");
    split->SetPos(ui::UiRect(0, 0, 200, 80));
    Check(split->GetPosition() == 60 && split->GetItemAt(1)->GetPos().left == 66, "place horizontal panes");
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(200, 80);
    render->DrawColor(split->GetPos(), 0xffffffff);
    split->AlphaPaint(render.get(), split->GetPos());
    Check(::GetPixel(render->GetDC(), 63, 30) == RGB(0xdc, 0xe4, 0xe0)
          && ::GetPixel(render->GetDC(), 60, 30) == RGB(255, 255, 255),
          "thin divider leaves the outer hit area visually quiet");
    POINT grip = {60, 30};
    Check(window.FindControl(grip) == split, "divider receives pointer input");
    const std::wstring key = L"regression." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount());
    split->SetPersistKey(key);
    int commits = 0;
    split->AttachDragEnd([&commits](ui::EventArgs* e) {
        Check(e->wParam == 154, "report the clamped logical position");
        ++commits;
        return true;
    });
    window.SendMessage(WM_MOUSEMOVE, 0, MAKELPARAM(60, 30));
    split->AlphaPaint(render.get(), split->GetPos());
    Check(::GetPixel(render->GetDC(), 60, 10) == RGB(0xe4, 0xf2, 0xe9)
          && ::GetPixel(render->GetDC(), 63, 40) == RGB(0x64, 0x9b, 0x82),
          "hover shows the full hit area and centered resize grip");
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 30));
    split->AlphaPaint(render.get(), split->GetPos());
    Check(::GetPixel(render->GetDC(), 63, 40) == RGB(0x17, 0x62, 0x4e), "drag strengthens the grip");
    window.SendMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(190, 30));
    Check(commits == 0 && split->GetPosition() == 154, "drag respects far pane minimum");
    window.SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(190, 30));
    Check(commits == 1, "drag commits exactly once");
    ui::SplitView reopened;
    reopened.SetPersistKey(key);
    reopened.SetAttribute(L"position", L"17"); // XML defaults must be order-independent.
    Check(reopened.GetPosition() == 154, "restore last completed drag across instances");
    reopened.SetPosition(25);
    Check(reopened.GetPosition() == 25, "explicit application position overrides restored value");
    std::wstring settingsPath = L"Software\\NIM_Duilib_Framework\\Splitters\\" + nbase::win32::GetCurrentModuleName();
    HKEY settings = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, settingsPath.c_str(), 0, KEY_SET_VALUE, &settings) == ERROR_SUCCESS) {
        ::RegDeleteValueW(settings, key.c_str());
        ::RegCloseKey(settings);
    }
    split->SetPersistKey(L"");
    split->SetHorizontal(false);
    split->SetPosition(5);
    Check(split->GetDividerRect().top == 30 && split->GetItemAt(1)->GetPos().top == 36, "vertical minimum");
    split->SetPos(ui::UiRect(0, 0, 20, 20));
    Check(split->GetItemAt(0)->GetPos().GetHeight() + split->GetItemAt(1)->GetPos().GetHeight() == 14,
          "undersized hosts retain valid nonoverlapping panes");
    split->GetItemAt(0)->SetVisible_(false);
    split->SetPos(ui::UiRect(0, 0, 200, 80));
    Check(split->GetItemAt(1)->GetPos().GetHeight() == 80, "remaining visible pane expands");
    ui::Box third;
    Check(!split->Add(&third), "reject a third pane without taking ownership");
}

void CheckTabView(WorkspaceWindow& window)
{
    auto tabs = dynamic_cast<ui::TabView*>(window.FindControl(L"tabs"));
    Check(tabs && tabs->GetCount() == 4 && window.FindControl(L"nested"), "XML pages and nested content");
    auto layout = [&] { tabs->SetPos(ui::UiRect(0, 80, 210, 180)); };
    layout();
    auto original = tabs->GetItemAt(2);
    auto* firstPage = tabs->GetItemAt(0);
    tabs->SetReorderable(true);
    tabs->ScrollHeader(-1000);
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(15, 92));
    window.SendMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(142, 92));
    window.SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(142, 92));
    Check(tabs->GetItemAt(1) == firstPage && tabs->GetItemAt(tabs->GetCurSel()) == original,
          "drag title reorders inactive page and retains selected page");
    Check(tabs->SetItemIndex(firstPage, 0), "restore tab order");
    layout();
    auto two = window.FindControl(L"two");
    auto three = window.FindControl(L"three");
    auto four = window.FindControl(L"four");
    Check(two && three && four, "load interactive tab bodies");
    original->GetParent()->SetAttribute(L"respectsystemanimations", L"false");
    const auto rest = three->GetPos();
    const POINT hit = {rest.left + 3, rest.top + 3};
    Check(window.FindControl(hit) == three, "initial XML page is at rest and interactive");
    Check(tabs->GetCurSel() == 2 && original->IsVisible() && !tabs->GetItemAt(0)->IsVisible(),
          "initial selection from XML");
    Check(tabs->GetHeaderScrollPos() == 90, "scroll active tab into view");
    auto render = ui::GlobalManager::CreateRenderContext();
    render->Resize(220, 190);
    auto title = dynamic_cast<ui::Button*>(window.FindControl(POINT{150, 92}));
    Check(title && title->GetText() == L"Three", "hit the selected title after header scrolling");
    auto strip = dynamic_cast<ui::ScrollableBox*>(title->GetParent()->GetParent());
    Check(strip && strip->GetHorizontalScrollBar(), "find the horizontally scrolled header strip");
    // The auto-hide scrollbar overlays the underline while hovering. Sample the header underneath it.
    auto scrollBar = strip->GetHorizontalScrollBar();
    scrollBar->SetInternVisible(false);
    int inset = 3;
    ui::DpiManager::GetInstance()->ScaleInt(inset);
    auto checkUnderline = [&](COLORREF fill) {
        render->DrawColor(tabs->GetPos(), 0xffffffff);
        tabs->AlphaPaint(render.get(), tabs->GetPos());
        const auto bounds = title->GetPosWithScrollOffset();
        const int fillY = bounds.top + bounds.GetHeight() / 4; // Above the title glyphs.
        for (int x = tabs->GetPos().left; x < tabs->GetPos().right; ++x) {
            const bool inside = x >= bounds.left + inset && x < bounds.right - inset;
            Check((::GetPixel(render->GetDC(), x, fillY) == fill) == inside, "title fill has the expected inset");
            Check((::GetPixel(render->GetDC(), x, bounds.bottom - 2) == RGB(0x17, 0x62, 0x4e)) == inside,
                  "only the title fill's horizontal span is underlined");
        }
    };
    window.SendMessage(WM_MOUSEMOVE, 0, MAKELPARAM(150, 92));
    const auto closableTitle = title->GetPosWithScrollOffset();
    Check(closableTitle.right < title->GetParent()->GetPosWithScrollOffset().right, "close button owns a separate column");
    checkUnderline(RGB(0xed, 0xf4, 0xef));
    original->SetClosable(false);
    layout();
    title->SetFocus();
    // Focus sets the hot state. Moving off the focused title leaves only its focus fill.
    window.SendMessage(WM_MOUSEMOVE, 0, MAKELPARAM(hit.x, hit.y));
    Check(title->IsFocused() && title->GetState() == ui::kControlStateNormal, "sample focus without hover");
    Check(title->GetPosWithScrollOffset().right == title->GetParent()->GetPosWithScrollOffset().right &&
          title->GetPosWithScrollOffset().right > closableTitle.right, "fixed title takes the former close column");
    checkUnderline(RGB(0xf3, 0xf7, 0xf4));
    scrollBar->SetInternVisible(true);
    original->SetClosable(true);
    layout();
    POINT wheel = {120, 92};
    ::ClientToScreen(window.GetHWND(), &wheel);
    window.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(wheel.x, wheel.y));
    Check(tabs->GetHeaderScrollPos() < 90, "mouse wheel scrolls headers over a button");
    tabs->ScrollHeader(-1000);
    Check(tabs->GetHeaderScrollPos() == 0, "can scroll away from selection");
    int changes = 0;
    tabs->AttachSelect([&](ui::EventArgs*) { ++changes; return true; });
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(130, 92));
    window.SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(130, 92));
    layout();
    Check(tabs->GetCurSel() == 1 && changes == 1 && two->GetPos().left < rest.left &&
          !three->IsVisible() && window.FindControl(hit) == two, "earlier header slides in from the left");
    Check(tabs->SelectItem(3), "switch to a later tab mid-slide");
    layout();
    auto moved = four->GetPos();
    Check(moved.left > rest.left && !two->IsVisible() && window.FindControl(hit) != two &&
          window.FindControl(POINT{moved.left + 3, moved.top + 3}) == four, "later tab slides in from the right");
    Check(tabs->SelectItem(1) && tabs->SelectItem(1), "retarget and reselect the same page");
    layout();
    const DWORD started = GetTickCount();
    while (!two->GetPos().Equal(rest) && GetTickCount() - started < 4000) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, WM_USER, 0xffff, PM_REMOVE)) ::DispatchMessage(&msg);
        ::Sleep(2);
    }
    Check(changes == 3 && two->GetPos().Equal(rest) && !four->IsVisible() && window.FindControl(hit) == two,
          "rapid tab switches settle on the final target with one notification per change");
    tabs->SetAttribute(L"transition", L"fade");
    Check(tabs->SelectItem(3), "select with fade");
    layout();
    Check(four->GetPos().Equal(rest) && window.FindControl(hit) != four, "fade starts transparent at rest");
    tabs->SetAttribute(L"transitionduration", L"0");
    Check(tabs->SelectItem(1), "select with zero duration");
    layout();
    Check(two->GetPos().Equal(rest) && window.FindControl(hit) == two, "zero duration shows the page immediately");
    tabs->SetAttribute(L"transitionduration", L"80");
    tabs->SetAttribute(L"transition", L"none");
    Check(tabs->SelectItem(3), "select with no transition");
    layout();
    Check(four->GetPos().Equal(rest) && window.FindControl(hit) == four, "none immediately restores hit testing");
    tabs->SetAttribute(L"transition", L"fade-slide");
    Check(tabs->SelectItem(1), "select with fade-slide");
    layout();
    Check(two->GetPos().left < rest.left && window.FindControl(hit) != two, "fade-slide starts shifted and transparent");
    Check(tabs->SetItemIndex(original, 0) && tabs->GetItemAt(0) == original && tabs->GetCurSel() == 2,
          "reordering preserves selected page identity");
    Check(!tabs->ClosePage(1), "fixed page cannot close");
    const int beforeClose = changes;
    Check(tabs->ClosePage(2) && tabs->GetCurSel() == 2 && tabs->GetItemAt(2)->GetTitle() == L"Four",
          "closing the active tab mid-transition selects its neighbor");
    layout();
    Check(changes == beforeClose + 1 && four->GetPos().Equal(rest) && window.FindControl(hit) == four,
          "the replacement page is immediately interactive and selected once");
    // The last tab ends at x=210 after it has scrolled fully into view.
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(195, 92));
    window.SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(195, 92));
    Check(tabs->GetCount() == 2 && tabs->GetCurSel() == 1, "close button works in a scrolled header");
    Check(!tabs->SelectItem(3) && !tabs->RemoveAt(100), "invalid page indexes");
    tabs->RemoveAll();
    Check(tabs->GetCount() == 0 && tabs->GetCurSel() == -1, "clear pages and selection");
    ui::TabPage retained;
    tabs->SetAutoDestroy(false);
    Check(tabs->Add(&retained) && tabs->Remove(&retained), "detach externally owned page");
    Check(!retained.GetParent() && !retained.GetWindow() && retained.IsVisible(), "detached page is reusable");
    tabs->SetAutoDestroy(true);
}
}

void RunAdvancedWorkspaceTests()
{
    auto window = new WorkspaceWindow;
    HWND handle = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(handle != nullptr, "create hidden window");
    window->SetWindowResourcePath(L"controls"); // Scrollbar skin images are relative to a window's skin folder.
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 300, 180));
    CheckSplitView(*window);
    CheckTabView(*window);
    ::DestroyWindow(handle);
    CheckCloseDuringSplitDrag();
    CheckCloseDuringButtonPress();
}
