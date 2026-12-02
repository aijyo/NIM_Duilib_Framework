#pragma once
#include "duilib/UIlib.h"

namespace ui {

class TabView;
class PageTransitionBox;

// XML children form the page body. The title and close button are shown in the header.
class TabPage : public VBox {
public:
    TabPage() = default;
    TabPage(const TabPage&) = delete;
    void SetTitle(const std::wstring& title);
    const std::wstring& GetTitle() const { return title_; }
    void SetClosable(bool closable);
    bool IsClosable() const { return closable_; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    friend class TabView;
    std::wstring title_;
    bool closable_ = true;
    TabView* owner_ = nullptr;
};

class TabView : public VBox {
public:
    TabView();
    TabView(const TabView&) = delete;
    ~TabView() override;
    int GetCount() const override;
    TabPage* GetItemAt(std::size_t index) const override;
    int GetItemIndex(Control* page) const override;
    bool Add(Control* page) override;
    bool AddAt(Control* page, std::size_t index) override;
    bool Remove(Control* page) override;
    bool RemoveAt(std::size_t index) override;
    void RemoveAll() override;
    bool SetItemIndex(Control* page, std::size_t index) override;
    void SetAutoDestroy(bool enabled) override;
    bool IsAutoDestroy() const override;
    void SetDelayedDestroy(bool enabled) override;
    bool IsDelayedDestroy() const override;
    bool SelectItem(int index);
    int GetCurSel() const;
    bool ClosePage(std::size_t index);
    void SetReorderable(bool value) { reorderable_ = value; }
    bool IsReorderable() const { return reorderable_; }
    void ScrollHeader(int deltaPixels);
    int GetHeaderScrollPos() const;
    void SetPos(UiRect rect) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void AttachSelect(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }

private:
    friend class TabPage;
    bool SelectPage(int index, bool animate);
    void RefreshHeader(TabPage* page);
    void RevealSelected();
    void NotifySelection(int previous);
    void ReleasePage(TabPage* page);
    ScrollableBox* header_;
    PageTransitionBox* pages_;
    TabPage* selected_ = nullptr;
    int pending_index_ = -1;
    int tab_width_ = 136;
    bool reveal_ = false;
    bool reorderable_ = false;
    std::wstring selected_color_;
    std::wstring accent_color_;
    std::wstring tab_font_ = L"system_14";
    std::wstring active_font_ = L"system_bold_14";
};

}
