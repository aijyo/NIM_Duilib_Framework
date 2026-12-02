#include "duilib/UIlib.h"
#include "ui_components/time_picker/time_picker.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "TimePicker: %s\n", message); std::exit(1); }
}

class TimeFixture : public ui::WindowImplBase {
    std::wstring GetWindowClassName() const override { return L"NimTimePickerRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="300,100" shadowattached="false">
            <Class name="time_test_row" normaltextcolor="darkcolor" height="30"/>
            <Class name="time_test_button" width="36"/>
            <TabBox name="tabs"><VBox><TimePicker name="clock" value="23:57:11" showseconds="true"
                itemclass="time_test_row" buttonclass="time_test_button" confirmtext="Apply"/>
            </VBox><VBox/></TabBox></Window>)";
    }
};

void Click(ui::Control* part)
{
    ui::Window* window = part->GetWindow();
    auto bounds = part->GetPosWithScrollOffset();
    POINT center = { (bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2 };
    Require(!bounds.IsRectEmpty() && window->FindControl(center) == part, "mouse hit target");
    const auto pos = MAKELPARAM(center.x, center.y);
    ::SendMessage(window->GetHWND(), WM_LBUTTONDOWN, MK_LBUTTON, pos);
    ::SendMessage(window->GetHWND(), WM_LBUTTONUP, 0, pos);
}

} // namespace

void RunTimePickerTests()
{
    auto window = new TimeFixture;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create real XML window");
    RECT rect = {};
    ::GetClientRect(hwnd, &rect);
    window->GetRoot()->SetPos(ui::UiRect(rect));
    auto picker = dynamic_cast<ui::TimePicker*>(window->FindControl(L"clock"));
    Require(picker && picker->IsShowSeconds() && picker->GetValue() == L"23:57:11", "XML value before precision");
    int count = 0;
    picker->AttachValueChange([&](ui::EventArgs*) { ++count; return true; });
    for (auto bad : {L"24:00", L"00:60", L"12:59:60", L"1:02", L"09:4x", L"180300"})
        Require(!picker->SetValue(bad) && picker->GetValue() == L"23:57:11", "reject malformed time");

    auto edit = picker->GetEditor();
    edit->SetText(L"24:00:00");
    Require(!picker->CommitEdit() && edit->GetText() == L"23:57:11" && count == 0, "invalid edit rolls back");
    picker->SetShowSeconds(false);
    Require(edit->GetText() == L"23:57" && picker->GetValue() == L"23:57", "minute precision");
    picker->SetShowSeconds(true);
    Require(picker->GetValue() == L"23:57:11", "precision toggle preserves stored seconds");
    edit->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_F4);
    HWND popup_handle = picker->GetPopupHWND();
    Require(popup_handle != nullptr, "F4 opens flyout");
    auto popup = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup_handle, GWLP_USERDATA));
    auto hour = dynamic_cast<ui::ListBox*>(popup->FindControl(L"time_hour"));
    auto minute = dynamic_cast<ui::ListBox*>(popup->FindControl(L"time_minute"));
    auto second = dynamic_cast<ui::ListBox*>(popup->FindControl(L"time_second"));
    auto confirm = dynamic_cast<ui::Button*>(popup->FindControl(L"time_confirm"));
    auto last_hour = hour ? dynamic_cast<ui::ListContainerElement*>(hour->GetItemAt(23)) : nullptr;
    Require(last_hour && minute && second && confirm && confirm->GetText() == L"Apply" &&
            last_hour->GetStateTextColor(ui::kControlStateNormal) == L"darkcolor" &&
            hour->GetCurSel() == 23 && minute->GetCurSel() == 57 && second->GetCurSel() == 11,
            "host row style and popup selection");
    for (auto column : {hour, minute, second}) {
        auto bar = column->GetVerticalScrollBar();
        auto selected = column->GetItemAt(column->GetCurSel())->GetPosWithScrollOffset();
        auto heading = column->GetParent()->GetItemAt(0)->GetPos();
        Require(bar && bar->IsVisible() && selected.right == bar->GetPos().left &&
                heading.left == selected.left && heading.right == selected.right &&
                bar->GetThumbStateImage(ui::kControlStateNormal).empty() &&
                !bar->GetThumbStateImage(ui::kControlStateHot).empty(),
                "separate scroll gutter preserves row hit area and centers column heading");
    }
    ::SendMessage(popup_handle, WM_KEYDOWN, VK_HOME, 0);
    ::SendMessage(popup_handle, WM_KEYDOWN, VK_RIGHT, 0);
    ::SendMessage(popup_handle, WM_KEYDOWN, VK_END, 0);
    Require(hour->GetCurSel() == 0 && minute->GetCurSel() == 59 && count == 0, "keyboard drafts across columns");
    ::SendMessage(popup_handle, WM_KEYDOWN, VK_ESCAPE, 0);
    Require(!picker->IsDropDownOpen() && picker->GetValue() == L"23:57:11", "Escape cancels");
    Click(picker->GetItemAt(1));
    Require(picker->IsDropDownOpen(), "chevron opens flyout");
    Click(hour->GetItemAt(22));
    Click(confirm);
    Require(!picker->IsDropDownOpen() && picker->GetValue() == L"22:57:11" && count == 1,
            "mouse selects and confirms once");
    picker->SetShowSeconds(false);
    picker->OpenDropDown();
    Require(!second->IsVisible(), "minute precision hides third column");
    ::SendMessage(picker->GetPopupHWND(), WM_KEYDOWN, VK_HOME, 0);
    ::SendMessage(picker->GetPopupHWND(), WM_KEYDOWN, VK_RETURN, 0);
    Require(!picker->IsDropDownOpen() && picker->GetValue() == L"00:57" && count == 2, "Enter confirms");
    edit->SetFocus();
    edit->SetText(L"09:05");
    window->SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(picker->GetValue() == L"09:05" && count == 3, "commit typed time");
    picker->OpenDropDown();
    auto tabs = static_cast<ui::TabBox*>(window->FindControl(L"tabs"));
    tabs->SelectItem(1);
    Require(!picker->IsDropDownOpen(), "switching tab dismisses popup");
    tabs->SelectItem(0);
    picker->SetEnabled(false);
    picker->OpenDropDown();
    Require(!picker->IsDropDownOpen(), "disabled field cannot open");
    Require(picker->SetValue(L"") && picker->GetValue().empty() && count == 4, "clear selection");
    ::DestroyWindow(hwnd);
    std::puts("PASS: TimePicker validates time, skins popup rows, supports mouse and keyboard commit/cancel");
}
