#include "ui_components/date_time_picker/date_time_picker.h"
#include "ui_components/date_picker/date_picker.h"
#include "ui_components/spin_box/spin_box.h"
#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool ok, const char* what)
{
	if (!ok) {
		std::fprintf(stderr, "DateTimePicker: %s\n", what);
		std::exit(1);
	}
}

class DateTimeWindow : public ui::WindowImplBase
{
	std::wstring GetWindowClassName() const override { return L"NimDateTimePickerTest"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override
	{
		return LR"(<Window size="320,100" shadowattached="false"><VBox>
			<DateTimePicker name="timestamp" mindatetime="2028-02-28 23:15:10"
				maxdatetime="2028-03-01 01:20" value="2028-02-29 12:30"/>
		</VBox></Window>)";
	}
};

void Click(ui::Control* control)
{
	Check(control != nullptr, "missing popup action");
	ui::Window* window = control->GetWindow();
	RECT client;
	::GetClientRect(window->GetHWND(), &client);
	window->GetRoot()->SetPos(ui::UiRect(client));
	const auto rect = control->GetPosWithScrollOffset();
	POINT pt = {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
	auto* hit = window->FindControl(pt);
	if (hit != control) {
		std::fprintf(stderr, "DateTimePicker hit mismatch at (%ld,%ld), intended %ls, actual %ls, rect %ld,%ld,%ld,%ld\n",
			pt.x, pt.y, control->GetName().c_str(), hit ? hit->GetName().c_str() : L"null",
			rect.left, rect.top, rect.right, rect.bottom);
	}
	Check(hit == control, "popup hit target");
	const LPARAM point = MAKELPARAM(pt.x, pt.y);
	window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
	window->SendMessage(WM_LBUTTONUP, 0, point);
}
}

void RunDateTimePickerTests()
{
	auto* window = new DateTimeWindow;
	HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	Check(hwnd != nullptr, "window creation");
	window->GetRoot()->SetPos(ui::UiRect(0, 0, 320, 100));
	auto* picker = dynamic_cast<ui::DateTimePicker*>(window->FindControl(L"timestamp"));
	Check(picker && picker->GetValue() == L"2028-02-29 12:30:00", "XML and minute normalization");
	int commits = 0;
	picker->AttachValueChange([&](ui::EventArgs*) { ++commits; return true; });
	Check(picker->SetValue(L"2028-02-28 23:15:10") && picker->SetValue(L"2028-03-01 01:20"),
		"both inclusive timestamp limits");
	for (const auto* bad : {L"2028-02-28 23:15:09", L"2028-03-01 01:20:01",
		L"2028-02-30 12:30", L"2028-02-29 24:00", L"2028-02-29 12:00:60"}) {
		picker->GetEditor()->SetText(bad);
		Check(!picker->CommitEdit() && picker->GetEditor()->GetText() == picker->GetValue() &&
			picker->GetValue() == L"2028-03-01 01:20:00" && commits == 2, "invalid edit rollback");
	}
	Check(!picker->SetRange(L"2028-03-01 01:21", L"2028-03-01 01:20"), "reversed time range");
	picker->GetEditor()->SetFocus();
	window->SendMessage(WM_KEYDOWN, VK_F4);
	HWND popupHwnd = picker->GetPopupHWND();
	Check(popupHwnd != nullptr, "F4 opens calendar and time");
	auto* popup = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popupHwnd, GWLP_USERDATA));
	auto* cal = dynamic_cast<ui::Calendar*>(popup->FindControl(L"datetime_calendar"));
	auto* hour = dynamic_cast<ui::SpinBox*>(popup->FindControl(L"datetime_hour"));
	Check(cal && hour, "popup controls");
	popup->SendMessage(WM_KEYDOWN, VK_LEFT);
	Check(cal->GetDisplayedMonth() == L"2028-02", "cross-month keyboard navigation");
	popup->SendMessage(WM_KEYDOWN, VK_RETURN);
	Check(cal->GetValue() == L"2028-02-29", "leap day draft");
	hour->StepUp();
	popup->SendMessage(WM_KEYDOWN, VK_ESCAPE);
	Check(!picker->IsDropDownOpen() && commits == 2 && picker->GetValue() == L"2028-03-01 01:20:00",
		"Escape discards calendar and clock");
	Click(picker->GetItemAt(1));
	Check(cal->GetValue() == L"2028-03-01" && hour->GetIntValue() == 1, "reopen restores both fields");
	hour->StepUp();
	Click(popup->FindControl(L"datetime_apply"));
	Check(commits == 2 && picker->IsDropDownOpen(), "reject time past same-date maximum");
	cal->SetValue(L"2028-02-29");
	Click(popup->FindControl(L"datetime_apply"));
	Check(commits == 3 && !picker->IsDropDownOpen() && picker->GetValue() == L"2028-02-29 02:20:00",
		"single commit for combined draft");
	picker->OpenDropDown();
	Click(popup->FindControl(L"datetime_clear"));
	Check(commits == 3, "clear is provisional");
	Click(popup->FindControl(L"datetime_apply"));
	Check(commits == 4 && picker->GetValue().empty(), "confirmed clear");
	picker->OpenDropDown();
	::DestroyWindow(hwnd);
	Check(!::IsWindow(popupHwnd), "destroy owner with open popup");
	std::puts("PASS: DateTimePicker timestamp bounds, leap-day navigation and atomic apply/cancel");
}
