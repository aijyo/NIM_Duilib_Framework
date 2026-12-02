#include "ui_components/password_box/password_box.h"
#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool ok, const char* reason)
{
	if (!ok) {
		std::fprintf(stderr, "PasswordBox: %s\n", reason);
		std::exit(1);
	}
}

class PasswordWindow : public ui::WindowImplBase
{
	std::wstring GetWindowClassName() const override { return L"NimPasswordBoxTest"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override
	{
		return LR"(<Window size="310,90" shadowattached="false"><VBox>
			<PasswordBox name="field" value="abc" maxlength="6" buttonwidth="52" prompttext="Enter"/>
			<Button name="next" height="26"/>
		</VBox></Window>)";
	}
};

void Click(ui::Control* control)
{
	auto* window = control->GetWindow();
	const auto rect = control->GetPosWithScrollOffset();
	ui::CPoint center((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
	Check(window->FindControl(center) == control, "reveal button hit target");
	const LPARAM point = MAKELPARAM(center.x, center.y);
	window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
	window->SendMessage(WM_LBUTTONUP, 0, point);
}
}

void RunPasswordBoxTests()
{
	auto* window = new PasswordWindow;
	HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	Check(hwnd != nullptr, "window creation");
	window->GetRoot()->SetPos(ui::UiRect(0, 0, 310, 90));
	auto* field = dynamic_cast<ui::PasswordBox*>(window->FindControl(L"field"));
	Check(field && field->GetText() == L"abc" && !field->IsRevealed(), "initial XML value and mask");
	auto* edit = field->GetEditor();
	Check(edit->GetLimitText() == 6 && !(field->GetRevealButton()->GetControlFlags() & UIFLAG_TABSTOP),
		"XML length limit and single tab stop");
	int changes = 0;
	field->AttachTextChange([&](ui::EventArgs* event) {
		Check(event->pSender == field, "composite text-change sender");
		++changes;
		return true;
	});
	field->SetFocus();
	edit->SetSel(1, 2);
	Click(field->GetRevealButton());
	long start, end;
	edit->GetSel(start, end);
	Check(field->IsRevealed() && window->GetFocus() == edit && start == 1 && end == 2 && !changes,
		"click preserves selection, focus and contents");
	window->SendMessage(WM_CHAR, L'v', 1);
	Check(field->GetText() == L"avc" && changes == 1, "type over selection while revealed");
	const LPARAM alt = (1L << 29) | 1;
	window->SendMessage(WM_SYSKEYDOWN, VK_F8, alt);
	window->SendMessage(WM_SYSKEYDOWN, VK_F8, alt | (1L << 30));
	window->SendMessage(WM_SYSKEYUP, VK_F8, alt);
	Check(!field->IsRevealed() && changes == 1, "Alt+F8 and autorepeat");
	edit->SetSel(0, -1);
	for (wchar_t ch : std::wstring(L"1234567")) window->SendMessage(WM_CHAR, ch, 1);
	Check(field->GetText() == L"123456", "masked typing respects length limit");
	field->SetRevealed(true);
	window->FindControl(L"next")->SetFocus();
	Check(!field->IsRevealed(), "mask on focus loss");
	field->SetRevealed(true);
	window->SendMessage(WM_ACTIVATE, WA_INACTIVE, 0);
	Check(!field->IsRevealed(), "mask on window deactivation");
	field->SetRevealed(true);
	field->SetEnabled(false);
	Check(!field->IsRevealed(), "mask on disable");
	field->SetEnabled(true);
	field->SetRevealed(true);
	field->GetParent()->SetVisible(false);
	Check(!field->IsRevealed(), "mask when ancestor is hidden");
	field->GetParent()->SetVisible(true);
	field->SetText(L"");
	Check(!edit->Undo() && field->GetText().empty(), "clearing drops edit history");
	::DestroyWindow(hwnd);
	std::puts("PASS: PasswordBox XML, masked typing, selection, reveal, focus and clear");
}
