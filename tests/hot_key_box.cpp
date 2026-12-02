#include "ui_components/hot_key_box/hot_key_box.h"
#include <cstdio>
#include <cstdlib>

namespace
{
void Require(bool ok, const char* what)
{
	if (!ok) {
		std::fprintf(stderr, "HotKeyBox: %s\n", what);
		std::exit(1);
	}
}

class HotKeyWindow : public ui::WindowImplBase
{
public:
	std::wstring GetWindowClassName() const override { return L"NimHotKeyBoxRegression"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override
	{
		return LR"(<Window size="320,100" shadowattached="false"><VBox>
			<HotKeyBox name="shortcut" prompttext="Type a chord" value="shift + ctrl + k"/>
			<Button name="next" text="Next"/>
		</VBox></Window>)";
	}
};
}

void RunHotKeyBoxTests()
{
	BYTE saved[256], state[256] = {};
	Require(::GetKeyboardState(saved) && ::SetKeyboardState(state), "start with released modifiers");
	auto* window = new HotKeyWindow;
	HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	Require(hwnd != nullptr, "create XML window");
	window->ShowWindow(true, false);
	::UpdateWindow(hwnd);
	auto* box = dynamic_cast<ui::HotKeyBox*>(window->FindControl(L"shortcut"));
	Require(box && box->GetValue() == L"Ctrl+Shift+K", "normalize XML value");
	for (const auto* invalid : {L"Ctrl+", L"X+Ctrl", L"Ctrl+ctrl+C", L"F25", L"Alt+Tab"})
		Require(!box->SetValue(invalid) && box->GetValue() == L"Ctrl+Shift+K", "reject malformed chord");

	int changes = 0;
	box->AttachValueChange([&](ui::EventArgs*) { ++changes; return true; });
	box->SetFocus();
	auto key = [hwnd](UINT msg, UINT vk, LPARAM flags = 0) { ::SendMessage(hwnd, msg, vk, flags); };
	key(WM_KEYDOWN, VK_CONTROL);
	Require(box->GetText() == L"Ctrl+" && changes == 0, "modifier preview");
	key(WM_KEYDOWN, VK_ESCAPE);
	Require(box->GetText() == L"Ctrl+Shift+K", "Escape restores prior value");
	key(WM_KEYUP, VK_CONTROL);
	key(WM_SYSKEYDOWN, VK_MENU);
	key(WM_SYSKEYDOWN, VK_F8);
	key(WM_SYSKEYDOWN, VK_F8, 1L << 30);
	key(WM_SYSKEYUP, VK_F8);
	key(WM_SYSKEYUP, VK_MENU);
	Require(changes == 1 && box->GetValue() == L"Alt+F8" && box->GetModifiers() == MOD_ALT &&
		box->GetVirtualKey() == VK_F8, "system keys commit once");

	key(WM_KEYDOWN, VK_LCONTROL);
	key(WM_KEYDOWN, VK_RCONTROL);
	key(WM_KEYUP, VK_LCONTROL);
	key(WM_KEYDOWN, VK_DELETE);
	key(WM_KEYUP, VK_DELETE);
	key(WM_KEYUP, VK_RCONTROL);
	Require(box->GetValue() == L"Ctrl+Delete" && changes == 2, "independent left and right modifiers");
	key(WM_KEYDOWN, VK_BACK);
	key(WM_KEYUP, VK_BACK);
	Require(changes == 3 && box->GetValue().empty() && box->GetText() == L"Type a chord", "clear binding");
	key(WM_KEYDOWN, VK_TAB);
	::UpdateWindow(hwnd);
	Require(window->GetFocus() == window->FindControl(L"next"), "Tab advances");
	key(WM_KEYDOWN, 'Q');
	Require(changes == 3 && box->GetValue().empty(), "focus confines recording");

	box->SetFocus();
	key(WM_KEYDOWN, VK_SHIFT);
	key(WM_KILLFOCUS, 0);
	key(WM_SETFOCUS, 0);
	key(WM_KEYDOWN, 'B');
	Require(box->GetValue() == L"B" && box->MatchesKey('B'), "activation clears stale modifiers");
	key(WM_KEYDOWN, VK_CONTROL);
	box->SetEnabled(false);
	key(WM_KEYUP, VK_CONTROL);
	key(WM_KEYDOWN, 'C');
	Require(box->GetValue() == L"B" && box->GetText() == L"B" && changes == 4,
		"disabled recorder cancels preview and ignores input");
	box->SetEnabled(true);
	key(WM_KEYDOWN, 'C');
	Require(box->GetValue() == L"C" && changes == 5, "resume focused recording without stale keys");

	state[VK_SHIFT] = state[VK_RSHIFT] = state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
	Require(::SetKeyboardState(state) && box->SetValue(L"Ctrl+Shift+K") &&
		box->MatchesKey('K') && !box->MatchesKey('J'), "match exact shortcut and key");
	state[VK_MENU] = state[VK_LMENU] = 0x80;
	Require(::SetKeyboardState(state) && !box->MatchesKey('K'), "reject extra modifiers");
	Require(::SetKeyboardState(saved) != FALSE, "restore keyboard state");
	::DestroyWindow(hwnd);
	std::puts("PASS: HotKeyBox XML, modifier preview, system keys, cancel, clear, repeats and focus");
}
