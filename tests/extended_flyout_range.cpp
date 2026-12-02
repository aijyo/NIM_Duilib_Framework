#include "duilib/UIlib.h"
#include "ui_components/date_range_picker/date_range_picker.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "Flyout/date range: %s\n", message); std::exit(1); }
}

class Fixture : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimFlyoutRangeRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="320,160" shadowattached="false">
            <Class name="range_custom_action" width="58"/>
            <Class name="range_custom_apply" width="74"/>
            <VBox>
            <Button name="anchor" height="36" text="Filters"/>
            <Flyout name="details" popupwidth="242" popupheight="154"><VBox>
                <RichEdit name="query" height="36" multiline="false"/>
                <Option name="first" group="level" text="One" height="30"/>
                <Option name="second" group="level" text="Two" height="30"/>
            </VBox></Flyout>
            <DateRangePicker name="range" enddate="2024-03-02" startdate="2024-02-27"
                mindate="2024-02-23" maxdate="2024-03-15" normaltextcolor="textdefaultcolor"
                promptcolor="darkcolor" applybuttonclass="range_custom_apply" buttonclass="range_custom_action"/>
        </VBox></Window>)";
    }
};

void Layout(ui::Window* window)
{
    RECT client = {};
    ::GetClientRect(window->GetHWND(), &client);
    window->GetRoot()->SetPos(ui::UiRect(client));
}

ui::Control* CALLBACK MatchDay(ui::Control* control, LPVOID value)
{
    auto button = dynamic_cast<ui::Button*>(control);
    return button && button->GetText() == *static_cast<std::wstring*>(value) ? button : nullptr;
}

void ChooseDay(ui::Calendar* calendar, int day)
{
    std::wstring text = std::to_wstring(day);
    auto control = calendar->FindControl(MatchDay, &text, UIFIND_VISIBLE | UIFIND_ENABLED);
    Require(control != nullptr, "requested day is enabled and visible");
    Layout(calendar->GetWindow());
    const auto rect = control->GetPosWithScrollOffset();
    POINT point = {rect.left + rect.GetWidth() / 2, rect.top + rect.GetHeight() / 2};
    Require(calendar->GetWindow()->FindControl(point) == control, "day has a mouse hit region");
    auto hwnd = calendar->GetWindow()->GetHWND();
    auto location = MAKELPARAM(point.x, point.y);
    ::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, location);
    ::SendMessage(hwnd, WM_LBUTTONUP, 0, location);
}

void CheckFlyout(Fixture* host, ui::Button* anchor, ui::Flyout* flyout)
{
    HWND owner = host->GetHWND();
    auto query = dynamic_cast<ui::RichEdit*>(flyout->FindContent(L"query"));
    Require(query && !flyout->IsOpen(), "arbitrary nested XML resolved before opening");
    MONITORINFO monitor = {sizeof(MONITORINFO)};
    ::GetMonitorInfo(::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    ::SetWindowPos(owner, nullptr, monitor.rcWork.right - 130, monitor.rcWork.bottom - 50, 320, 160,
                   SWP_NOACTIVATE | SWP_NOZORDER);
    Layout(host);
    auto closes = std::make_shared<int>(0);
    flyout->AttachClosed([closes]() { ++*closes; });
    Require(flyout->ShowAt(anchor), "open at real control");
    HWND popup = flyout->GetPopupHWND();
    RECT bounds;
    ::GetWindowRect(popup, &bounds);
    POINT top = {anchor->GetPos().left, anchor->GetPos().top};
    ::ClientToScreen(owner, &top);
    Require(bounds.bottom <= top.y && bounds.right <= monitor.rcWork.right &&
            ::GetWindow(popup, GW_OWNER) == owner, "popup flips above and stays inside work area");
    query->SetFocus();
    query->SetText(L"retained");
    Require(query->GetWindow()->GetFocus() == query, "popup editor can receive focus");
    ::SendMessage(popup, WM_IME_STARTCOMPOSITION, 0, 0);
    ::SendMessage(popup, WM_KEYDOWN, VK_ESCAPE, 0);
    Require(flyout->IsOpen(), "IME composition owns Escape");
    ::SendMessage(popup, WM_IME_ENDCOMPOSITION, 0, 0);
    ::SendMessage(popup, WM_KEYDOWN, VK_ESCAPE, 0);
    Require(!flyout->IsOpen() && *closes == 1, "Escape dismisses exactly once");
    if (::IsWindowVisible(owner)) Require(host->GetFocus() == anchor, "focus restored to trigger");
    Require(flyout->ShowAt(anchor) && query->GetText() == L"retained", "reopen retains editor contents");
    auto one = dynamic_cast<ui::Option*>(flyout->FindContent(L"first"));
    auto two = dynamic_cast<ui::Option*>(flyout->FindContent(L"second"));
    one->Selected(true); two->Selected(true);
    Require(!one->IsSelected() && two->IsSelected(), "option groups belong to the popup");
    ::SendMessage(owner, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(280, 126));
    ::SendMessage(owner, WM_LBUTTONUP, 0, MAKELPARAM(280, 126));
    MSG message;
    while (::PeekMessage(&message, popup, WM_APP, 0xBFFF, PM_REMOVE)) ::DispatchMessage(&message);
    Require(!flyout->IsOpen() && *closes == 2, "outside pointer dismisses once");
    flyout->Close();
    Require(*closes == 2, "duplicate dismissal is silent");
}

void CheckRange(ui::DateRangePicker* range)
{
    Require(range->GetStartDate() == L"2024-02-27" && range->GetEndDate() == L"2024-03-02",
            "XML endpoints can appear in either order");
    int changes = 0;
    range->AttachValueChange([&](ui::EventArgs*) { ++changes; return true; });
    Require(!range->SetValue(L"2024-02-30", L"2024-03-01") &&
            !range->SetValue(L"2024-03-02", L"2024-03-01") &&
            !range->SetValue(L"2024-02-22", L"2024-03-01") &&
            !range->SetValue(L"2024-02-27", L"") && changes == 0, "reject invalid or incomplete values");
    range->OpenDropDown();
    auto popup = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(range->GetPopupHWND(), GWLP_USERDATA));
    Require(popup != nullptr, "date range opens a real Flyout");
    auto calendar = dynamic_cast<ui::Calendar*>(popup->FindControl(L"range_calendar"));
    auto apply = dynamic_cast<ui::Button*>(popup->FindControl(L"range_apply"));
    auto clear = dynamic_cast<ui::Button*>(popup->FindControl(L"range_clear"));
    Require(calendar && apply && clear && calendar->GetHighlightedEnd() == L"2024-03-02", "load committed overlay");
    int apply_width = 74, clear_width = 58;
    Require(apply->GetFixedWidth() == ui::DpiManager::GetInstance()->ScaleInt(apply_width) &&
            clear->GetFixedWidth() == ui::DpiManager::GetInstance()->ScaleInt(clear_width),
            "common and primary action skins resolve in host order-independently");
    ChooseDay(calendar, 29);
    Require(!apply->IsEnabled() && calendar->GetHighlightedStart() == L"2024-02-29" &&
            calendar->GetHighlightedEnd().empty() && changes == 0, "first date remains a draft");
    ::SendMessage(range->GetPopupHWND(), WM_KEYDOWN, VK_ESCAPE, 0);
    Require(!range->IsDropDownOpen() && range->GetStartDate() == L"2024-02-27" && changes == 0,
            "Escape cancels incomplete draft");
    range->OpenDropDown();
    Require(calendar->MoveMonth(1), "navigate across month and leap day");
    ChooseDay(calendar, 7);
    Require(calendar->MoveMonth(-1), "navigate back for a reversed mouse selection");
    ChooseDay(calendar, 29);
    Require(calendar->GetHighlightedStart() == L"2024-02-29" && calendar->GetHighlightedEnd() == L"2024-03-07" &&
            apply->IsEnabled() && changes == 0, "inclusive ordered draft spans months");
    apply->Activate();
    Require(!range->IsDropDownOpen() && changes == 1 && range->GetStartDate() == L"2024-02-29" &&
            range->GetEndDate() == L"2024-03-07" &&
            range->GetStateTextColor(ui::kControlStateNormal) == L"textdefaultcolor",
            "Apply emits one complete change and keeps the configured value color");
    range->OpenDropDown();
    clear->Activate();
    ::SendMessage(range->GetPopupHWND(), WM_KEYDOWN, VK_ESCAPE, 0);
    Require(range->GetEndDate() == L"2024-03-07" && changes == 1, "cancel clear preserves committed dates");
    range->OpenDropDown();
    clear->Activate();
    apply->Activate();
    Require(range->GetStartDate().empty() && range->GetEndDate().empty() && changes == 2 &&
            range->GetStateTextColor(ui::kControlStateNormal) == L"darkcolor", "confirm clear and restore prompt color");
    range->OpenDropDown();
    apply->Activate();
    Require(changes == 2 && !range->IsDropDownOpen(), "unchanged confirm is silent");
    Require(range->SetValue(L"2024-02-25", L"2024-03-14", false) &&
            range->SetRange(L"2024-02-29", L"2024-03-05") &&
            range->GetStartDate() == L"2024-02-29" && range->GetEndDate() == L"2024-03-05",
            "bounds clamp both committed endpoints");
    Require(!range->SetRange(L"2025-02-29", L"") && changes == 2, "invalid bounds are atomic");
    range->DetachEvent(ui::kEventValueChange);
}

} // namespace

void RunExtendedFlyoutRangeTests()
{
    auto host = new Fixture;
    HWND owner = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(owner != nullptr, "create host");
    auto flyout = dynamic_cast<ui::Flyout*>(host->FindControl(L"details"));
    auto range = dynamic_cast<ui::DateRangePicker*>(host->FindControl(L"range"));
    auto anchor = dynamic_cast<ui::Button*>(host->FindControl(L"anchor"));
    Require(anchor && flyout && range, "XML factory creates extended controls");
    CheckFlyout(host, anchor, flyout);
    CheckRange(range);
    ui::Flyout surviving;
    auto edit = new ui::RichEdit;
    surviving.Add(edit);
    Require(surviving.ShowAt(anchor), "open external flyout");
    edit->SetText(L"draft");
    HWND previous = surviving.GetPopupHWND();
    ::DestroyWindow(owner);
    Require(!surviving.IsOpen() && !::IsWindow(previous), "owner destruction detaches surviving flyout");
    auto next = new Fixture;
    HWND other = next->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(other && surviving.ShowAt(next->FindControl(L"anchor")) && edit->GetText() == L"draft",
            "remount editor with retained text in another host");
    ::DestroyWindow(other);
    std::puts("PASS: anchored flyout dismissal and lifetime; transactional date ranges");
}
