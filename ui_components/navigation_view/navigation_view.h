#pragma once
#include "../motion/motion.h"

namespace ui {

class NavigationView;

// Children remain alive when switching pages. icon is a compact text glyph.
class NavigationPage : public VBox {
public:
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    const std::wstring& GetTitle() const { return title_; }
    const std::wstring& GetIcon() const { return icon_; }
private:
    friend class NavigationView;
    NavigationView* owner_ = nullptr;
    std::wstring title_, icon_;
};

class NavigationView : public HBox {
public:
    NavigationView();
    NavigationView(const NavigationView&) = delete;
    ~NavigationView() override;
    int GetCurSel() const { return GetItemIndex(selected_); }
    bool SelectItem(int index);
    bool CanGoBack() const { return !history_.empty(); }
    bool GoBack();
    bool IsCompact() const { return compact_; }
    void AttachSelect(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetPos(UiRect rect) override;
    void SetEnabled(bool enabled) override;

    bool Add(Control* page) override { return AddAt(page, GetCount()); }
    bool AddAt(Control* page, std::size_t index) override;
    bool Remove(Control* page) override { return RemoveAt(GetItemIndex(page)); }
    bool RemoveAt(std::size_t index) override;
    void RemoveAll() override;
    int GetCount() const override { return pages_->GetCount(); }
    NavigationPage* GetItemAt(std::size_t index) const override;
    int GetItemIndex(Control* page) const override { return pages_->GetItemIndex(page); }
    bool SetItemIndex(Control* page, std::size_t index) override;
    bool IsAutoDestroy() const override { return pages_->IsAutoDestroy(); }
    void SetAutoDestroy(bool enabled) override { pages_->SetAutoDestroy(enabled); }
    bool IsDelayedDestroy() const override { return pages_->IsDelayedDestroy(); }
    void SetDelayedDestroy(bool enabled) override { pages_->SetDelayedDestroy(enabled); }

private:
    friend class NavigationPage;
    using Direction = PageTransitionBox::Direction;
    void ShowPage(NavigationPage* page, int previous, Direction direction = Direction::Immediate);
    void RefreshItem(int index);
    void RefreshPane(int availableWidth);
    void ReleasePage(NavigationPage* page);
    VBox* pane_;
    Button* back_;
    ScrollableBox* links_;
    PageTransitionBox* pages_;
    NavigationPage* selected_ = nullptr;
    std::vector<NavigationPage*> history_;
    int pending_index_ = -1;
    int pane_width_ = 168, compact_width_ = 56, threshold_ = 620;
    bool compact_ = false;
    std::wstring item_class_, back_text_;
};

} // namespace ui
