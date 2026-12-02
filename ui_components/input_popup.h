#pragma once

#include "duilib/UIlib.h"
#include <set>

namespace ui {
namespace input_detail {

const wchar_t kAccent[] = L"workspace_accent";
const wchar_t kMist[] = L"workspace_tint";
const wchar_t kSurface[] = L"workspace_panel";
const wchar_t kLine[] = L"workspace_line";
const wchar_t kInk[] = L"workspace_ink";
const wchar_t kMuted[] = L"workspace_muted";
const wchar_t kWhite[] = L"white";

inline void EnsurePalette()
{
    // Theme definitions take precedence. Standalone controls also work with a
    // minimal host skin that only declares its own fonts and text colors.
    static const bool registered = [] {
        GlobalManager::AddDefaultTextColor(kAccent, 0xff186653);
        GlobalManager::AddDefaultTextColor(kMist, 0xffe5f2eb);
        GlobalManager::AddDefaultTextColor(kSurface, 0xfffffefa);
        GlobalManager::AddDefaultTextColor(kLine, 0xffcddbd3);
        GlobalManager::AddDefaultTextColor(kInk, 0xff203d34);
        GlobalManager::AddDefaultTextColor(kMuted, 0xff65786f);
        GlobalManager::AddDefaultTextColor(kWhite, 0xffffffff);
        return true;
    }();
    (void)registered;
}

inline std::wstring SkinColor(std::wstring value)
{
    EnsurePalette();
    return value;
}

inline int Scaled(int value) { return DpiManager::GetInstance()->ScaleInt(value); }

inline void RoundPopup(HWND window, int width, int height, int logicalDiameter = 12)
{
    const int diameter = Scaled(logicalDiameter);
    HRGN shape = ::CreateRoundRectRgn(0, 0, width + 1, height + 1, diameter, diameter);
    if (shape && !::SetWindowRgn(window, shape, TRUE)) ::DeleteObject(shape);
}

inline void PaintPopupBorderToDC(HDC dc, int width, int height, COLORREF borderColor, int logicalDiameter = 12)
{
    if (!dc || width <= 1 || height <= 1) return;
    const int diameter = Scaled(logicalDiameter);
    int saved = ::SaveDC(dc);
    ::SelectObject(dc, ::GetStockObject(DC_PEN));
    ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
    ::SetDCPenColor(dc, borderColor);
    ::RoundRect(dc, 0, 0, width, height, diameter, diameter);
    ::RestoreDC(dc, saved);
}

inline void PaintPopupBorder(HWND window, COLORREF borderColor, int logicalDiameter = 12)
{
    if (!window || !::IsWindowVisible(window)) return;
    HDC dc = ::GetWindowDC(window);
    if (!dc) return;
    RECT rc = {};
    ::GetWindowRect(window, &rc);
    PaintPopupBorderToDC(dc, rc.right - rc.left, rc.bottom - rc.top, borderColor, logicalDiameter);
    ::ReleaseDC(window, dc);
}

class ChevronButton : public Button {
public:
    enum Direction { Down, Previous, Next };
    explicit ChevronButton(Direction direction) : direction_(direction) {
        SetStateTextColor(kControlStateNormal, SkinColor(kAccent));
        SetStateColor(kControlStateHot, SkinColor(kMist));
        SetBorderRound(CSize(6, 6));
    }

protected:
    void PaintText(IRenderContext* render) override {
        if (!GetText().empty()) { Button::PaintText(render); return; }
        const UiRect rect = GetPos();
        int x = rect.left + rect.GetWidth() / 2, y = rect.top + rect.GetHeight() / 2;
        const int span = Scaled(4), half = Scaled(2);
        std::wstring color = GetStateTextColor(GetState());
        if (color.empty()) color = GetStateTextColor(kControlStateNormal);
        auto pen = GlobalManager::CreatePen(GlobalManager::GetTextColor(color), Scaled(2));
        if (direction_ == Down) {
            render->DrawLine(pen.get(), x - span, y - half, x, y + half);
            render->DrawLine(pen.get(), x, y + half, x + span, y - half);
        } else {
            int tip = direction_ == Previous ? -half : half;
            render->DrawLine(pen.get(), x - tip, y - span, x + tip, y);
            render->DrawLine(pen.get(), x + tip, y, x - tip, y + span);
        }
    }
private:
    Direction direction_;
};

inline void SetPartClass(Control* part, Control* owner, const std::wstring& style)
{
    // The XML builder applies attributes before attaching a composite's children.
    // Give the child access to the containing window's local Class definitions.
    if (!part->GetWindow()) part->SetWindow(owner->GetWindow());
    part->SetClass(style);
}

inline UiRect PopupRect(Control* anchor, int width, int height)
{
    UiRect field = anchor->GetPosWithScrollOffset();
    ::MapWindowPoints(anchor->GetWindow()->GetHWND(), HWND_DESKTOP,
                      reinterpret_cast<POINT*>(&field), 2);
    MONITORINFO monitor = { sizeof(MONITORINFO) };
    ::GetMonitorInfo(::MonitorFromRect(&field, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& work = monitor.rcWork;
    width = (std::min)(width, int(work.right - work.left));
    height = (std::min)(height, int(work.bottom - work.top));
    int x = (std::max)(int(work.left), (std::min)(int(field.left), int(work.right - width)));
    const int gap = Scaled(4);
    int y = field.bottom + gap;
    if (y + height > work.bottom) y = (std::max)(int(work.top), int(field.top - gap - height));
    return UiRect(x, y, x + width, y + height);
}

inline void ConfigureField(RichEdit* edit, Button* arrow, HBox* field)
{
    field->SetFixedHeight(36);
    field->SetBorderSize(1);
    field->SetBorderColor(SkinColor(kLine));
    field->SetBorderRound(CSize(7, 7));
    field->SetBkColor(SkinColor(kSurface));
    field->SetAttribute(L"padding", L"2,2,3,2");
    edit->SetAttribute(L"padding", L"9,0,3,0");
    edit->SetAttribute(L"multiline", L"false");
    edit->SetWantTab(false);
    edit->SetAttribute(L"align", L"left,vcenter");
    edit->SetAttribute(L"promptmode", L"true");
    edit->SetAttribute(L"normaltextcolor", SkinColor(kInk));
    edit->SetAttribute(L"promptcolor", SkinColor(kMuted));
    arrow->SetFixedWidth(30);
    arrow->SetFixedHeight(DUI_LENGTH_STRETCH);
    field->Add(edit);
    field->Add(arrow);
}

} // namespace input_detail
} // namespace ui
