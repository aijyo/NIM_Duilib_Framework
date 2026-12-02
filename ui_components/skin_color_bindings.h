#pragma once

#include "duilib/UIlib.h"
#include <algorithm>
#include <vector>

namespace ui {

// A painter can keep native colors in its hot path while retaining XML names for ReloadSkin.
// Bound fields belong to the control and keep their addresses for the lifetime of these bindings.
class SkinColorBindings {
public:
    SkinColorBindings() = default;
    SkinColorBindings(const SkinColorBindings&) = delete;
    SkinColorBindings& operator=(const SkinColorBindings&) = delete;

    void Set(DWORD& color, const std::wstring& value)
    {
        if (value.empty()) return;
        color = GlobalManager::GetTextColor(value);
        auto it = std::find_if(names_.begin(), names_.end(),
            [&](const Binding& item) { return item.color == &color; });
        if (value.front() == L'#') {
            if (it != names_.end()) names_.erase(it);
        } else if (it != names_.end()) {
            it->name = value;
        } else {
            names_.push_back({&color, value});
        }
    }

    std::wstring Name(const DWORD& color) const
    {
        for (const auto& item : names_)
            if (item.color == &color) return item.name;
        wchar_t text[10];
        swprintf_s(text, L"#%08X", color);
        return text;
    }

    bool Refresh()
    {
        const auto current = GlobalManager::GetSkinVersion();
        if (version_ == current) return false;
        version_ = current;
        bool changed = false;
        for (const auto& item : names_) {
            const DWORD color = GlobalManager::GetTextColor(item.name);
            changed |= *item.color != color;
            *item.color = color;
        }
        return changed;
    }

    void Clear() { names_.clear(); }

private:
    struct Binding { DWORD* color; std::wstring name; };
    std::vector<Binding> names_;
    uint64_t version_ = 0;
};

} // namespace ui
