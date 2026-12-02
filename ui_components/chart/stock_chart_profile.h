#pragma once

#include <windows.h>
#include <array>
#include <cstddef>

namespace ui {
namespace stock_profile {

enum class Stage {
    Frame, Input, UpdateWindow, Queue, FlushGdi, Paint, BuildPlot, Overview, Geometry,
    Render, DrawBase, D2DBind, D2DRecord, D2DEnd, MaskBuild, MaskUpload, Blit, Overlay, Readback, Count
};
static const std::size_t StageCount = static_cast<std::size_t>(Stage::Count);

struct Counter {
    LONGLONG inclusive = 0;  // Includes timed descendants on the same thread.
    LONGLONG self = 0;       // Excludes all direct descendants. Self times can be added.
    unsigned calls = 0;
};
using FrameSample = std::array<Counter, StageCount>;

inline bool Enabled() {
    static const bool enabled = [] {
        wchar_t value[2] = {};
        return ::GetEnvironmentVariableW(L"STOCK_CHART_PROFILE", value, 2) == 1 && value[0] == L'1';
    }();
    return enabled;
}

inline double Milliseconds(LONGLONG ticks) {
    static const double factor = [] {
        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency(&frequency);
        return frequency.QuadPart > 0 ? 1000.0 / frequency.QuadPart : 0.0;
    }();
    return ticks * factor;
}

class Scope;
class Capture {
public:
    // Benchmarks perform synchronous input and paint on a single UI thread.
    // The sample must outlive this capture and all scopes created inside it.
    explicit Capture(FrameSample& sample) : sample_(sample), parent_(Active()) { Active() = this; }
    ~Capture() { Active() = parent_; }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

private:
    friend class Scope;
    // External-linkage inline function: the EXE and static-library TUs share the
    // same TLS slot. Other UI threads never join the benchmark's frame.
    static Capture*& Active() {
#ifdef _MSC_VER
        static __declspec(thread) Capture* active = nullptr;
#else
        static thread_local Capture* active = nullptr;
#endif
        return active;
    }
    FrameSample& sample_;
    Capture* parent_;
    Scope* current_ = nullptr;
};

class Scope {
public:
    explicit Scope(Stage stage) : capture_(Capture::Active()), stage_(stage) {
        if (!capture_) return;
        parent_ = capture_->current_;
        capture_->current_ = this;
        ::QueryPerformanceCounter(&started_);
    }
    ~Scope() { Stop(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    void Stop() {
        if (!capture_) return;
        LARGE_INTEGER finished;
        ::QueryPerformanceCounter(&finished);
        const LONGLONG elapsed = finished.QuadPart - started_.QuadPart;
        Counter& counter = capture_->sample_[static_cast<std::size_t>(stage_)];
        counter.inclusive += elapsed;
        counter.self += elapsed - childTicks_;
        ++counter.calls;
        if (parent_) parent_->childTicks_ += elapsed;
        capture_->current_ = parent_;
        capture_ = nullptr;
    }

private:
    Capture* capture_;
    Stage stage_;
    Scope* parent_ = nullptr;
    LARGE_INTEGER started_;
    LONGLONG childTicks_ = 0;
};

} // namespace stock_profile
} // namespace ui
