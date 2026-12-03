#pragma once

namespace ui {

enum class MotionEasing { Linear, EaseIn, EaseOut, EaseInOut };

// Single-run interpolation on the Duilib UI thread. Starting again supersedes the old run.
class UILIB_API MotionTimeline {
public:
    using Frame = std::function<void(double)>;
    using Completion = std::function<void()>;

    MotionTimeline() = default;
    MotionTimeline(const MotionTimeline&) = delete;
    MotionTimeline& operator=(const MotionTimeline&) = delete;
    ~MotionTimeline() { Cancel(); }

    // Positive durations emit 0 immediately, then eased progress through 1.
    // A zero duration emits only 1. Completion can start another run or destroy the owner.
    void Play(int durationMs, MotionEasing easing, Frame frame, Completion complete = {});
    void Cancel();
    static bool SystemAllowsAnimation();
    bool IsPlaying() const { return playing_; }

private:
    nbase::WeakCallbackFlag run_;
    bool playing_ = false;
};

} // namespace ui
