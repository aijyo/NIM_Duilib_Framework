#include "duilib/UIlib.h"
#include "ui_components/range_slider/range_slider.h"
#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool passed, const char* message)
{
	if (!passed) {
		std::fprintf(stderr, "RangeSlider: %s\n", message);
		std::exit(1);
	}
}

class SliderWindow : public ui::WindowImplBase
{
	std::wstring GetWindowClassName() const override { return L"NimRangeSliderRegression"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override {
		return LR"(<Window size="300,80" shadowattached="false"><VBox>
			<RangeSlider name="price" lower="125" upper="175" max="200" min="100" step="5" thumbsize="16"/>
		</VBox></Window>)";
	}
};
}

void RunRangeSliderTests()
{
	auto window = new SliderWindow;
	const HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	Check(hwnd != nullptr, "create window");
	window->GetRoot()->SetPos(ui::UiRect(0, 0, 300, 80));
	auto slider = dynamic_cast<ui::RangeSlider*>(window->FindControl(L"price"));
	Check(slider && slider->GetLowerValue() == 125 && slider->GetUpperValue() == 175,
		"factory and attribute ordering");

	int previews = 0, commits = 0;
	slider->AttachRangeChanging([&](ui::EventArgs*) { ++previews; return true; });
	slider->AttachValueChange([&](ui::EventArgs*) { ++commits; return true; });
	const ui::UiRect rc = slider->GetPosWithScrollOffset();
	int thumb = 16;
	ui::DpiManager::GetInstance()->ScaleInt(thumb);
	const int start = rc.left + thumb / 2, travel = rc.GetWidth() - thumb;
	auto at = [&](int percent) { return MAKELPARAM(start + (travel * percent + 50) / 100, rc.top + rc.GetHeight() / 2); };
	::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at(25));
	::SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, at(50));
	Check(slider->GetLowerValue() == 150 && previews == 1 && !commits, "drag preview");
	::SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, at(85));
	::SendMessage(hwnd, WM_LBUTTONUP, 0, at(85));
	Check(slider->GetLowerValue() == 175 && slider->GetUpperValue() == 175 && commits == 1,
		"thumb cannot cross, one commit on release");
	::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at(75));
	::SendMessage(hwnd, WM_LBUTTONUP, 0, at(100));
	Check(slider->GetLowerValue() == 175 && slider->GetUpperValue() == 200 && commits == 2,
		"drag overlapping upper thumb");
	::SendMessage(hwnd, WM_KEYDOWN, VK_SPACE, 0);
	::SendMessage(hwnd, WM_KEYDOWN, VK_LEFT, 0);
	Check(slider->GetLowerValue() == 170 && slider->GetUpperValue() == 200 && commits == 3,
		"switch active thumb and keyboard commit");
	slider->SetRange(INT_MIN, INT_MAX);
	slider->SetValues(INT_MIN, INT_MAX);
	::SendMessage(hwnd, WM_KEYDOWN, VK_LEFT, 0);
	Check(slider->GetLowerValue() == INT_MIN && commits == 3, "minimum does not underflow");
	::SendMessage(hwnd, WM_KEYDOWN, VK_SPACE, 0);
	::SendMessage(hwnd, WM_KEYDOWN, VK_RIGHT, 0);
	Check(slider->GetUpperValue() == INT_MAX && commits == 3, "maximum does not overflow");
	slider->SetRange(4, 4);
	Check(slider->GetLowerValue() == 4 && slider->GetUpperValue() == 4, "degenerate range");
	::DestroyWindow(hwnd);
	std::puts("PASS: XML RangeSlider, pointer drag and keyboard commits");
}
