#include "ui_components/badge/badge.h"
#include "ui_components/font_icon/font_icon.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "Badge/FontIcon: %s\n", message); std::exit(1); }
}
class Fixture : public ui::WindowImplBase {
    std::wstring GetWindowClassName() const override { return L"NimBadgeFontIconTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="220,70" shadowattached="false"><HBox>
            <Badge name="count" value="105" max="99" bkcolor="workspace_mint"/>
            <Badge name="dot" dot="true" dotsize="9"/>
            <FontIcon name="icon" codepoint="U+1F4DA" font="system_16"/>
        </HBox></Window>)";
    }
};
}

void RunBadgeFontIconTests()
{
    auto* window = new Fixture;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create fixture");
    auto* count = dynamic_cast<ui::Badge*>(window->FindControl(L"count"));
    auto* dot = dynamic_cast<ui::Badge*>(window->FindControl(L"dot"));
    auto* icon = dynamic_cast<ui::FontIcon*>(window->FindControl(L"icon"));
    Check(count && dot && icon, "factory creates all XML tags");
    Check(count->GetValue() == 105 && count->GetText() == L"99+" && count->GetBkColor() == L"workspace_mint", "XML number cap and color");
    Check(dot->IsVisible() && dot->GetText().empty(), "dot independent of number");
    int size = 9;
    ui::DpiManager::GetInstance()->ScaleInt(size);
    ui::CSize measured = dot->EstimateSize(ui::CSize(120, 80));
    Check(measured.cx == size && measured.cy == size, "dot diameter");
    count->SetValue(0);
    Check(!count->IsVisible(), "hide zero");
    count->SetShowZero(true);
    Check(count->IsVisible() && count->GetText() == L"0", "show zero");
    count->SetVisible(false);
    count->SetValue(42);
    Check(!count->IsVisible(), "explicitly hidden badge stays hidden");
    Check(icon->GetGlyph() == L"\xD83D\xDCDA" && icon->GetFont() == L"system_16", "supplementary codepoint and font override");
    icon->SetAttribute(L"codepoint", L"0xE721");
    icon->SetAttribute(L"codepoint", L"D800");
    icon->SetAttribute(L"codepoint", L"5g");
    Check(!icon->SetCodePoint(0x110000) && icon->GetGlyph() == L"\xE721", "invalid scalars preserve previous glyph");
    icon->SetAttribute(L"glyph", L"*");
    Check(icon->GetGlyph() == L"*" && !icon->IsMouseEnabled(), "literal glyph and pointer pass-through");
    ::DestroyWindow(hwnd);
}
