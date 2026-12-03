#pragma once

namespace ui {

// Optional paint state owned by a Button. The button keeps its normal layout and hit target.
class UILIB_API ButtonAttention {
public:
    bool HasStarted() const { return started_; }
    void Paint(Control& owner, IRenderContext* render, const UiRect& paint);
    void Invalidate(Control& owner, const UiRect* nextPosition = nullptr) const;

private:
    MotionTimeline timeline_;
    double strength_ = 0;
    bool started_ = false;
    bool reduced_ = false;
};

} // namespace ui
