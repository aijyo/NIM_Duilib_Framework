#pragma once

#include "duilib/UIlib.h"
#include "../flyout/flyout.h"

namespace ui {

class BreadcrumbBar : public HBox {
public:
    struct Item { std::wstring key, label; };
    using NavigateCallback = std::function<void(const std::wstring&)>;

    BreadcrumbBar();
    // The last item names the current location. Invoking an ancestor requests navigation;
    // the host supplies the new path after navigating successfully.
    bool SetItems(const std::vector<Item>& items);
    const std::vector<Item>& GetItems() const { return items_; }
    void SetNavigateCallback(NavigateCallback callback) { navigate_ = std::move(callback); }
    bool OpenOverflow();
    HWND GetPopupHWND() const { return menu_.GetPopupHWND(); }

    void SetPos(UiRect rect) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetEnabled(bool enabled) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;

private:
    void Rebuild();
    void Navigate(const std::wstring& key);
    void Paint(IRenderContext* render, const UiRect& rect) override;
    std::vector<Item> items_;
    std::vector<Label*> crumbs_, separators_;
    Button* overflow_ = nullptr;
    Label* overflow_separator_ = nullptr;
    size_t hidden_begin_ = 0, hidden_end_ = 0;
    int max_item_width_ = 180;
    std::wstring separator_ = L"\u203a";
    std::wstring item_class_, current_class_, separator_class_, overflow_class_, menu_item_class_;
    bool menu_open_on_press_ = false;
    NavigateCallback navigate_;
    Flyout menu_;
};

} // namespace ui
