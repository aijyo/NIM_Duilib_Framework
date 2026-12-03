#pragma once

#include "duilib/UIlib.h"

namespace ui {

enum class MotionEffect { Fade, Slide, FadeSlide };

// The box reserves a fixed layout slot and animates all its XML children together.
class MotionBox : public Box {
public:
    void Play();
    void PlayOut();
    void Stop();
    bool IsPlaying() const { return timeline_.IsPlaying(); }
    double GetProgress() const { return progress_; }
    MotionEffect GetEffect() const { return effect_; }
    void SetEffect(MotionEffect effect);
    MotionEasing GetEasing() const { return easing_; }
    void SetEasing(MotionEasing easing) { easing_ = easing; }
    int GetDuration() const { return duration_; }
    void SetDuration(int milliseconds);
    void SetOffset(int x, int y);
    void SetMotionEnabled(bool enabled);
    bool IsMotionEnabled() const { return motion_enabled_; }
    void SetCompleteCallback(MotionTimeline::Completion callback) { complete_ = std::move(callback); }

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetPos(UiRect rc) override;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
    void SetWindow(Window* window) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;
    void PaintChild(IRenderContext* render, const UiRect& paint) override;
    Control* FindControl(FINDCONTROLPROC proc, LPVOID data, UINT flags, CPoint scroll = CPoint()) override;

private:
    void ApplyFrame(double progress);
    void ArrangeContents();
    void BeginMotion(bool leaving);
    void CancelMotion();
    void MaybeAutoPlay();
    MotionTimeline timeline_;
    MotionTimeline::Completion complete_;
    std::unique_ptr<IRenderContext> layer_;
    double progress_ = 1;
    MotionEffect effect_ = MotionEffect::FadeSlide;
    MotionEasing easing_ = MotionEasing::EaseOut;
    int duration_ = 280;
    int offset_x_ = 0;
    int offset_y_ = 16;
    BYTE opacity_ = 255;
    CPoint offset_;
    bool motion_enabled_ = true;
    bool respect_system_ = true;
    bool autoplay_ = false;
    bool played_ = false;
    bool leaving_ = false;
    bool hidden_by_motion_ = false;
};

// The selected page moves inside this host while the navigation controls stay in place.
class PageTransitionBox : public MotionBox {
public:
    enum class Direction { Immediate, FromLeft, FromRight };
    PageTransitionBox();
    bool SetTransitionAttribute(const std::wstring& name, const std::wstring& value);
    void SwitchPage(Control* previous, Control* next, Direction direction);
    void StopTransition();

private:
    bool transition_enabled_ = false;
};

} // namespace ui
