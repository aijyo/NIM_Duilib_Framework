#include "StdAfx.h"
#include <chrono>

// The core library also builds with pre-Vista target headers.
#ifndef SPI_GETCLIENTAREAANIMATION
#define SPI_GETCLIENTAREAANIMATION 0x1042
#endif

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

} // namespace

bool MotionTimeline::SystemAllowsAnimation()
{
    BOOL allowed = TRUE;
    return !::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &allowed, 0) || allowed;
}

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

} // namespace ui
