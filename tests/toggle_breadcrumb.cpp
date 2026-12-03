#include "duilib/UIlib.h"
#include "ui_components/toggle_switch/toggle_switch.h"
#include "ui_components/breadcrumb_bar/breadcrumb_bar.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool passed, const char* message)
{
    if (!passed) { std::fprintf(stderr, "ToggleSwitch/BreadcrumbBar: %s\n", message); std::exit(1); }
}

class PathFixture : public ui::WindowImplBase {
    std::wstring GetWindowClassName() const override { return L"NimToggleBreadcrumbRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="540,130" shadowattached="false">
            <Class name="path_link" width="90" normaltextcolor="darkcolor"/>
            <VBox>
                <ToggleSwitch name="audio" text="Audio" selected="true" duration="0"
                    trackwidth="54" oncolor="#236958" offcolor="#8a948e"/>
                <BreadcrumbBar name="path" itemclass="path_link"
                    items="home=Home|library=Library|course=Course|lesson=Lesson|page=Quiz"/>
            </VBox>
        </Window>)";
    }
};

ui::Button* FindButton(ui::Box* parent, const std::wstring& text)
{
    for (int i = 0; i < parent->GetCount(); ++i) {
        auto row = dynamic_cast<ui::Button*>(parent->GetItemAt(i));
        if (row && row->GetText() == text) return row;
    }
    return nullptr;
}

void Click(ui::Window* window, ui::Control* part)
{
    const auto rc = part->GetPosWithScrollOffset();
    POINT hit = {rc.left + rc.GetWidth() / 2, rc.top + rc.GetHeight() / 2};
    Check(window->FindControl(hit) == part, "mouse hit test");
    const auto pos = MAKELPARAM(hit.x, hit.y);
    ::SendMessage(window->GetHWND(), WM_LBUTTONDOWN, MK_LBUTTON, pos);
    ::SendMessage(window->GetHWND(), WM_LBUTTONUP, 0, pos);
}

} // namespace

void RunToggleBreadcrumbTests()
{
    auto window = new PathFixture;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create test window");
    int width = 540, height = 130, narrow = 130;
    auto dpi = ui::DpiManager::GetInstance();
    dpi->ScaleInt(width);
    dpi->ScaleInt(height);
    dpi->ScaleInt(narrow);
    window->GetRoot()->SetPos(ui::UiRect(0, 0, width, height));
    auto toggle = dynamic_cast<ui::ToggleSwitch*>(window->FindControl(L"audio"));
    auto path = dynamic_cast<ui::BreadcrumbBar*>(window->FindControl(L"path"));
    Check(toggle && path && toggle->IsSelected() && path->GetItems().size() == 5, "public XML factory");
    int turned_on = 0, turned_off = 0;
    toggle->AttachSelect([&](ui::EventArgs*) { ++turned_on; return true; });
    toggle->AttachUnSelect([&](ui::EventArgs*) { ++turned_off; return true; });
    Click(window, toggle);
    Check(!toggle->IsSelected() && turned_off == 1, "turn off by mouse");
    toggle->SetFocus();
    ::SendMessage(hwnd, WM_KEYDOWN, VK_SPACE, 0);
    Check(toggle->IsSelected() && turned_on == 1, "turn on by space");
    {
        const auto bounds = toggle->GetPos();
        auto render = ui::GlobalManager::CreateRenderContext();
        render->Resize(bounds.right + 4, bounds.bottom + 4);
        render->DrawColor(ui::UiRect(0, 0, bounds.right + 4, bounds.bottom + 4), 0xffffffff);
        toggle->AlphaPaint(render.get(), bounds);
        int inset = 3, trackW = 54, trackH = 22, pad = 2;
        dpi->ScaleInt(inset);
        dpi->ScaleInt(trackW);
        dpi->ScaleInt(trackH);
        dpi->ScaleInt(pad);
        const int w = (std::min)(trackW, bounds.GetWidth() - 2 * inset);
        const int h = (std::min)(w, (std::min)(trackH, bounds.GetHeight() - 2 * inset));
        const int x = bounds.left + inset;
        const int y = bounds.top + (bounds.GetHeight() - h) / 2;
        ui::UiRect focus(x - pad, y - pad, x + w + pad, y + h + pad);
        const COLORREF white = RGB(255, 255, 255);
        Check(::GetPixel(render->GetDC(), focus.left, focus.top) == white
              && ::GetPixel(render->GetDC(), focus.left, focus.bottom) == white
              && ::GetPixel(render->GetDC(), focus.right, focus.top) == white
              && ::GetPixel(render->GetDC(), focus.right, focus.bottom) == white,
              "focused toggle ring has no stray vertical corner borders");
        Check(::GetPixel(render->GetDC(), (focus.left + focus.right) / 2, focus.top) != white
              && ::GetPixel(render->GetDC(), focus.left, (focus.top + focus.bottom) / 2) != white
              && ::GetPixel(render->GetDC(), focus.right, (focus.top + focus.bottom) / 2) != white,
              "focused toggle ring paints pill outline");
    }
    toggle->Selected(false);
    toggle->SetEnabled(false);
    toggle->Activate();
    Check(!toggle->IsSelected() && turned_off == 1, "silent assignment and disabled switch");

    std::wstring key;
    path->SetNavigateCallback([&](const std::wstring& target) { key = target; });
    auto library = FindButton(path, L"Library");
    Check(library && library->IsVisible() && library->GetStateTextColor(ui::kControlStateNormal) == L"darkcolor",
          "wide path uses local XML style");
    Click(window, library);
    Check(key == L"library" && path->GetItems().back().key == L"page", "ancestor delivers stable key");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, narrow, height));
    auto ellipsis = FindButton(path, L"\u2026");
    Check(ellipsis && ellipsis->IsVisible() && !library->IsVisible(), "collapse into visible overflow");
    ellipsis->SetFocus();
    ::SendMessage(hwnd, WM_KEYDOWN, VK_RETURN, 0);
    auto popup = path->GetPopupHWND();
    Check(popup != nullptr, "open overflow from keyboard");
    ::SendMessage(popup, WM_KEYDOWN, VK_END, 0);
    ::SendMessage(popup, WM_KEYDOWN, VK_RETURN, 0);
    Check(key == L"lesson" && !path->GetPopupHWND(), "navigate to hidden ancestor by keyboard");
    Check(path->OpenOverflow(), "open overflow again");
    window->GetRoot()->SetPos(ui::UiRect(0, 0, width, height));
    Check(!path->GetPopupHWND() && !ellipsis->IsVisible() && library->IsVisible(), "widening restores path and closes menu");
    Check(!path->SetItems({{L"same", L"A"}, {L"same", L"B"}}) && path->GetItems().size() == 5,
          "invalid path leaves existing items intact");
    path->SetNavigateCallback([path](const std::wstring&) { path->SetItems({{L"home", L"Home"}}); });
    Click(window, library);
    Check(path->GetItems().size() == 1 && !path->OpenOverflow(), "replace path during navigation");
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML toggle, accessible breadcrumb ancestors and responsive overflow");
}
