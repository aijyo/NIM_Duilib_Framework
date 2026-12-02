#include "duilib/UIlib.h"
#include "ui_components/search_combo/search_combo.h"
#include "ui_components/date_picker/date_picker.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) { std::fprintf(stderr, "Advanced input: %s\n", message); std::exit(1); }
}

class FieldsWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimInputPickerRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window size=\"340,340\" shadowattached=\"false\"><Class name=\"search_init\" selectedindex=\"1\"/><TabBox name=\"tabs\">"
               L"<VBox><SearchComboBox class=\"search_init\" name=\"search\" items=\"Alpha|Beta|Alpine\" emptytext=\"No candidates\"/>"
               L"<DatePicker name=\"date\" showtime=\"true\" mindate=\"2024-02-01\" maxdate=\"2024-03-31\""
               L" value=\"2024-02-29 08:45:12\"/><Calendar name=\"month\" value=\"2024-02-29\"/></VBox>"
               L"<VBox/></TabBox></Window>";
    }
};

HWND FindSuggestionWindow(HWND owner)
{
    HWND list = nullptr;
    while ((list = ::FindWindowExW(nullptr, list, L"LISTBOX", nullptr)) != nullptr)
        if (::GetWindow(list, GW_OWNER) == owner) return list;
    return nullptr;
}

COLORREF ThemeRgb(const wchar_t* name)
{
    const DWORD color = ui::GlobalManager::GetTextColor(name);
    return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
}

void CheckSuggestionPaint(HWND list)
{
    RECT bounds;
    Require(list && ::GetClientRect(list, &bounds), "locate visible candidate list");
    HDC screen = ::GetDC(nullptr), memory = ::CreateCompatibleDC(screen);
    HBITMAP bitmap = ::CreateCompatibleBitmap(screen, bounds.right, bounds.bottom);
    auto previous = ::SelectObject(memory, bitmap);
    ::SendMessage(list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(memory), PRF_CLIENT);
    const int row = int(::SendMessage(list, LB_GETITEMHEIGHT, 0, 0));
    auto normal = ::GetPixel(memory, bounds.right / 2, row / 2);
    auto selected = ::GetPixel(memory, bounds.right / 2, row + row / 2);
    const COLORREF ink = ThemeRgb(L"workspace_ink");
    bool inkPainted = false;
    for (int y = 0; y < row && !inkPainted; ++y) {
        for (int x = 10; x < (std::min<LONG>)(bounds.right, 100); ++x) {
            if (::GetPixel(memory, x, y) == ink) { inkPainted = true; break; }
        }
    }
    ::SelectObject(memory, previous);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
    ::ReleaseDC(nullptr, screen);
    Require(row >= 30 && inkPainted && normal == ThemeRgb(L"workspace_panel") && selected == ThemeRgb(L"workspace_tint"),
            "native candidate popup paints padded skin-colored rows and the active highlight");
}

void CheckSearch(FieldsWindow* window, ui::TabBox* tabs)
{
    auto field = dynamic_cast<ui::SearchComboBox*>(window->FindControl(L"search"));
    Require(field && field->GetCurSel() == 1 && field->GetEditor()->GetText() == L"Beta", "load XML selection");
    Require(field->FindMatches(L"LP") == std::vector<int>({0,2}), "case-insensitive substring filter");
    int commits = 0;
    field->AttachSelect([&commits](ui::EventArgs*) { ++commits; return true; });
    ui::GlobalManager::AddTextColor(L"workspace_panel", L"#ffdddcfb");
    ui::GlobalManager::AddTextColor(L"workspace_ink", L"#ff800040");
    ui::GlobalManager::AddTextColor(L"workspace_tint", L"#ffffff88");
    field->OpenDropDown();
    Require(field->IsDropDownOpen(), "open suggestion window");
    HWND popup = FindSuggestionWindow(window->GetHWND());
    CheckSuggestionPaint(popup);
    ::UpdateWindow(popup);
    ::ValidateRect(popup, nullptr);
    ui::GlobalManager::ReloadSkin(ui::GlobalManager::GetResourcePath());
    const auto newFont = ui::GlobalManager::GetFont(field->GetEditor()->GetFont());
    const auto listFont = reinterpret_cast<HFONT>(::SendMessage(popup, WM_GETFONT, 0, 0));
    LOGFONTW logFont = {};
    Require(listFont == newFont && ::GetObjectW(listFont, sizeof(logFont), &logFont) == sizeof(logFont),
            "native font queries resolve the new handle before notification dispatch");
    const UINT change = ui::GlobalManager::GetSkinChangedMessage();
    MSG message;
    Require(::PeekMessage(&message, window->GetHWND(), change, change, PM_REMOVE) != FALSE,
            "open popup owner receives a theme change without pointer input");
    ::DispatchMessage(&message);
    Require(popup == FindSuggestionWindow(window->GetHWND()) && ::GetUpdateRect(popup, nullptr, FALSE) &&
            reinterpret_cast<HFONT>(::SendMessage(popup, WM_GETFONT, 0, 0)) ==
                ui::GlobalManager::GetFont(field->GetEditor()->GetFont()),
            "same native list repaints and releases the old font");
    ::UpdateWindow(popup);
    CheckSuggestionPaint(popup);
    auto key = [window](WPARAM code) { window->SendMessage(WM_KEYDOWN, code); };
    window->SendMessage(WM_CHAR, L'A'); window->SendMessage(WM_CHAR, L'l');
    key(VK_DOWN); key(VK_RETURN);
    Require(field->GetCurSel() == 2 && commits == 1 && !field->IsDropDownOpen(), "commit filtered result by original index");
    field->OpenDropDown();
    window->SendMessage(WM_CHAR, L'x');
    HWND list = FindSuggestionWindow(window->GetHWND());
    wchar_t hint[32] = {};
    Require(list && ::SendMessage(list, LB_GETTEXTLEN, 0, 0) == 13, "open the empty-result row");
    ::SendMessageW(list, LB_GETTEXT, 0, reinterpret_cast<LPARAM>(hint));
    Require(std::wstring(hint) == L"No candidates" && !::IsWindowEnabled(list), "show disabled custom empty text");
    key(VK_DOWN); key(VK_RETURN);
    Require(field->IsDropDownOpen() && field->GetCurSel() == 2 && commits == 1 &&
        ::SendMessage(list, LB_GETCURSEL, 0, 0) == LB_ERR, "empty result cannot be selected or committed");
    key(VK_ESCAPE);
    Require(field->GetEditor()->GetText() == L"Alpine" && commits == 1, "cancel unmatched input");
    field->OpenDropDown();
    window->SendMessage(WM_IME_STARTCOMPOSITION);
    Require(!field->IsDropDownOpen(), "suspend candidate list during IME composition");
    window->SendMessage(WM_IME_ENDCOMPOSITION);
    field->OpenDropDown();
    tabs->SelectItem(1);
    Require(!field->IsDropDownOpen(), "close suggestions on tab switch");
    tabs->SelectItem(0);
    field->DetachEvent(ui::kEventSelect);
}

void CheckLayout(FieldsWindow* window)
{
    for (auto name : {L"search", L"date"}) {
        auto field = static_cast<ui::HBox*>(window->FindControl(name));
        auto edit = field->GetItemAt(0)->GetPos(), arrow = field->GetItemAt(1)->GetPos();
        Require(edit.GetWidth() > 150 && arrow.GetWidth() == 30 && edit.right == arrow.left &&
                arrow.right == field->GetPos().right - 3 && arrow.GetHeight() == edit.GetHeight() &&
                arrow.GetHeight() >= 26, "editor and arrow fill the field with a full-height click target");
    }
    auto calendar = static_cast<ui::Calendar*>(window->FindControl(L"month"));
    auto original = calendar->GetPos();
    for (int width : {260, 343}) {
        calendar->SetPos(ui::UiRect(0, 0, width, 228));
        auto header = static_cast<ui::HBox*>(calendar->GetItemAt(0));
        auto prev = header->GetItemAt(0)->GetPos(), next = header->GetItemAt(2)->GetPos();
        Require(prev.left == 10 && next.right == width - 10 && prev.GetWidth() >= 28 &&
                next.GetWidth() >= 28 && prev.GetHeight() >= 24 && next.GetHeight() >= 24,
                "month navigation occupies both ends of the heading");
        auto week = static_cast<ui::HBox*>(calendar->GetItemAt(1));
        for (int row = 1; row < 8; ++row) {
            auto line = static_cast<ui::HBox*>(calendar->GetItemAt(row));
            int edge = 10;
            for (int col = 0; col < 7; ++col) {
                auto cell = line->GetItemAt(col)->GetPos(), label = week->GetItemAt(col)->GetPos();
                Require(cell.left == edge && cell.left == label.left && cell.right == label.right &&
                        cell.GetWidth() >= (width - 20) / 7 && cell.GetWidth() <= (width - 20 + 6) / 7 &&
                        cell.GetHeight() >= 24, "all seven weekday and date columns align after resize");
                edge = cell.right;
            }
            Require(edge == width - 10, "weekday and date cells span the padded calendar width");
        }
    }
    calendar->SetPos(original);
}

ui::Button* CalendarHeading(ui::Calendar* calendar, int index)
{
    auto row = dynamic_cast<ui::Box*>(calendar->GetItemAt(0));
    auto button = row ? dynamic_cast<ui::Button*>(row->GetItemAt(index)) : nullptr;
    Require(button && button->IsVisible(), "visible calendar heading button");
    return button;
}

// Read the choices actually shown by the current view. Month labels are
// localized, so identify month cells by their position within the year.
std::vector<ui::Button*> CalendarChoices(ui::Calendar* calendar)
{
    std::vector<ui::Button*> choices;
    for (int i = 1; i < calendar->GetCount(); ++i) {
        auto row = dynamic_cast<ui::Box*>(calendar->GetItemAt(i));
        if (!row || !row->IsVisible()) continue;
        for (int j = 0; j < row->GetCount(); ++j) {
            auto button = dynamic_cast<ui::Button*>(row->GetItemAt(j));
            if (button && button->IsVisible() && !button->GetText().empty())
                choices.push_back(button);
        }
    }
    return choices;
}

ui::Button* Choice(ui::Calendar* calendar, const std::wstring& label)
{
    for (auto* button : CalendarChoices(calendar))
        if (button->GetText() == label) return button;
    Require(false, "expected choice is present in the visible calendar");
    return nullptr;
}

void Click(ui::Button* button)
{
    ui::Window* window = button->GetWindow();
    HWND hwnd = window->GetHWND();
    // Hidden regression windows do not get a normal paint/layout pass.
    RECT client;
    Require(::GetClientRect(hwnd, &client) != FALSE, "calendar host client rectangle");
    window->GetRoot()->SetPos(ui::UiRect(client));
    ui::UiRect rect = button->GetPosWithScrollOffset();
    POINT center = {rect.left + rect.GetWidth() / 2, rect.top + rect.GetHeight() / 2};
    Require(!rect.IsRectEmpty() && window->FindControl(center) == button, "calendar choice has a real mouse hit target");
    LPARAM at = MAKELPARAM(center.x, center.y);
    ::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
    ::SendMessage(hwnd, WM_LBUTTONUP, 0, at);
}

void DrainPopup(HWND popup)
{
    MSG message;
    while (::IsWindow(popup) && ::PeekMessage(&message, popup, 0, 0, PM_REMOVE))
        ::DispatchMessage(&message);
}

void CheckCalendarViews(ui::Calendar* calendar)
{
    typedef ui::Calendar::View View;
    Require(calendar->SetRange(L"", L"") && calendar->SetValue(L"2018-05-16", false), "seed three-view calendar");
    int changes = 0, selections = 0;
    calendar->AttachValueChange([&](ui::EventArgs*) { ++changes; return true; });
    calendar->AttachSelect([&](ui::EventArgs*) { ++selections; return true; });
    auto title = CalendarHeading(calendar, 1);
    auto prev = CalendarHeading(calendar, 0);
    auto next = CalendarHeading(calendar, 2);
    Click(title);
    Require(calendar->GetView() == View::Month && CalendarChoices(calendar).size() == 12, "day heading opens twelve months");
    Click(next);
    Require(title->GetText().find(L"2019") != std::wstring::npos, "month view next arrow spans one year");
    Click(prev);
    Require(title->GetText().find(L"2018") != std::wstring::npos, "month view previous arrow returns one year");
    Click(title);
    Require(calendar->GetView() == View::Year && CalendarChoices(calendar).size() == 10 &&
            Choice(calendar, L"2010") && Choice(calendar, L"2019"), "year heading opens containing decade");
    Click(next);
    Require(Choice(calendar, L"2020") && Choice(calendar, L"2029"), "year arrow advances one decade");
    Click(prev);
    Require(Choice(calendar, L"2018") != nullptr, "year arrow goes back one decade");
    SYSTEMTIME today;
    ::GetLocalTime(&today);
    wchar_t month[9] = {};
    swprintf_s(month, L"%04d-%02d", today.wYear, today.wMonth);
    Click(title);
    auto focused = dynamic_cast<ui::Button*>(calendar->GetWindow()->GetFocus());
    Require(calendar->GetView() == View::Day && calendar->GetDisplayedMonth() == month &&
            focused && focused->GetText() == std::to_wstring(today.wDay), "return to today's date when no year was picked");
    Require(calendar->GetValue() == L"2018-05-16" && !changes && !selections,
            "view changes and browsing leave selection and notifications untouched");

    calendar->SetRange(L"0001-02-16", L"0002-03-04");
    calendar->SetValue(L"0001-02-16", false);
    Click(title); Click(title); Click(title);
    focused = dynamic_cast<ui::Button*>(calendar->GetWindow()->GetFocus());
    Require(calendar->GetDisplayedMonth() == L"0002-03" && focused && focused->GetText() == L"4" &&
            calendar->GetValue() == L"0001-02-16" && !changes && !selections,
            "when today is outside the range return focus to the closest selectable day");

    Require(calendar->SetRange(L"2023-11-20", L"2031-02-06") && calendar->SetValue(L"2024-07-11", false),
            "seed range with partial boundary years and months");
    Click(title); Click(title);
    Require(!prev->IsEnabled() && !Choice(calendar, L"2022")->IsEnabled() &&
            Choice(calendar, L"2023")->IsEnabled(), "enable first partially selectable year");
    Click(Choice(calendar, L"2023"));
    auto months = CalendarChoices(calendar);
    Require(calendar->GetView() == View::Month && months.size() == 12 &&
            !months[9]->IsEnabled() && months[10]->IsEnabled() && months[11]->IsEnabled(),
            "November and December remain reachable in the first year");
    Click(months[10]);
    Require(calendar->GetDisplayedMonth() == L"2023-11" && !Choice(calendar, L"19")->IsEnabled() &&
            Choice(calendar, L"20")->IsEnabled(), "inclusive lower boundary inside a month");
    Click(title); Click(title); Click(next);
    Require(!next->IsEnabled() && Choice(calendar, L"2031")->IsEnabled() && !Choice(calendar, L"2032")->IsEnabled(),
            "last intersecting decade and partially selectable upper year");
    Click(Choice(calendar, L"2031"));
    months = CalendarChoices(calendar);
    Require(months.size() == 12 && months[0]->IsEnabled() && months[1]->IsEnabled() && !months[2]->IsEnabled(),
            "only January and February are reachable in the last year");
    Click(months[1]);
    Require(calendar->GetDisplayedMonth() == L"2031-02" && !Choice(calendar, L"7")->IsEnabled(),
            "inclusive upper boundary inside a month");
    Click(title); Click(title); Click(prev); Click(title);
    Require(calendar->GetView() == View::Day && calendar->GetDisplayedMonth().substr(0, 4) == L"2031" &&
            calendar->GetValue() == L"2024-07-11" && !changes && !selections,
            "return to the last explicitly chosen year after browsing another decade");
    Click(title);
    Click(CalendarChoices(calendar).at(1));
    Click(Choice(calendar, L"6"));
    Require(calendar->GetValue() == L"2031-02-06" && changes == 1 && selections == 1,
            "clicking a valid boundary day commits exactly once");
    calendar->SetRange(L"", L"");
    for (bool echoValue : {false, true}) {
        if (echoValue)
            Require(calendar->SetValue(calendar->GetValue(), false), "accept the workbench echo of its selected date");
        Click(title); Click(title); Click(prev); Click(title);
        focused = dynamic_cast<ui::Button*>(calendar->GetWindow()->GetFocus());
        Require(calendar->GetView() == View::Day && calendar->GetDisplayedMonth() == L"2031-02" &&
                focused && focused->GetText() == L"6" && changes == 1 && selections == 1,
                "day commit and same-value synchronization preserve the explicitly chosen year and recent date");
    }
    calendar->DetachEvent(ui::kEventValueChange);
    calendar->DetachEvent(ui::kEventSelect);
}

void CheckPopupViews(ui::DatePicker* date, HWND owner, int& commits)
{
    const std::wstring original = date->GetValue();
    const int before = commits;
    Require(date->SetRange(L"2024-02-12", L"2031-02-06"), "allow the popup to span decades");
    date->OpenDropDown();
    HWND popup = ::GetWindow(owner, GW_ENABLEDPOPUP);
    Require(popup && popup != owner && ::IsWindowVisible(popup), "show calendar for mouse navigation");
    auto window = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup, GWLP_USERDATA));
    auto box = window ? dynamic_cast<ui::Box*>(window->GetRoot()) : nullptr;
    auto calendar = box ? dynamic_cast<ui::Calendar*>(box->GetItemAt(0)) : nullptr;
    Require(calendar != nullptr, "locate popup calendar");
    Require(window->GetWindowResourcePath() == date->GetWindow()->GetWindowResourcePath(),
            "relative calendar skin images use the host resource folder");
    auto browse = [&](ui::Button* button) {
        Click(button);
        DrainPopup(popup);
        Require(::IsWindow(popup) && date->IsDropDownOpen() && date->GetValue() == original && commits == before,
                "intermediate popup input neither commits nor queues a close");
    };
    browse(CalendarHeading(calendar, 1));
    browse(CalendarHeading(calendar, 1));
    browse(CalendarHeading(calendar, 2));
    browse(Choice(calendar, L"2031"));
    auto months = CalendarChoices(calendar);
    Require(months.size() == 12 && !months[2]->IsEnabled(), "disabled popup month");
    browse(months[2]);
    browse(months[1]);
    auto unavailable = Choice(calendar, L"7");
    Require(!unavailable->IsEnabled(), "disabled popup day");
    browse(unavailable);
    Click(Choice(calendar, L"6"));
    DrainPopup(popup);
    Require(!::IsWindow(popup) && !date->IsDropDownOpen() && commits == before + 1 &&
            date->GetValue() == L"2031-02-06 22:31:47", "final mouse selection closes popup once and preserves time");
}

void CheckDates(FieldsWindow* window, ui::TabBox* tabs)
{
    auto date = dynamic_cast<ui::DatePicker*>(window->FindControl(L"date"));
    auto calendar = dynamic_cast<ui::Calendar*>(window->FindControl(L"month"));
    Require(date && calendar && date->GetValue() == L"2024-02-29 08:45:12", "parse XML date and time");
    Require(!date->SetValue(L"2024-02-30 12:00:00") && !date->SetValue(L"2024-03-01 24:00:00") &&
        !date->SetValue(L"2024-04-01"), "reject invalid days, hours and out-of-range dates");
    Require(calendar->SetValue(L"2000-02-29", false) && !calendar->SetValue(L"1900-02-29"), "Gregorian leap centuries");
    Require(calendar->SetRange(L"2024-02-01", L"2024-03-31") && calendar->MoveMonth(1) &&
        !calendar->MoveMonth(1) && calendar->GetDisplayedMonth() == L"2024-03", "bounded month navigation");
    int commits = 0;
    date->AttachValueChange([&commits](ui::EventArgs*) { ++commits; return true; });
    date->GetEditor()->SetFocus();
    date->GetEditor()->SetText(L"2024-03-03 22:31:47");
    window->SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(date->GetValue() == L"2024-03-03 22:31:47" && commits == 1, "commit typed timestamp");
    date->GetEditor()->SetText(L"bad date");
    Require(!date->CommitEdit() && date->GetEditor()->GetText() == date->GetValue(), "restore invalid input");
    window->SendMessage(WM_KEYDOWN, VK_F4);
    HWND popup = ::GetWindow(window->GetHWND(), GW_ENABLEDPOPUP);
    Require(popup && popup != window->GetHWND() && ::IsWindowVisible(popup), "open calendar using F4");
    ::SendMessage(popup, WM_KEYDOWN, VK_RIGHT, 0);
    ::SendMessage(popup, WM_KEYDOWN, VK_RETURN, 0);
    DrainPopup(popup);
    Require(!::IsWindow(popup) && date->GetValue() == L"2024-03-04 22:31:47" && commits == 2,
        "select adjacent day in popup and preserve time");
    CheckCalendarViews(calendar);
    CheckPopupViews(date, window->GetHWND(), commits);
    date->OpenDropDown();
    popup = ::GetWindow(window->GetHWND(), GW_ENABLEDPOPUP);
    tabs->SelectItem(1);
    Require(!::IsWindow(popup), "close calendar on tab switch");
    date->SetValue(L"");
    Require(date->GetValue().empty() && commits == 4, "clear date");
    date->DetachEvent(ui::kEventValueChange);
}

} // namespace

void RunAdvancedInputTests()
{
    auto window = new FieldsWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create XML fields");
    auto tabs = dynamic_cast<ui::TabBox*>(window->FindControl(L"tabs"));
    Require(tabs != nullptr, "create pages");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 340, 340));
    CheckLayout(window);
    CheckSearch(window, tabs);
    window->SetWindowResourcePath(L"controls");
    CheckDates(window, tabs);
    ::DestroyWindow(hwnd);
    std::puts("PASS: search suggestions and IME, day/month/year navigation, bounded selection and popup timestamp commits");
}
