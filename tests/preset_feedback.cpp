#include "ui_components/notification_host/notification_host.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool ok, const char* message)
{
    if (!ok) {
        std::fprintf(stderr, "Preset feedback: %s\n", message);
        std::exit(1);
    }
}

int Scaled(int value) { return ui::DpiManager::GetInstance()->ScaleInt(value); }

class FeedbackWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimPresetFeedbackRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override
    {
        return LR"(<Window size="540,470" shadowattached="false">
          <Class name="local_action" width="94"/>
          <Class name="local_notice" bkcolor="workspace_panel"/>
          <VBox>
            <EmptyState name="empty" height="100"/>
            <EmptyState name="filtered" height="116" title="Filtered" kind="nomatch"
                description="Reset to see all items" actiontext="Clear" actionclass="local_action"/>
            <InfoBar name="first" warningclass="local_notice" severity="warning" text="Offline"
                actiontext="Retry" actionclass="local_action"/>
            <InfoBar name="second" severity="error" text="File error" actiontext="Replace" closable="false"/>
            <CommandBar name="bar">
              <Button class="preset_command" name="open" text="Open"/>
              <Control class="preset_command_separator" name="line"/>
              <Button class="preset_command_icon" name="locked" text="!" enabled="false" tooltiptext="Locked"/>
              <Control class="preset_command_spacer" name="gap"/>
              <Button class="preset_command" name="help" text="Help"/>
            </CommandBar>
            <NotificationHost name="stack" maxvisible="2" duration="0"/>
          </VBox>
        </Window>)";
    }
};

ui::Label* FindText(ui::Control* control, const std::wstring& text)
{
    auto label = dynamic_cast<ui::Label*>(control);
    if (label && label->GetText() == text) return label;
    auto box = dynamic_cast<ui::Box*>(control);
    if (box) {
        for (int i = 0; i < box->GetCount(); ++i) {
            auto result = FindText(box->GetItemAt(i), text);
            if (result) return result;
        }
    }
    return nullptr;
}

void Click(FeedbackWindow* window, ui::Control* control)
{
    Require(control != nullptr && control->IsVisible(), "visible mouse target");
    const auto r = control->GetPos();
    Require(r.GetWidth() > 0 && r.GetHeight() > 0, "laid-out mouse target");
    const LPARAM point = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    window->SendMessage(WM_MOUSEMOVE, 0, point);
    window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
    window->SendMessage(WM_LBUTTONUP, 0, point);
}

void CheckEmpty(FeedbackWindow* window)
{
    auto empty = dynamic_cast<ui::EmptyState*>(window->FindControl(L"empty"));
    auto filtered = dynamic_cast<ui::EmptyState*>(window->FindControl(L"filtered"));
    Require(empty && filtered && empty->GetKind() == ui::EmptyState::Kind::Empty &&
            filtered->GetKind() == ui::EmptyState::Kind::NoMatch, "two XML empty-state kinds");
    Require(FindText(empty, L"\u6682\u65e0\u6570\u636e") &&
            FindText(filtered, L"Filtered") && FindText(filtered, L"Reset to see all items"),
            "default title and per-instance title and description");
    auto clear = FindText(filtered, L"Clear");
    Require(clear && clear->GetFixedWidth() == Scaled(94),
            "window-local action class on nested button");
    int clearClicks = 0, otherClicks = 0;
    empty->AttachAction([&](ui::EventArgs*) { ++otherClicks; return true; });
    filtered->AttachAction([&](ui::EventArgs*) { ++clearClicks; return true; });
    Click(window, clear);
    Require(clearClicks == 1 && otherClicks == 0, "actions stay local to their instance");
    filtered->SetActionText(L"");
    Require(!clear->IsVisible(), "omit the optional action");
    filtered->SetTitle(L"");
    Require(FindText(filtered, L"\u6ca1\u6709\u5339\u914d\u7ed3\u679c"), "restore kind-specific title");
    filtered->SetKind(ui::EmptyState::Kind::Empty);
    Require(FindText(filtered, L"\u6682\u65e0\u6570\u636e"), "switch the default title with the data state");
}

void CheckNotices(FeedbackWindow* window)
{
    auto first = dynamic_cast<ui::InfoBar*>(window->FindControl(L"first"));
    auto second = dynamic_cast<ui::InfoBar*>(window->FindControl(L"second"));
    Require(first && second && first->GetText() == L"Offline" && second->GetText() == L"File error",
            "parse independent message text");
    Require(first->GetSeverity() == ui::InfoBar::Severity::Warning && first->GetBkColor() == L"workspace_panel" &&
            second->GetSeverity() == ui::InfoBar::Severity::Error && second->GetBkColor() == L"preset_error_bg",
            "severity palette and per-window class");
    first->SetSeverity(ui::InfoBar::Severity::Info);
    Require(first->GetBkColor() == L"preset_info_bg", "information palette");
    first->SetSeverity(ui::InfoBar::Severity::Success);
    Require(first->GetBkColor() == L"workspace_tint", "success palette");
    first->SetSeverity(ui::InfoBar::Severity::Warning);
    Require(first->GetBkColor() == L"workspace_panel", "restore the per-instance warning class");
    auto retry = FindText(first, L"Retry");
    auto close = FindText(first, L"\u00d7");
    auto otherClose = FindText(second, L"\u00d7");
    Require(retry && close && otherClose && !otherClose->IsVisible(), "optional closing affordance");
    int retries = 0, replaced = 0, closed = 0;
    first->AttachAction([&](ui::EventArgs*) { ++retries; return true; });
    second->AttachAction([&](ui::EventArgs*) { ++replaced; return true; });
    first->AttachClose([&](ui::EventArgs*) { ++closed; return true; });
    Click(window, retry);
    Require(retries == 1 && !replaced && first->IsVisible(), "retry keeps the correct notice open");
    const int before = second->GetPos().top;
    Click(window, close);
    Require(!first->IsVisible() && second->IsVisible() && closed == 1, "dismiss only the issuing notice");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 540, 470));
    Require(second->GetPos().top < before, "dismissal frees notice row space");
    first->SetActionText(L"");
    first->SetVisible(true);
    first->SetText(L"Ready");
    Require(first->GetText() == L"Ready" && !retry->IsVisible(), "reopen an updated notice without an action");
    second->SetClosable(true);
    Require(otherClose->IsVisible(), "enable local dismissal again");
}

void CheckStack(FeedbackWindow* window)
{
    auto* stack = dynamic_cast<ui::NotificationHost*>(window->FindControl(L"stack"));
    Require(stack != nullptr, "stack factory");
    int actions = 0;
    stack->Show(L"first", ui::InfoBar::Severity::Error, L"Open", [&]() { ++actions; });
    stack->Show(L"second");
    auto* oldest = stack->GetItemAt(0);
    stack->Show(L"third");
    Require(stack->GetCount() == 2 && stack->GetItemAt(1) == oldest, "bounded stack reuses oldest row");
    auto* third = dynamic_cast<ui::InfoBar*>(oldest);
    Require(third && third->GetText() == L"third" && third->GetSeverity() == ui::InfoBar::Severity::Info,
            "recycled notice updates content and severity");
    auto* action = third->GetItemAt(2);
    Require(!action->IsVisible(), "recycled row clears old action");
    stack->SetAttribute(L"duration", L"30");
    stack->Show(L"fourth", ui::InfoBar::Severity::Success, L"Run", [&]() { actions += 10; });
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 540, 470));
    Click(window, FindText(stack, L"Run"));
    Require(actions == 10, "new action fires once");
    const DWORD start = GetTickCount();
    while (stack->GetCount() == 2 && GetTickCount() - start < 2000) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessage(&msg);
        Sleep(1);
    }
    Require(stack->GetCount() == 1 && stack->GetItemAt(0) == third, "only timed notice expires");
    stack->Show(L"pending at window destruction");
}

void CheckCommands(FeedbackWindow* window)
{
    auto bar = dynamic_cast<ui::CommandBar*>(window->FindControl(L"bar"));
    auto open = dynamic_cast<ui::Button*>(window->FindControl(L"open"));
    auto help = dynamic_cast<ui::Button*>(window->FindControl(L"help"));
    auto locked = dynamic_cast<ui::Button*>(window->FindControl(L"locked"));
    auto separator = window->FindControl(L"line");
    auto gap = window->FindControl(L"gap");
    Require(bar && open && help && locked && separator && gap && open->GetText() == L"Open" &&
            locked->GetToolTipText() == L"Locked" && !locked->IsEnabled(), "keep native XML command attributes");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 540, 470));
    Require(separator->GetPos().GetWidth() == Scaled(1) &&
            gap->GetPos().GetWidth() > open->GetPos().GetWidth(), "separator and flexible command spacer");
    const int initialRight = help->GetPos().right, initialLeft = open->GetPos().left;
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 620, 470));
    Require(help->GetPos().right == initialRight + 80 && open->GetPos().left == initialLeft,
            "right commands follow resize while left commands stay anchored");
    int opened = 0, forbidden = 0, helped = 0;
    open->AttachClick([&](ui::EventArgs*) { ++opened; return true; });
    locked->AttachClick([&](ui::EventArgs*) { ++forbidden; return true; });
    help->AttachClick([&](ui::EventArgs*) { ++helped; return true; });
    Click(window, open);
    Click(window, locked);
    help->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(opened == 1 && forbidden == 0 && helped == 1, "mouse, disabled and keyboard command activation");
}

} // namespace

void RunPresetFeedbackTests()
{
    auto window = new FeedbackWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create feedback skin");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 540, 470));
    CheckEmpty(window);
    CheckNotices(window);
    CheckCommands(window);
    CheckStack(window);
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML feedback presets, isolated action/close events and native command layout");
}
