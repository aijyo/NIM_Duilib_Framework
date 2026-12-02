#include "ui_components/panel_layouts/panel_layouts.h"
#include "ui_components/rich_tool_tip/rich_tool_tip.h"
#include "ui_components/hot_key_box/hot_key_box.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool result, const char* label)
{
    if (!result) { std::fprintf(stderr, "WPF basics: %s\n", label); std::exit(1); }
}
class BasicsWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWpfBasicTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="400,300" shadowattached="false"><VBox>
          <DockPanel name="dock" height="80" padding="2,3,2,3" childmargin="2">
            <DockPane dock="top" height="10"/><DockPane dock="right" width="20"/>
            <DockPane dock="bottom" height="13"/><DockPane dock="left" width="12"/>
            <Control/><Control float="true" width="3" height="3"/><Control visible="false"/>
          </DockPanel>
          <UniformGrid name="grid" columns="2" height="64" childmargin="4" padding="2,2,2,2">
            <Control/><Control visible="false"/><Control margin="1,2,3,4"/><Control/>
            <Control float="true" width="2" height="2"/>
          </UniformGrid>
          <Button name="hint_target" height="24" text="Target"/><HotKeyBox name="hot"/>
          <RichToolTip name="tip" target="hint_target" popupwidth="165" popupheight="55" delay="0">
             <Label name="caption" height="20" text="Caption"/><Label name="detail" height="20" text="Detail"/>
          </RichToolTip>
        </VBox></Window>)";
    }
};

void Rect(ui::Control* c, int l, int t, int r, int b, const char* context)
{
    ui::UiRect expected(l, t, r, b);
    auto actual = c->GetPos();
    if (!::EqualRect(&actual, &expected)) {
        std::fprintf(stderr, "actual %ld,%ld,%ld,%ld; expected %d,%d,%d,%d\n", actual.left, actual.top,
                     actual.right, actual.bottom, l,t,r,b);
        Check(false, context);
    }
}

void CheckLayout(BasicsWindow* w)
{
    auto dock = dynamic_cast<ui::DockPanel*>(w->FindControl(L"dock"));
    auto grid = dynamic_cast<ui::UniformGrid*>(w->FindControl(L"grid"));
    Check(dock && grid, "XML layout factory");
    dock->SetPos(ui::UiRect(0, 0, 100, 80));
    Rect(dock->GetItemAt(0), 2,3,98,13, "top strip");
    Rect(dock->GetItemAt(1), 78,15,98,77, "right strip after top");
    Rect(dock->GetItemAt(2), 2,64,76,77, "bottom strip after right");
    Rect(dock->GetItemAt(3), 2,15,14,62, "left strip");
    Rect(dock->GetItemAt(4), 16,15,76,62, "last visible child fills remaining space");
    dock->SetLastChildFill(false);
    dock->GetItemAt(4)->SetFixedWidth(11);
    dock->SetPos(dock->GetPos());
    Rect(dock->GetItemAt(4), 16,15,27,62, "last child can dock normally");

    grid->SetPos(ui::UiRect(0,0,105,64));
    Rect(grid->GetItemAt(0),2,2,50,30,"uniform first cell");
    Rect(grid->GetItemAt(2),55,4,100,26,"uniform second cell margins and rounding");
    Rect(grid->GetItemAt(3),2,34,50,62,"wrap to second row");
    Rect(grid->GetItemAt(4),2,2,4,4,"floating overlay skips cells");
    grid->SetFixedHeight(DUI_LENGTH_AUTO);
    grid->GetItemAt(0)->SetFixedHeight(13);
    Check(grid->EstimateSize(ui::CSize(105,64)).cy == 34, "auto size includes padding, gaps and all rows");
    grid->SetDimensions(1,0);
    Check(grid->EstimateSize(ui::CSize(105,64)).cy == 17, "rows determine columns and invalidate cached size");
    grid->SetDimensions(0,0);
    Check(grid->EstimateSize(ui::CSize(105,64)).cy == 34, "automatic square grid");
}

void CheckDpiLayout()
{
    auto dpi = ui::DpiManager::GetInstance();
    const UINT scale = dpi->GetScale();
    if (dpi->IsAdaptDPI()) dpi->SetScale(144);
    ui::UniformGrid grid;
    grid.SetDimensions(1, 2);
    grid.GetLayout()->SetPadding(ui::UiRect(4, 4, 4, 4));
    grid.GetLayout()->SetChildMargin(6);
    grid.Add(new ui::Control);
    grid.Add(new ui::Control);
    const int p = MulDiv(4, dpi->GetScale(), 100), gap = MulDiv(6, dpi->GetScale(), 100);
    grid.SetPos(ui::UiRect(0, 0, 125, 60));
    Rect(grid.GetItemAt(0), p, p, p + (125 - 2*p - gap)/2, 60 - p, "DPI-scaled grid padding");
    Check(grid.GetItemAt(1)->GetPos().left - grid.GetItemAt(0)->GetPos().right == gap,
          "cell gap scales once at the active DPI");
    if (dpi->IsAdaptDPI()) dpi->SetScale(MulDiv(scale, 96, 100));
}

void CheckTip(BasicsWindow* w)
{
    auto tip = dynamic_cast<ui::RichToolTip*>(w->FindControl(L"tip"));
    auto target = w->FindControl(L"hint_target");
    Check(tip && target && tip->FindContent(L"detail"), "rich XML template constructed");
    auto label = dynamic_cast<ui::Label*>(tip->FindContent(L"detail"));
    std::wstring data = L"row one";
    tip->SetContentBinder([&](ui::Control& source, ui::VBox&) {
        Check(&source == target, "binder receives current target");
        label->SetText(data);
    });
    target->SetFocus();
    auto pos = target->GetPos();
    const LPARAM xy = MAKELPARAM(pos.left + 2, pos.top + 2);
    w->SendMessage(WM_MOUSEMOVE, 0, xy);
    Check(tip->IsOpen() && label->GetText() == data, "real pointer hover binds multiple XML fields");
    const HWND popup = tip->GetPopupHWND();
    Check((::GetWindowLongPtr(popup, GWL_EXSTYLE) & WS_EX_NOACTIVATE) &&
          (::SendMessage(popup, WM_NCHITTEST, 0, 0) == HTTRANSPARENT) && w->GetFocus() == target,
          "tooltip keeps keyboard focus and passes mouse hit testing through");
    data = L"row two";
    tip->Refresh();
    Check(label->GetText() == data && tip->GetPopupHWND() == popup, "virtual row refresh reuses live template");
    w->SendMessage(WM_MOUSELEAVE);
    Check(!tip->IsOpen(), "leave dismisses tooltip");
    w->SendMessage(WM_KEYDOWN, VK_F1);
    Check(tip->IsOpen(), "F1 on focused target opens tooltip");
    w->SendMessage(WM_KEYDOWN, VK_ESCAPE);
    Check(!tip->IsOpen(), "Escape dismisses tooltip");
    tip->SetAttribute(L"delay", L"100");
    w->SendMessage(WM_MOUSEMOVE, 0, xy);
    Check(!tip->IsOpen(), "positive hover delay defers showing");
    w->SendMessage(WM_MOUSELEAVE);
    w->SendMessage(WM_TIMER, reinterpret_cast<UINT_PTR>(tip));
    Check(!tip->IsOpen(), "leaving the target cancels pending hover");
    w->SendMessage(WM_MOUSEMOVE, 0, xy);
    w->SendMessage(WM_TIMER, reinterpret_cast<UINT_PTR>(tip));
    Check(tip->IsOpen(), "hover timer shows target");
    w->SendMessage(WM_MOUSELEAVE);
    tip->SetAttribute(L"delay", L"0");
    target->SetEnabled(false);
    w->SendMessage(WM_MOUSEMOVE, 0, xy);
    Check(!tip->IsOpen(), "disabled targets are opt-in");
    tip->SetAttribute(L"showondisabled", L"true");
    w->SendMessage(WM_MOUSEMOVE, 0, xy);
    Check(tip->IsOpen(), "disabled hint opt-in uses hit-tested target");
    ::SendMessage(tip->GetPopupHWND(), WM_TIMER, 71, 0);
    Check(tip->IsOpen(), "disabled target stays open during anchor tracking");
    tip->SetTarget(nullptr);
    Check(!tip->IsOpen() && !tip->ShowForTarget(), "detach closes popup and releases target");
    auto temporary = new ui::Control;
    auto root = static_cast<ui::Box*>(w->GetRoot());
    root->SetDelayedDestroy(false);
    root->Add(temporary);
    tip->SetTarget(temporary);
    root->Remove(temporary);
    Check(!tip->ShowForTarget(), "weak target tolerates deletion of recycled control");
}

void CheckKeys(BasicsWindow* w)
{
    auto hk = dynamic_cast<ui::HotKeyBox*>(w->FindControl(L"hot"));
    Check(hk != nullptr, "hotkey XML");
    std::wstring canonical;
    Check(!hk->SetValue(L"Alt+Tab") && !hk->SetValue(L"Ctrl+Middle") &&
          !ui::HotKeyBox::NormalizeValue(L"XButton1", canonical) &&
          ui::HotKeyBox::NormalizeValue(L"XButton1", canonical, true),
          "legacy parser reserves Tab and mouse keys require explicit opt-in");
    for (auto stored : { L"", L"CTRL+SHIFT+ALT+NUMPAD2", L"CTRL+NUMPADADD", L"WIN+EQUAL",
                         L"LBRACKET", L"RBRACKET", L"APOSTROPHE", L"CTRL+XBUTTON1", L"SHIFT+MIDDLE" }) {
        Check(hk->SetStorageValue(stored) && hk->GetStorageValue() == stored, "storage round trip");
    }
    Check(!hk->SetStorageValue(L"CTRL+UNKNOWN") && hk->GetStorageValue() == L"SHIFT+MIDDLE",
          "invalid settings do not erase previous key");
    hk->Clear(false);
    hk->SetFocus();
    auto rect = hk->GetPos();
    const LPARAM xy = MAKELPARAM(rect.left + 2, rect.top + 2);
    w->SendMessage(WM_MBUTTONDOWN, MK_MBUTTON, xy);
    Check(hk->GetValue().empty(), "mouse capture defaults off");
    hk->SetAttribute(L"capturemouse", L"true");
    w->SendMessage(WM_KEYDOWN, VK_LCONTROL);
    w->SendMessage(WM_XBUTTONDOWN, MAKEWPARAM(MK_XBUTTON2, XBUTTON2), xy);
    w->SendMessage(WM_KEYUP, VK_LCONTROL);
    Check(hk->GetValue() == L"Ctrl+XButton2" && hk->GetStorageValue() == L"CTRL+XBUTTON2",
          "side button capture with modifier");
    w->SendMessage(WM_MBUTTONDOWN, MK_MBUTTON, xy);
    Check(hk->GetValue() == L"Middle", "middle button capture");
    w->SendMessage(WM_XBUTTONDOWN, MAKEWPARAM(MK_XBUTTON1, XBUTTON1), MAKELPARAM(0, 0));
    Check(hk->GetValue() == L"Middle", "mouse presses outside recording control keep original binding");
}
}

void RunWpfBasicTests()
{
    auto w = new BasicsWindow;
    auto hwnd = w->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "native window");
    w->GetRoot()->SetPos(ui::UiRect(0,0,400,300));
    CheckLayout(w);
    CheckDpiLayout();
    w->GetRoot()->SetPos(ui::UiRect(0,0,400,300));
    CheckTip(w);
    CheckKeys(w);
    ::DestroyWindow(hwnd);
    std::puts("PASS: WPF dock and uniform layouts, rich tooltip and hotkey settings");
}
