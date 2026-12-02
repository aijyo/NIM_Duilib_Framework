#include "ui_components/color_picker/color_picker.h"
#include "ui_components/property_grid/property_grid.h"
#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool ok, const char* message)
{
	if (!ok) {
		std::fprintf(stderr, "ColorPicker: %s\\n", message);
		std::exit(1);
	}
}

class ColorWindow : public ui::WindowImplBase
{
public:
	std::wstring GetWindowClassName() const override { return L"NimColorRegression"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override
	{
		return LR"(<Window size="330,140" shadowattached="false"><VBox>
			<ColorPicker name="single" value="#010203" palette="#00000000|#88FF00FF"/>
			<PropertyGrid name="properties"><PropertyItem type="color" key="tint"
				value="#112233" defaultvalue="#00000000"/></PropertyGrid>
		</VBox></Window>)";
	}
};
}

void RunColorPickerTests()
{
	auto window = new ColorWindow;
	HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	Check(hwnd != nullptr, "fixture");
	const auto version = ui::GlobalManager::GetSkinVersion();
	const auto colorName = static_cast<ui::ColorPicker*>(window->FindControl(L"single"))->GetStateTextColor(ui::kControlStateNormal);
	const DWORD color = ui::GlobalManager::GetTextColor(colorName);
	ui::GlobalManager::ReloadSkin(ui::GlobalManager::GetResourcePath());
	Check(ui::GlobalManager::GetSkinVersion() > version && color == ui::GlobalManager::GetTextColor(L"workspace_ink") &&
		ui::GlobalManager::GetTextColor(colorName) == color &&
		ui::GlobalManager::GetTextColor(L"#00000000") == 0, "literal colors survive theme reload");
	window->GetRoot()->SetPos(ui::UiRect(0, 0, 330, 140));
	auto picker = dynamic_cast<ui::ColorPicker*>(window->FindControl(L"single"));
	auto grid = dynamic_cast<ui::PropertyGrid*>(window->FindControl(L"properties"));
	Check(picker && picker->GetColor() == 0xff010203 && grid, "XML factory and RGB");
	auto item = grid->FindProperty(L"tint");
	auto editor = item ? dynamic_cast<ui::ColorPicker*>(item->GetEditor()) : nullptr;
	Check(editor && !editor->GetPopupHWND() && item->GetValue() == L"#FF112233", "lazy property editor");
	int changes = 0;
	grid->AttachChange([&changes](const std::wstring&, const std::wstring&) { ++changes; });
	Check(!grid->SetValue(L"tint", L"#12ZZ55") && !changes && editor->GetColor() == 0xff112233, "invalid value rejected");
	Check(grid->ResetValue(L"tint") && changes == 1 && editor->GetColor() == 0, "transparent reset");
	const DWORD originalInk = ui::GlobalManager::GetTextColor(L"workspace_ink");
	ui::GlobalManager::AddTextColor(L"workspace_ink", L"#ffdd2277");
	Check(editor->Open(), "open");
	HWND popup = editor->GetPopupHWND();
	auto host = reinterpret_cast<ui::Window*>(GetWindowLongPtr(popup, GWLP_USERDATA));
	auto hex = dynamic_cast<ui::RichEdit*>(host->FindControl(L"color_hex"));
	auto apply = dynamic_cast<ui::Button*>(host->FindControl(L"color_apply"));
	Check(hex && apply, "popup parts");
	CHARFORMAT2 format = {};
	hex->GetDefaultCharFormat(format);
	Check(format.crTextColor == RGB(0xdd, 0x22, 0x77), "popup editor uses the active palette");
	ui::GlobalManager::ReloadSkin(ui::GlobalManager::GetResourcePath());
	::RedrawWindow(popup, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
	hex->GetDefaultCharFormat(format);
	Check(editor->GetPopupHWND() == popup && format.crTextColor ==
		RGB((originalInk >> 16) & 255, (originalInk >> 8) & 255, originalInk & 255),
		"open popup keeps its HWND and refreshes native edit formatting");
	Check(apply->GetStateColor(ui::kControlStateNormal) == L"workspace_tint",
		"popup action uses the theme's named state color");
	hex->SetText(L"#invalid");
	Check(!apply->IsEnabled(), "invalid draft");
	hex->SetText(L"#88112233");
	SendMessage(popup, WM_KEYDOWN, VK_ESCAPE, 0);
	Check(!editor->GetPopupHWND() && editor->GetColor() == 0 && changes == 1, "cancel");
	Check(editor->Open() && editor->GetPopupHWND() == popup && hex->GetText() == L"#00000000", "reuse and restore");
	hex->SetText(L"#aabbcc");
	apply->Activate();
	Check(item->GetValue() == L"#FFAABBCC" && changes == 2 && !editor->GetPopupHWND(), "single commit");
	grid->SetValidator([](const std::wstring&, const std::wstring&) { return L"Rejected"; });
	editor->Open();
	hex->SetText(L"#ccddff");
	apply->Activate();
	Check(editor->GetColor() == 0xffaabbcc && changes == 2 && !item->GetError().empty(), "validator restores prior color");
	editor->Open();
	DestroyWindow(hwnd);
	Check(!IsWindow(popup), "popup released with owner");
	std::puts("PASS: ColorPicker XML, ARGB normalization, property validation, cancel, commit, reuse and teardown");
}
