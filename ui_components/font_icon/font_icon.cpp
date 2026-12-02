#include "stdafx.h"
#include "font_icon.h"

namespace ui {

FontIcon::FontIcon()
{
    SetMouseEnabled(false);
    SetAttribute(L"align", L"center,vcenter");
    const auto style = GlobalManager::GetClassAttributes(L"advanced_font_icon");
    if (!style.empty()) ApplyAttributeList(style);
}

bool FontIcon::SetCodePoint(uint32_t codepoint)
{
    if (!codepoint || codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff)) return false;
    std::wstring glyph;
    if (codepoint <= 0xffff) glyph.push_back(static_cast<wchar_t>(codepoint));
    else {
        codepoint -= 0x10000;
        glyph.push_back(static_cast<wchar_t>(0xd800 + (codepoint >> 10)));
        glyph.push_back(static_cast<wchar_t>(0xdc00 + (codepoint & 0x3ff)));
    }
    SetGlyph(glyph);
    return true;
}

void FontIcon::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"glyph") SetGlyph(value);
    else if (name == L"codepoint") {
        const size_t start = value.compare(0, 2, L"U+") == 0 || value.compare(0, 2, L"0x") == 0 ? 2 : 0;
        if (value.size() == start || value.size() - start > 6 ||
            value.find_first_not_of(L"0123456789abcdefABCDEF", start) != std::wstring::npos) return;
        SetCodePoint(wcstoul(value.c_str() + start, nullptr, 16));
    }
    else Label::SetAttribute(name, value);
}

} // namespace ui
