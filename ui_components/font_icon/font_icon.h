#pragma once

#include "duilib/UIlib.h"
#include <cstdint>

namespace ui {

class FontIcon : public Label {
public:
    FontIcon();
    void SetGlyph(const std::wstring& glyph) { SetText(glyph); }
    std::wstring GetGlyph() const { return GetText(); }
    bool SetCodePoint(uint32_t codepoint);
    UINT GetControlFlags() const override { return UIFLAG_DEFAULT; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
};

} // namespace ui
