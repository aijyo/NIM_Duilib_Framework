#pragma once
#include "duilib/UIlib.h"

namespace ui {

// The first pane is on the left in horizontal mode and at the top in vertical mode.
// Position, minimum sizes and divider width use logical (96 DPI) pixels.
class SplitView : public Box {
public:
    bool Add(Control* pane) override;
    bool AddAt(Control* pane, std::size_t index) override;
    void SetHorizontal(bool horizontal);
    void SetPosition(int position);
    int GetPosition() const;
    // A nonempty key restores the last user drag for this executable (logical pixels).
    void SetPersistKey(const std::wstring& key);
    void SetMinimumSizes(int first, int second);
    void SetDividerWidth(int width);
    UiRect GetDividerRect() const { return divider_; }
    // Sent once on release. wParam contains the final logical position.
    void AttachDragEnd(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetPos(UiRect rect) override;
    void PaintChild(IRenderContext* render, const UiRect& clip) override;
    void HandleMessage(EventArgs& event) override;

private:
    void SaveDragPosition() const;
    std::wstring persist_key_;
    int restored_position_ = -1;
    bool horizontal_ = true;
    int position_ = -1; // Center until positioned by the application or user.
    int first_min_ = 0;
    int second_min_ = 0;
    int divider_width_ = 6;
    bool dragging_ = false;
    bool hovered_ = false;
    int drag_offset_ = 0;
    UiRect divider_;
    std::wstring divider_color_;
};

}
