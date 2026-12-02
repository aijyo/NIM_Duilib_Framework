#include "ui_components/navigation_view/navigation_view.h"
#include "ui_components/content_dialog/content_dialog.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* detail)
{
    if (!ok) {
        std::fprintf(stderr, "Navigation/dialog: %s\n", detail);
        std::exit(1);
    }
}

class NavigationDialogWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimNavigationDialogTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="650,350" shadowattached="false">
          <Class name="dialog_action_width" width="103"/>
          <Box>
            <NavigationView name="nav" selectedindex="1" compactthreshold="400">
              <NavigationPage title="Home" icon="H"><Label text="Home"/></NavigationPage>
              <NavigationPage title="Library" icon="L"><Button name="open" text="Edit"/></NavigationPage>
              <NavigationPage title="Settings" icon="S"><RichEdit name="draft" height="30"/></NavigationPage>
            </NavigationView>
            <ContentDialogHost name="dialog" title="Change title" primarybuttonclass="dialog_action_width">
              <RichEdit name="editor" height="32" multiline="false"/>
            </ContentDialogHost>
          </Box></Window>)";
    }
};

class NavigationTransitionWindow : public NavigationDialogWindow {
public:
    std::wstring GetWindowClassName() const override { return L"NimNavigationTransitionTest"; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="640,320" shadowattached="false">
          <Class name="test_motion" respectsystemanimations="false"/>
          <NavigationView name="nav" transition="slide" transitionduration="80" contentclass="test_motion">
            <NavigationPage title="Home"><Button name="home" width="120" height="32"/></NavigationPage>
            <NavigationPage title="Library"><Button name="library" width="120" height="32"/></NavigationPage>
            <NavigationPage title="Settings"><Button name="settings" width="120" height="32"/></NavigationPage>
          </NavigationView></Window>)";
    }
};

void PumpUntil(const std::function<bool()>& done)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        MSG message;
        while (::PeekMessage(&message, nullptr, WM_USER, 0xffff, PM_REMOVE))
            ::DispatchMessage(&message);
        ::Sleep(2);
    }
    Require(done(), "navigation transition completion deadline");
}

void CheckNavigationTransitions()
{
    auto window = new NavigationTransitionWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create navigation transition window");
    auto nav = dynamic_cast<ui::NavigationView*>(window->FindControl(L"nav"));
    auto home = window->FindControl(L"home");
    auto library = window->FindControl(L"library");
    auto settings = window->FindControl(L"settings");
    Require(nav && home && library && settings, "load XML navigation transition");
    const ui::UiRect viewport(0, 0, 640, 320);
    auto layout = [&] { window->GetRoot()->SetPos(viewport); };
    layout();
    const auto rest = home->GetPos();
    const POINT hit = {rest.left + 2, rest.top + 2};
    Require(window->FindControl(hit) == home && !nav->CanGoBack(), "initial page is at rest");

    int changes = 0;
    nav->AttachSelect([&](ui::EventArgs*) { ++changes; return true; });
    Require(nav->SelectItem(1), "start forward slide");
    layout();
    auto moved = library->GetPos();
    Require(moved.left > rest.left && moved.top == rest.top && !home->IsVisible() &&
            window->FindControl(POINT{moved.left + 2, moved.top + 2}) == library &&
            window->FindControl(hit) != library, "forward hit target follows the sliding page");
    Require(nav->GoBack(), "reverse navigation before forward transition finishes");
    layout();
    Require(home->GetPos().left < rest.left && !library->IsVisible() && !nav->CanGoBack(),
            "back enters from the opposite side and hides the interrupted page");
    Require(nav->SelectItem(2) && nav->SelectItem(1), "retarget a running transition");
    layout();
    PumpUntil([&] { return library->GetPos().Equal(rest); });
    Require(changes == 4 && nav->GetCurSel() == 1 && window->FindControl(hit) == library &&
            !home->IsVisible() && !settings->IsVisible(), "rapid navigation settles only on the last page");
    Require(nav->SelectItem(1) && changes == 4 && nav->GoBack() && nav->GetCurSel() == 2 &&
            nav->GoBack() && nav->GetCurSel() == 0 && !nav->CanGoBack() && changes == 6,
            "rapid selections retain history in order and reselecting does not add a visit");

    nav->SetAttribute(L"transition", L"fade");
    Require(nav->SelectItem(2), "select with fade");
    layout();
    Require(settings->GetPos().Equal(rest) && window->FindControl(hit) != settings,
            "fade starts transparent without moving the page");
    PumpUntil([&] { return window->FindControl(hit) == settings; });
    nav->SetAttribute(L"transition", L"fade-slide");
    Require(nav->SelectItem(0), "select with fade and slide");
    layout();
    moved = home->GetPos();
    Require(moved.left > rest.left && window->FindControl(POINT{moved.left + 2, moved.top + 2}) != home,
            "fade-slide starts translated and transparent");
    nav->SetAttribute(L"transitionduration", L"0");
    Require(nav->SelectItem(1), "select with zero duration");
    layout();
    Require(library->GetPos().Equal(rest) && window->FindControl(hit) == library,
            "zero duration immediately places the interactive page at rest");
    nav->SetAttribute(L"transitionduration", L"80");
    nav->SetAttribute(L"transition", L"none");
    Require(nav->SelectItem(2), "select without a transition");
    layout();
    Require(settings->GetPos().Equal(rest) && window->FindControl(hit) == settings,
            "none switches immediately with a positive duration");
    nav->SetAttribute(L"transition", L"slide");
    Require(nav->GoBack(), "start a transition before closing");
    ::DestroyWindow(hwnd);
}
}

void RunNavigationDialogTests()
{
    CheckNavigationTransitions();
    auto window = new NavigationDialogWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create window");
    auto nav = dynamic_cast<ui::NavigationView*>(window->FindControl(L"nav"));
    auto dialog = dynamic_cast<ui::ContentDialogHost*>(window->FindControl(L"dialog"));
    auto editor = window->FindControl(L"editor");
    auto open = window->FindControl(L"open");
    auto draft = dynamic_cast<ui::RichEdit*>(window->FindControl(L"draft"));
    Require(nav && dialog && editor && open && draft, "build nested XML controls");
    Require(nav->GetCount() == 3 && nav->GetCurSel() == 1 && !nav->CanGoBack(), "XML initial page");
    int changes = 0;
    nav->AttachSelect([&](ui::EventArgs*) { ++changes; return true; });
    Require(nav->SelectItem(2) && !open->IsVisible() && draft->IsVisible(), "switch destination");
    draft->SetText(L"unsaved");
    Require(nav->GoBack() && nav->GetCurSel() == 1 && !nav->CanGoBack(), "return to previous destination");
    nav->SetPos(ui::UiRect(0, 0, 200, 300));
    Require(nav->IsCompact(), "compact rail");
    nav->SetPos(ui::UiRect(0, 0, 2000, 300));
    Require(!nav->IsCompact() && nav->SelectItem(2) && draft->GetText() == L"unsaved", "wide rail and retained state");
    nav->SetItemIndex(nav->GetItemAt(2), 0);
    Require(nav->GetCurSel() == 0 && nav->GoBack() && nav->GetCurSel() == 2 && changes == 4, "history survives reordering");
    nav->RemoveAt(0);
    Require(nav->GetCurSel() == 1 && !nav->CanGoBack(), "detached page removed from history");
    int width = 103;
    ui::DpiManager::GetInstance()->ScaleInt(width);
    Require(dialog->GetPrimaryButton()->GetFixedWidth() == width && !dialog->IsVisible(), "dialog part class and startup");
    int results = 0;
    ui::ContentDialogResult last = ui::ContentDialogResult::Primary;
    auto completed = [&](ui::ContentDialogResult result) { ++results; last = result; };
    open->SetFocus();
    Require(dialog->Show(completed) && !dialog->Show(completed) && window->GetFocus() == editor, "show and focus editor");
    window->SendMessage(WM_KEYDOWN, VK_TAB);
    Require(window->GetFocus() == dialog->GetCloseButton(), "tab to secondary action");
    window->SendMessage(WM_KEYDOWN, VK_TAB);
    Require(window->GetFocus() == dialog->GetPrimaryButton(), "tab to primary action");
    window->SendMessage(WM_KEYDOWN, VK_TAB);
    Require(window->GetFocus() == editor, "tab wraps inside dialog");
    window->SendMessage(WM_KEYDOWN, VK_ESCAPE);
    Require(!dialog->IsVisible() && results == 1 && last == ui::ContentDialogResult::Close &&
            window->GetFocus() == open, "Escape dismisses once and restores focus");
    Require(dialog->Show(completed), "reopen dialog");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 650, 350));
    auto buttonRect = dialog->GetPrimaryButton()->GetPosWithScrollOffset();
    POINT point = {(buttonRect.left + buttonRect.right) / 2, (buttonRect.top + buttonRect.bottom) / 2};
    Require(window->FindControl(POINT{1, 1}) == dialog && window->FindControl(point) == dialog->GetPrimaryButton(),
            "scrim shields background while action receives hit testing");
    LPARAM xy = MAKELPARAM(point.x, point.y);
    window->SendMessage(WM_MOUSEMOVE, 0, xy);
    window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, xy);
    window->SendMessage(WM_LBUTTONUP, 0, xy);
    Require(results == 2 && last == ui::ContentDialogResult::Primary && !dialog->Close(), "primary action result");
    Require(dialog->Show(), "open before window destruction");
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML NavigationView transitions, destinations, compact rail, history and modal dialog focus, keys and results");
}
