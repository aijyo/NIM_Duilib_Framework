#pragma once

#include "duilib/UIlib.h"
#include <functional>
#include <memory>
#include <vector>

namespace ui {

class VirtualizingGridView : public ScrollableBox {
public:
    // Cards present model data. The grid owns focus and selection. Bind each
    // mutable part every time a card is assigned to another model index.
    using BindItem = std::function<void(Box* card, int index)>;

    VirtualizingGridView();
    void SetItems(int count, BindItem bind);
    void SetItemCount(int count);
    void Refresh();
    int GetItemCount() const { return count_; }
    int GetRealizedCount() const { return static_cast<int>(slots_.size()); }
    int GetColumnCount() const { return columns_; }
    int GetSelectedIndex() const { return selected_; }
    bool SelectItem(int index, bool notify = true);
    bool EnsureVisible(int index);
    void AttachSelect(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetPos(UiRect rect) override;
    void SetScrollPos(CSize pos) override;
    void SetWindow(Window* window, Box* parent, bool init) override;
    void ClearImageCache() override;
    UINT GetControlFlags() const override;
    void HandleMessage(EventArgs& event) override;
    void PaintChild(IRenderContext* render, const UiRect& paint) override;

protected:
    CSize CalcRequiredSize(const UiRect& available) override;

private:
    struct Slot {
        std::unique_ptr<Box> card;
        int index = -1;
    };
    void LayoutCards();
    void UpdateLayout();
    std::unique_ptr<Box> CreateCard();
    UiRect CardRect(int index) const;
    int HitItem(CPoint point) const;
    long long ContentOffset() const;
    void ScrollToOffset(long long target);

    int count_ = 0, selected_ = -1, columns_ = 1;
    int item_width_ = 180, item_height_ = 80, gap_ = 8;
    int height_ = 1, spacing_ = 0;
    long long content_height_ = 0;
    UiRect viewport_;
    std::wstring template_path_, selection_color_;
    std::unique_ptr<WindowBuilder> template_builder_;
    bool template_loaded_ = false;
    uint64_t template_skin_version_ = 0;
    BindItem bind_;
    std::vector<Slot> slots_;
};

} // namespace ui
