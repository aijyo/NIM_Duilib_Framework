#include "stdafx.h"
#include "motion.h"
#include <chrono>
#include <cmath>
#include <cerrno>
#include <cwchar>

namespace ui {
namespace {

using Clock = std::chrono::steady_clock;

double Ease(double t, MotionEasing easing)
{
    switch (easing) {
    case MotionEasing::EaseIn: return t * t;
    case MotionEasing::EaseOut: return t * (2 - t);
    case MotionEasing::EaseInOut:
        return t < 0.5 ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
    default: return t;
    }
}

bool SystemAllowsAnimation()
{
    BOOL allowed = TRUE;
    return !::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &allowed, 0) || allowed;
}

bool ParseInt(const std::wstring& text, int& result)
{
    wchar_t* end = nullptr;
    errno = 0;
    const long value = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end || errno == ERANGE) return false;
    result = static_cast<int>(value);
    return true;
}

} // namespace

void MotionTimeline::Cancel()
{
    run_.Cancel();
    playing_ = false;
}

void MotionTimeline::Play(int durationMs, MotionEasing easing, Frame frame, Completion complete)
{
    Cancel();
    if (!frame) return;
    const auto run = run_.GetWeakFlag();
    playing_ = true;
    if (durationMs <= 0) {
        frame(1);
        if (run.expired()) return;
        Cancel();
        if (complete) complete();
        return;
    }
    const auto start = Clock::now();
    frame(0);
    if (run.expired()) return;
    // TimerManager checks run immediately before dispatch. Check again after every user callback
    // because it may cancel, replay, or destroy the timeline while the current tick is executing.
    auto tick = [this, run, start, durationMs, easing, frame, complete]() {
        const double elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (elapsed < durationMs) {
            frame(Ease(elapsed / durationMs, easing));
            return;
        }
        frame(1);
        if (run.expired()) return;
        Cancel();
        if (complete) complete();
    };
    TimerManager::GetInstance()->AddCancelableTimer(run, tick, 16, TimerManager::REPEAT_FOREVER);
}

void MotionBox::Play()
{
    BeginMotion(false);
}

void MotionBox::PlayOut()
{
    BeginMotion(true);
}

void MotionBox::BeginMotion(bool leaving)
{
    played_ = true;
    if (!GetWindow() || !IsInternVisible()) { CancelMotion(); return; }
    if (leaving && !IsVisible()) return;
    leaving_ = leaving;
    hidden_by_motion_ = false;
    if (!IsVisible()) Box::SetVisible_(true);
    const bool animate = motion_enabled_ && (!respect_system_ || SystemAllowsAnimation());
    const double start = leaving ? progress_ : 0;
    const int duration = animate ? static_cast<int>(std::lround(duration_ * (leaving ? start : 1))) : 0;
    timeline_.Play(duration, easing_, [this, start, leaving](double progress) {
        ApplyFrame(leaving ? start * (1 - progress) : progress);
    }, [this, leaving]() {
        const auto complete = complete_;
        if (leaving) {
            hidden_by_motion_ = true;
            Box::SetVisible_(false);
        }
        if (complete) complete();
    });
}

void MotionBox::Stop()
{
    if (hidden_by_motion_) {
        hidden_by_motion_ = false;
        Box::SetVisible_(true);
    }
    CancelMotion();
}

void MotionBox::CancelMotion()
{
    timeline_.Cancel();
    ApplyFrame(1);
}

void MotionBox::SetDuration(int milliseconds)
{
    duration_ = (std::max)(0, milliseconds);
}

void MotionBox::SetEffect(MotionEffect effect)
{
    effect_ = effect;
    ApplyFrame(progress_);
}

void MotionBox::SetOffset(int x, int y)
{
    offset_x_ = x;
    offset_y_ = y;
    ApplyFrame(progress_);
}

void MotionBox::SetMotionEnabled(bool enabled)
{
    motion_enabled_ = enabled;
    if (!enabled && IsPlaying()) BeginMotion(leaving_);
}

void MotionBox::ApplyFrame(double progress)
{
    progress_ = progress;
    opacity_ = effect_ == MotionEffect::Slide ? 255 : static_cast<BYTE>(std::lround(255 * progress));
    if (opacity_ == 255) layer_.reset();
    CPoint offset;
    if (effect_ != MotionEffect::Fade && progress < 1) {
        int x = offset_x_, y = offset_y_;
        DpiManager::GetInstance()->ScaleInt(x);
        DpiManager::GetInstance()->ScaleInt(y);
        offset.x = static_cast<int>(std::lround(x * (1 - progress)));
        offset.y = static_cast<int>(std::lround(y * (1 - progress)));
    }
    Invalidate();
    if (offset.x != offset_.x || offset.y != offset_.y) {
        offset_ = offset;
        ArrangeContents();
    }
}

void MotionBox::PaintChild(IRenderContext* render, const UiRect& paint)
{
    if (opacity_ == 255) { Box::PaintChild(render, paint); return; }
    UiRect slot = GetPos(), clip;
    if (!opacity_ || !::IntersectRect(&clip, &slot, &paint)) return;
    if (!layer_) layer_ = GlobalManager::CreateRenderContext();
    if (!layer_) return;
    // Composite descendants into one transparent surface. Overlapping children fade as a group.
    layer_->Resize(slot.GetWidth(), slot.GetHeight());
    layer_->SetRenderTransparent(true);
    layer_->Clear();
    const CPoint origin = layer_->SetWindowOrg(CPoint(slot.left, slot.top));
    Box::PaintChild(layer_.get(), clip);
    layer_->SetWindowOrg(origin);
    render->AlphaBlend(clip.left, clip.top, clip.GetWidth(), clip.GetHeight(), layer_->GetDC(),
        clip.left - slot.left, clip.top - slot.top, clip.GetWidth(), clip.GetHeight(), opacity_);
}

Control* MotionBox::FindControl(FINDCONTROLPROC proc, LPVOID data, UINT flags, CPoint scroll)
{
    if (!opacity_ && (flags & UIFIND_HITTEST)) return Control::FindControl(proc, data, flags, scroll);
    return Box::FindControl(proc, data, flags, scroll);
}

void MotionBox::MaybeAutoPlay()
{
    if (autoplay_ && !played_ && GetWindow() && IsVisible() && !::IsRectEmpty(&m_rcItem)) Play();
}

void MotionBox::SetPos(UiRect rc)
{
    Control::SetPos(rc);
    ArrangeContents();
    MaybeAutoPlay();
}

void MotionBox::ArrangeContents()
{
    UiRect area = GetPos();
    area.Deflate(GetLayout()->GetPadding());
    area.Offset(offset_);
    GetLayout()->ArrangeChild(m_items, area);
}

void MotionBox::SetWindow(Window* window, Box* parent, bool init)
{
    if (window != GetWindow()) { CancelMotion(); played_ = false; }
    Box::SetWindow(window, parent, init);
}

void MotionBox::SetWindow(Window* window)
{
    if (window != GetWindow()) { CancelMotion(); played_ = false; }
    PlaceHolder::SetWindow(window);
}

void MotionBox::SetVisible_(bool visible)
{
    if (visible && hidden_by_motion_) ApplyFrame(1);
    hidden_by_motion_ = false;
    if (!visible && IsPlaying()) CancelMotion();
    Box::SetVisible_(visible);
    if (visible) MaybeAutoPlay();
}

void MotionBox::SetInternVisible(bool visible)
{
    if (!visible && IsPlaying()) CancelMotion();
    Box::SetInternVisible(visible);
    if (visible) MaybeAutoPlay();
}

void MotionBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    int number;
    if (name == L"effect") {
        if (value == L"fade") SetEffect(MotionEffect::Fade);
        else if (value == L"slide") SetEffect(MotionEffect::Slide);
        else if (value == L"fade-slide") SetEffect(MotionEffect::FadeSlide);
    } else if (name == L"easing") {
        if (value == L"linear") SetEasing(MotionEasing::Linear);
        else if (value == L"ease-in") SetEasing(MotionEasing::EaseIn);
        else if (value == L"ease-out") SetEasing(MotionEasing::EaseOut);
        else if (value == L"ease-in-out") SetEasing(MotionEasing::EaseInOut);
    } else if (name == L"duration") {
        if (ParseInt(value, number) && number >= 0) SetDuration(number);
    } else if (name == L"offsetx" || name == L"offsety") {
        if (ParseInt(value, number)) {
            if (name == L"offsetx") SetOffset(number, offset_y_);
            else SetOffset(offset_x_, number);
        }
    } else if (name == L"autoplay") {
        autoplay_ = value == L"true";
    } else if (name == L"motionenabled") {
        SetMotionEnabled(value == L"true");
    } else if (name == L"respectsystemanimations") {
        respect_system_ = value == L"true";
    } else if (name == L"motionaction") {
        if (value == L"play") Play();
        else if (value == L"hide") PlayOut();
        else if (value == L"stop") Stop();
    } else {
        Box::SetAttribute(name, value);
    }
}

PageTransitionBox::PageTransitionBox()
{
    SetDuration(200);
}

bool PageTransitionBox::SetTransitionAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"transition") {
        if (value == L"none") {
            transition_enabled_ = false;
            StopTransition();
        } else if (value == L"fade" || value == L"slide" || value == L"fade-slide") {
            transition_enabled_ = true;
            SetAttribute(L"effect", value);
        }
    } else if (name == L"transitionduration") {
        SetAttribute(L"duration", value);
        if (GetDuration() == 0) StopTransition();
    } else {
        return false;
    }
    return true;
}

void PageTransitionBox::StopTransition()
{
    if (IsPlaying()) Stop();
}

void PageTransitionBox::SwitchPage(Control* previous, Control* next, Direction direction)
{
    StopTransition();
    if (previous && previous != next) previous->SetVisible_(false);
    if (!next) return;
    next->SetVisible_(true);
    if (!previous || previous == next || direction == Direction::Immediate || !transition_enabled_ ||
        GetDuration() == 0 || !IsVisible() || GetPos().IsRectEmpty()) return;

    const int slideDistance = 32; // logical pixels
    SetOffset(direction == Direction::FromLeft ? -slideDistance : slideDistance, 0);
    Play();
}

} // namespace ui
