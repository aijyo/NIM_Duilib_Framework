#include "duilib/UIlib.h"
#include "ui_components/split_button/split_button.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* reason)
{
    if (!ok) { std::fprintf(stderr, "SplitButton: %s\n", reason); std::exit(1); }
}

class SplitFixture : public ui::WindowImplBase {
    std::wstring GetWindowClassName() const override { return L"NimSplitButtonRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="330,190" shadowattached="false">
            <Class name="command_part" normaltextcolor="darkcolor"/>
            <Class name="arrow_part" width="41"/>
            <Class name="command_list" padding="5,6,5,6"/>
            <Class name="command_row" height="38" normaltextcolor="textdefaultcolor"/>
            <VBox>
                <SplitButton name="actions" text="Quick add" width="150" height="38"
                    primaryclass="command_part" arrowclass="arrow_part" menuclass="command_list"
                    itemclass="command_row" items="wizard=More|duplicate=More|paste=Paste">
                    <Event type="click" receiver="called" applyattribute="visible=&quot;true&quot;"/>
                </SplitButton>
                <Label name="called" visible="false"/>
            </VBox>
        </Window>)";
    }
};

void Click(ui::Window* window, ui::Control* target)
{
    const auto rc = target->GetPosWithScrollOffset();
    POINT pt = {rc.left + rc.GetWidth() / 2, rc.top + rc.GetHeight() / 2};
    Check(window->FindControl(pt) == target, "part is the hit target");
    auto pos = MAKELPARAM(pt.x, pt.y);
    ::SendMessage(window->GetHWND(), WM_LBUTTONDOWN, MK_LBUTTON, pos);
    ::SendMessage(window->GetHWND(), WM_LBUTTONUP, 0, pos);
}

ui::ListBox* MenuList(ui::SplitButton* button, ui::Window*& popup)
{
    Check(button->IsMenuOpen(), "opened a real flyout");
    popup = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(button->GetPopupHWND(), GWLP_USERDATA));
    RECT rc;
    ::GetClientRect(popup->GetHWND(), &rc);
    popup->GetRoot()->SetPos(ui::UiRect(rc));
    auto root = dynamic_cast<ui::Box*>(popup->GetRoot());
    auto content = dynamic_cast<ui::Box*>(root->GetItemAt(0));
    auto list = dynamic_cast<ui::ListBox*>(content->GetItemAt(0));
    Check(list != nullptr, "popup contains the command list");
    return list;
}

} // namespace

void RunSplitButtonTests()
{
    auto host = new SplitFixture;
    auto hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create host");
    host->GetRoot()->SetPos(ui::UiRect(0, 0, 330, 190));
    auto split = dynamic_cast<ui::SplitButton*>(host->FindControl(L"actions"));
    Check(split && split->GetItems().size() == 3, "configure keyed commands in XML");
    auto primary = dynamic_cast<ui::Button*>(split->GetItemAt(0));
    auto arrow = dynamic_cast<ui::Button*>(split->GetItemAt(split->GetCount() - 1));
    int arrowWidth = 41, rowHeight = 38;
    Check(primary && arrow && primary->GetText() == L"Quick add" &&
          primary->GetStateTextColor(ui::kControlStateNormal) == L"darkcolor" &&
          arrow->GetFixedWidth() == ui::DpiManager::GetInstance()->ScaleInt(arrowWidth), "host XML part skins");
    int primaryInvocations = 0;
    std::vector<std::wstring> commands;
    split->AttachClick([&](ui::EventArgs* e) {
        Check(e->pSender == split, "primary event sender is the composite");
        ++primaryInvocations; return true;
    });
    split->SetCommandCallback([&](const std::wstring& key) {
        Check(!split->IsMenuOpen(), "menu closes before delivering the command");
        commands.push_back(key);
    });

    Click(host, primary);
    Check(primaryInvocations == 1 && !split->IsMenuOpen() && commands.empty() &&
          host->FindControl(L"called")->IsVisible(), "primary click fires native and XML actions exactly once");
    host->FindControl(L"called")->SetVisible(false);
    split->SetCommandEnabled(L"duplicate", false);
    Click(host, arrow);
    ui::Window* popup = nullptr;
    auto list = MenuList(split, popup);
    auto first = dynamic_cast<ui::Button*>(list->GetItemAt(0));
    Check(first && popup->GetFocus() == first && first->GetStateTextColor(ui::kControlStateNormal) == L"textdefaultcolor" &&
          first->GetFixedHeight() == ui::DpiManager::GetInstance()->ScaleInt(rowHeight) &&
          list->GetLayout()->GetPadding().top > 0 && !list->GetItemAt(1)->IsEnabled(), "popup part skin and disabled item");
    list->GetItemAt(1)->Activate();
    Check(commands.empty() && split->IsMenuOpen(), "disabled command cannot run");
    ::SendMessage(popup->GetHWND(), WM_KEYDOWN, VK_DOWN, 0);
    Check(popup->GetFocus() == list->GetItemAt(2), "arrow navigation skips disabled commands");
    ::SendMessage(popup->GetHWND(), WM_KEYDOWN, VK_RETURN, 0);
    Check(commands == std::vector<std::wstring>{L"paste"} && primaryInvocations == 1 &&
          !host->FindControl(L"called")->IsVisible(), "keyboard selection fires only the chosen command");
    split->SetCommandEnabled(L"duplicate", true);
    split->SetFocus();
    ::SendMessage(hwnd, WM_KEYDOWN, VK_F4, 0);
    list = MenuList(split, popup);
    Click(popup, list->GetItemAt(1));
    Check(commands.size() == 2 && commands.back() == L"duplicate" && primaryInvocations == 1,
          "duplicate captions dispatch their own keys");
    Check(!split->SetItems({{L"a", L"one"}, {L"a", L"two"}}) && split->GetItems().size() == 3,
          "duplicate keys reject a replacement atomically");
    split->SetFocus();
    ::SendMessage(hwnd, WM_KEYDOWN, VK_DOWN, 0);
    Check(split->IsMenuOpen(), "Down opens from the primary action");
    ::SendMessage(split->GetPopupHWND(), WM_KEYDOWN, VK_ESCAPE, 0);
    Check(!split->IsMenuOpen() && primaryInvocations == 1 && commands.size() == 2, "Escape cancels");
    if (::IsWindowVisible(hwnd)) Check(host->GetFocus() == primary, "Escape restores primary focus");
    split->OpenMenu();
    split->SetEnabled(false);
    split->Activate();
    Check(!split->OpenMenu() && !split->IsMenuOpen() && primaryInvocations == 1, "disabling closes and blocks both parts");
    split->SetEnabled(true);
    split->SetItems({});
    Check(!split->OpenMenu() && !arrow->IsEnabled() && primary->IsEnabled(), "no commands leaves primary available");
    split->SetItems({{L"single", L"One"}});
    Check(split->OpenMenu(), "replacement can reopen");
    const HWND popupHwnd = split->GetPopupHWND();
    ::DestroyWindow(hwnd);
    Check(!::IsWindow(popupHwnd), "destroying host closes its open popup");
    std::puts("PASS: split action hit targets, XML skins and event, keyboard menu and stable command keys");
}
