#include "duilib/UIlib.h"
#include "base/util/string_util.h"
#include "ui_components/chart/stock_chart.h"
#include "ui_components/chart/stock_chart_profile.h"
#include "sample_data.h"
#include "render_checks.h"
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace {
namespace profile = ui::stock_profile;
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::duration<double, std::milli>;
const size_t kCount = 1000000;
const int kFrames = 144;

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const char* TargetName(ui::ChartRenderTarget target) {
    switch (target) {
    case ui::ChartRenderTarget::None: return "none";
    case ui::ChartRenderTarget::CpuDib: return "cpu_dib";
    case ui::ChartRenderTarget::Direct2DSharedBitmap: return "d2d_shared_bitmap";
    case ui::ChartRenderTarget::Direct2DHardwareTexture: return "d2d_hardware_texture";
    case ui::ChartRenderTarget::Direct2DDeviceContext: return "d2d_dc";
    }
    return "unknown";
}

bool CheckTarget(const ui::StockChart& chart, ui::ChartBackend requested, const char* phase) {
    const auto actual = chart.GetActualRenderer();
    const auto target = chart.GetActualRenderTarget();
    std::string adapter = nbase::UTF16ToUTF8(chart.GetRendererAdapterName());
    for (char& c : adapter)
        if (static_cast<unsigned char>(c) < 32 || c == '"') c = '?';
    std::printf("renderer phase=%s requested=%s actual_backend=%s actual_target=%s adapter=\"%s\""
                " hardware_hresult=0x%08lx fallback_hresult=0x%08lx\n", phase,
                stock_example::BackendName(requested), stock_example::BackendName(actual), TargetName(target),
                adapter.c_str(), static_cast<unsigned long>(chart.GetHardwareResult()),
                static_cast<unsigned long>(chart.GetFallbackReason()));
    return stock_example::MatchesTarget(requested, actual, target);
}

class BenchWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimStockChartBenchmark"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="1200,700" shadowattached="false"><VBox bkcolor="white"><StockChart name="chart"/></VBox></Window>)";
    }
};

class Harness {
public:
    explicit Harness(bool layered) {
        ::DisableProcessWindowsGhosting();
        auto window = new BenchWindow;
        hwnd = window->Create(nullptr, L"StockChart benchmark", WS_POPUP, WS_EX_TOOLWINDOW, layered);
        Require(hwnd != nullptr, "could not create chart window");
        chart = dynamic_cast<ui::StockChart*>(window->FindControl(L"chart"));
        Require(chart != nullptr, "StockChart XML factory");
        ::SetWindowPos(hwnd, HWND_TOP, 4, 4, 1200, 700, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        Flush();
    }
    ~Harness() { if (::IsWindow(hwnd)) ::DestroyWindow(hwnd); }
    void Flush() const {
        ::UpdateWindow(hwnd);
        DispatchQueuedMessages();
        ::GdiFlush();
    }
    void FlushProfiled() const {
        {
            profile::Scope time(profile::Stage::UpdateWindow);
            ::UpdateWindow(hwnd);
        }
        {
            profile::Scope time(profile::Stage::Queue);
            DispatchQueuedMessages();
        }
        {
            profile::Scope time(profile::Stage::FlushGdi);
            ::GdiFlush();
        }
    }
    void DispatchQueuedMessages() const {
        // Service the real UI queue, including the paints posted by layered windows.
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            // All benchmark gestures are sent synchronously; discard ambient desktop input
            // (for example the synthetic move generated when the window acquires capture).
            if (msg.hwnd == hwnd && ((msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST) ||
                                     msg.message == WM_MOUSELEAVE || msg.message == WM_MOUSEHOVER)) continue;
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
        }
    }
    void Mouse(UINT type, int x, int y) const {
        ::SendMessage(hwnd, type, type == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
    }
    void Wheel(int delta, int x, int y) const {
        POINT pt = {x, y};
        ::ClientToScreen(hwnd, &pt);
        ::SendMessage(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(pt.x, pt.y));
    }
    HWND hwnd = nullptr;
    ui::StockChart* chart = nullptr;
};

PROCESS_MEMORY_COUNTERS_EX Memory() {
    PROCESS_MEMORY_COUNTERS_EX m = {};
    Require(::GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m)) != FALSE,
            "GetProcessMemoryInfo");
    return m;
}

void PrintMemory(const char* phase) {
    const auto m = Memory();
    const double mib = 1048576.0;
    std::printf("memory phase=%s private_MiB=%.2f working_set_MiB=%.2f peak_commit_MiB=%.2f peak_working_set_MiB=%.2f\n",
                phase, m.PrivateUsage/mib, m.WorkingSetSize/mib, m.PeakPagefileUsage/mib, m.PeakWorkingSetSize/mib);
}

struct ProfiledFrame {
    int step;
    double elapsedMs;
    double threadMCycles;
    profile::FrameSample sample;
};

bool ReadUiCycles(ULONG64& cycles) {
    // Available on Vista and later; leave XP-compatible binaries free of a hard import.
    typedef BOOL (WINAPI *QueryCycles)(HANDLE, PULONG64);
    static const QueryCycles query = reinterpret_cast<QueryCycles>(
        ::GetProcAddress(::GetModuleHandleW(L"kernel32.dll"), "QueryThreadCycleTime"));
    return query && query(::GetCurrentThread(), &cycles) != FALSE;
}

const char* StageName(size_t stage) {
    static const char* const names[] = {
        "frame", "input", "update_window", "queue", "gdi_flush", "paint", "build_plot", "overview",
        "geometry", "render", "draw_base", "d2d_bind", "d2d_record", "d2d_end", "mask_build",
        "mask_upload", "blit", "overlay", "readback"
    };
    static_assert(_countof(names) == profile::StageCount, "Keep profiling stage names in enum order");
    return names[stage];
}

void PrintPairedFrame(const char* operation, const char* rank, const ProfiledFrame& frame) {
    const auto& total = frame.sample[static_cast<size_t>(profile::Stage::Frame)];
    const auto selfTicks = [&](profile::Stage stage) { return frame.sample[static_cast<size_t>(stage)].self; };
    const auto hostTicks = selfTicks(profile::Stage::Input) + selfTicks(profile::Stage::UpdateWindow)
                         + selfTicks(profile::Stage::Queue);
    // Frame.self excludes scopes around SendMessage, UpdateWindow, the queue and GdiFlush.
    // The clock residual is just the difference between the benchmark and QPC scope boundaries.
    std::printf("profile_frame operation=%s rank=%s measured_step=%d elapsed_ms=%.3f qpc_frame_ms=%.3f"
                " frame_self_ms=%.3f input_window_queue_self_ms=%.3f outer_clock_residual_ms=%.3f",
                operation,rank,frame.step,frame.elapsedMs,profile::Milliseconds(total.inclusive),
                profile::Milliseconds(total.self),profile::Milliseconds(hostTicks),
                frame.elapsedMs-profile::Milliseconds(total.inclusive));
    if (frame.threadMCycles >= 0) std::printf(" ui_thread_mcycles=%.3f\n",frame.threadMCycles);
    else std::puts(" ui_thread_mcycles=unavailable");
    for (size_t j = 1; j < frame.sample.size(); ++j) {
        const auto& phase = frame.sample[j];
        if (phase.calls)
            std::printf("profile_frame_stage operation=%s rank=%s stage=%s calls=%u inclusive_ms=%.3f self_ms=%.3f\n",
                        operation,rank,StageName(j),phase.calls,profile::Milliseconds(phase.inclusive),
                        profile::Milliseconds(phase.self));
    }
}

void PrintStageProfile(const char* operation, std::vector<ProfiledFrame>& rows) {
    if (rows.empty()) return;
    // Preserve whole frames while ordering, so the slow-frame breakdown never sums marginal percentiles.
    std::sort(rows.begin(),rows.end(),[](const ProfiledFrame& a,const ProfiledFrame& b) {
        return a.elapsedMs == b.elapsedMs ? a.step < b.step : a.elapsedMs < b.elapsedMs;
    });
    const size_t median = (rows.size()-1)/2;
    const size_t p95 = static_cast<size_t>(std::ceil(rows.size()*.95))-1;
    std::printf("profile_operation operation=%s frames=%zu stages=inclusive_and_self"
                " percentiles=nearest_rank slow_group=p95_through_max slow_frames=%zu\n",
                operation,rows.size(),rows.size()-p95);
    for (size_t j = 0; j < profile::StageCount; ++j) {
        size_t active = 0;
        unsigned long long calls = 0;
        LONGLONG slowSelf = 0, otherSelf = 0;
        std::vector<LONGLONG> inclusive, self;
        inclusive.reserve(rows.size());
        self.reserve(rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& phase = rows[i].sample[j];
            if (phase.calls) ++active;
            calls += phase.calls;
            inclusive.push_back(phase.inclusive);
            self.push_back(phase.self);
            if (i >= p95) slowSelf += phase.self;
            else otherSelf += phase.self;
        }
        if (!active) continue;
        std::sort(inclusive.begin(),inclusive.end());
        std::sort(self.begin(),self.end());
        const double slow = profile::Milliseconds(slowSelf)/(rows.size()-p95);
        const double other = p95 ? profile::Milliseconds(otherSelf)/p95 : 0.0;
        std::printf("profile_stage operation=%s stage=%s active_frames=%zu calls=%llu"
                    " inclusive_p50_ms=%.3f inclusive_p95_ms=%.3f self_p50_ms=%.3f self_p95_ms=%.3f"
                    " slow_self_mean_ms=%.3f other_self_mean_ms=%.3f slow_minus_other_ms=%.3f\n",
                    operation,StageName(j),active,calls,profile::Milliseconds(inclusive[median]),
                    profile::Milliseconds(inclusive[p95]),profile::Milliseconds(self[median]),
                    profile::Milliseconds(self[p95]),slow,other,slow-other);
    }
    PrintPairedFrame(operation,"p95",rows[p95]);
    PrintPairedFrame(operation,"worst",rows.back());
}

template<typename Input>
void Measure(Harness& h, const char* label, Input input) {
    const int warmup = 24;
    std::vector<double> times;
    times.reserve(kFrames);
    const bool collect = profile::Enabled();
    std::vector<ProfiledFrame> profiles;
    if (collect) profiles.reserve(kFrames);
    const auto previous = h.chart->GetDiagnostics();
    for (int i = 0; i < warmup+kFrames; ++i) {
        const auto before = h.chart->GetViewport();
        const auto frames = h.chart->GetDiagnostics().paintedFrames;
        double elapsed;
        if (collect) {
            profile::FrameSample sample = {};
            profile::Capture recording(sample);
            ULONG64 startCycles = 0, endCycles = 0;
            const bool gotCycles = ReadUiCycles(startCycles);
            const auto start = Clock::now();
            {
                profile::Scope frame(profile::Stage::Frame);
                {
                    profile::Scope dispatch(profile::Stage::Input);
                    input(i);
                }
                h.FlushProfiled();
            }
            elapsed = Ms(Clock::now() - start).count();
            const bool validCycles = gotCycles && ReadUiCycles(endCycles) && endCycles >= startCycles;
            const double mcycles = validCycles ? static_cast<double>(endCycles-startCycles)/1000000.0 : -1.0;
            if (i >= warmup) profiles.push_back({i-warmup+1,elapsed,mcycles,sample});
        } else {
            const auto start = Clock::now();
            input(i);
            h.Flush();
            elapsed = Ms(Clock::now() - start).count();
        }
        const auto after = h.chart->GetViewport();
        if (after.begin == before.begin && after.end == before.end) {
            std::fprintf(stderr,"operation=%s step=%d unchanged=[%.2f,%.2f) capture=%d\n",
                         label,i,before.begin,before.end,int(::GetCapture()==h.hwnd));
            throw std::runtime_error("gesture did not change viewport");
        }
        if (h.chart->GetDiagnostics().paintedFrames <= frames) {
            std::fprintf(stderr,"operation=%s step=%d before=[%.2f,%.2f) after=[%.2f,%.2f) GDI_handles=%lu\n",
                         label,i,before.begin,before.end,after.begin,after.end,
                         ::GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS));
            throw std::runtime_error("frame was not painted");
        }
        if (i >= warmup) times.push_back(elapsed);
    }
    const auto now = h.chart->GetDiagnostics();
    Require(now.overviewBuilds == previous.overviewBuilds, "pan/zoom rebuilt the full-history overview");
    Require(now.visibleBuckets <= size_t(h.chart->GetPlotRect().GetWidth())+1, "drawing exceeds screen density");
    std::sort(times.begin(), times.end());
    std::printf("operation=%s frames=%d p50_ms=%.3f p95_ms=%.3f max_ms=%.3f overview_rebuilds=%llu\n",
        label, kFrames, times[(times.size()-1)/2], times[size_t(std::ceil(times.size()*.95))-1], times.back(),
        static_cast<unsigned long long>(now.overviewBuilds-previous.overviewBuilds));
    if (collect) PrintStageProfile(label,profiles);
}

void Drag(Harness& h, const char* op, int x, int y, int maxDistance) {
    h.Mouse(WM_LBUTTONDOWN,x,y);
    int last = x;
    Measure(h,op,[&](int i) {
        const int step = (i+1)%48;
        last = x + (std::min)(step, 48-step) * maxDistance / 24;
        h.Mouse(WM_MOUSEMOVE,last,y);
    });
    h.Mouse(WM_LBUTTONUP,last,y);
    h.Flush();
}

void Bench(ui::ChartBackend requested, bool layered) {
    Harness h(layered);
    auto& chart = *h.chart;
    chart.SetRenderer(requested);
    h.Flush();
    PrintMemory("empty_window");
    const int64_t epoch = stock_example::Utc(2020,1,1);
    std::vector<ui::StockBar> bars;
    bars.reserve(kCount);
    for (size_t i=0; i<kCount; ++i) bars.push_back(stock_example::Sample(i,epoch+60*int64_t(i)));
    const auto start = Clock::now();
    Require(chart.SetBars(std::move(bars)), "load bars");
    chart.SetMovingAverages({{5, 0xffa97e22}, {20, 0xff6966b0}});
    chart.SetVisibleRange(250000,750000);
    h.Flush();
    std::printf("bars=%zu record_bytes=%zu actual_backend=%s fallback_hresult=0x%08lx layered=%d sma=5,20 load_and_first_paint_ms=%.2f\n",
                kCount,sizeof(ui::StockBar),stock_example::BackendName(chart.GetActualRenderer()),static_cast<unsigned long>(chart.GetFallbackReason()),
                int(layered),Ms(Clock::now()-start).count());
    Require(CheckTarget(chart, requested, "loaded"), "requested benchmark render target unavailable");
    PrintMemory("loaded");
    const auto plot = chart.GetPlotRect(), nav = chart.GetNavigatorRect();
    const int px = plot.left+plot.GetWidth()/2, py = plot.top+plot.GetHeight()/2;
    const int ny = nav.top+nav.GetHeight()/2;
    Drag(h,"plot_drag",px,py,144);
    chart.SetVisibleRange(250000,750000); h.Flush();
    Drag(h,"navigator_drag",nav.left+nav.GetWidth()/2,ny,120);
    chart.SetVisibleRange(250000,750000); h.Flush();
    Drag(h,"navigator_resize",nav.left+nav.GetWidth()/4,ny,120);
    chart.SetVisibleRange(250000,750000); h.Flush();
    Measure(h,"wheel_zoom",[&](int i) { h.Wheel((i/8)%2 ? -WHEEL_DELTA : WHEEL_DELTA,px,py); });
    Require(CheckTarget(chart, requested, "after_gestures"), "render target changed during benchmark");
    PrintMemory("after_gestures");
}

} // namespace

int RunStockBenchmark(ui::ChartBackend backend, bool layered) {
    try { Bench(backend,layered); return 0; }
    catch (const std::exception& e) { std::fprintf(stderr,"StockChart benchmark: %s\n",e.what()); return 1; }
}

namespace {
std::vector<BYTE> Snapshot(Harness& h) {
    auto surface = h.chart->GetWindow()->GetRenderContext();
    const BYTE* bits = surface->GetBits();
    Require(bits && surface->GetWidth() == 1200 && surface->GetHeight() == 700, "window backing surface");
    return {bits, bits + size_t(surface->GetWidth()) * surface->GetHeight() * 4};
}

void CheckFrame(Harness& h, const char* name) {
    h.Flush();
    const auto partial = Snapshot(h);
    h.chart->SetStyle(h.chart->GetStyle()); // Recreate the reference image from the full scene.
    h.Flush();
    const auto reference = Snapshot(h);
    size_t differingPixels = 0;
    int left = 1200, top = 700, right = 0, bottom = 0, worst = 0;
    for (size_t i = 0; i < reference.size(); i += 4) {
        for (size_t channel = 0; channel < 4; ++channel) {
            int difference = std::abs(int(partial[i+channel]) - int(reference[i+channel]));
            if (difference > 2) {
                const int x = int((i/4)%1200), y = int((i/4)/1200);
                left = (std::min)(x,left); right = (std::max)(x,right);
                top = (std::min)(y,top); bottom = (std::max)(y,bottom);
                worst = (std::max)(worst,difference);
                ++differingPixels; break;
            }
        }
    }
    std::printf("check=%s differing_pixels_over_2=%zu\n", name, differingPixels);
    if (differingPixels) std::fprintf(stderr,"difference bounds x=%d..%d row=%d..%d channel_delta=%d\n",left,right,top,bottom,worst);
    Require(differingPixels == 0, "partial and full redraw differ");
}

bool CheckCharts(ui::ChartBackend backend) {
    Harness h(false);
    auto& c = *h.chart;
    c.SetRenderer(backend);
    c.SetMovingAverages({{5,0xffa97e22},{20,0xff6966b0}}); // K-line settings can survive a switch to intraday.
    auto points = stock_example::Minutes();
    Require(c.SetIntradayPoints(points) && c.SetSessions(stock_example::Sessions()), "intraday input");
    c.SetPreviousClose(58.0);
    h.Flush();
    if (!CheckTarget(c, backend, "check_start")) {
        if (backend == ui::ChartBackend::Direct2DHardware && FAILED(c.GetHardwareResult()) &&
            c.GetActualRenderer() != ui::ChartBackend::Direct2DHardware) {
            std::printf("SKIP: d2d-gpu checks, hardware target unavailable (HRESULT 0x%08lx)\n",
                        static_cast<unsigned long>(c.GetHardwareResult()));
            return false;
        }
        throw std::runtime_error("unexpected check render target");
    }
    const auto span = c.GetViewport();
    Require(span.end > c.GetData().Position(points.size()-1), "fixed time axis includes future minutes");
    std::vector<ui::StockBucket> buckets;
    c.GetData().BuildBuckets(span,1,buckets);
    Require(buckets.size() == 2 && buckets[1].breakBefore, "lunch break preserved at maximum compression");
    auto last = points.back();
    last.price = points[points.size()-2].price;
    const auto partials = c.GetDiagnostics().partialRenders;
    Require(c.UpsertMinute(last), "correct final price");
    h.Flush();
    Require(c.GetDiagnostics().partialRenders > partials, "stable fixed axis should repaint a strip");
    CheckFrame(h,"intraday_correction");
    last.time += 60;
    Require(c.UpsertMinute(last), "append intraday point");
    CheckFrame(h,"intraday_append");
    auto style = c.GetStyle();
    style.dots = true;
    c.SetStyle(style);
    c.SetEventMarkers({{points.front().time,L"open"},{last.time,L"last"}});
    h.Flush();
    const auto geometry = c.GetDiagnostics().geometryBuilds;
    const auto plot = c.GetPlotRect();
    ::SendMessage(h.hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(plot.left+50,plot.top+50));
    h.Flush();
    Require(c.GetDiagnostics().geometryBuilds == geometry, "hover rebuilt price geometry");
    auto bars = stock_example::Daily(false);
    const auto firstDate = bars[100].time, endDate = bars[199].time;
    Require(c.SetBars(std::move(bars)) && c.SetTimeRange(firstDate,endDate), "inclusive time range");
    Require(c.GetVisibleRange() == std::make_pair(size_t(100),size_t(200)), "date range boundaries");
    double mean = 0;
    for (size_t i=80; i<100; ++i) mean += c.GetData().Bar(i).close/20;
    Require(std::abs(c.GetData().CloseMean(80,100)-mean) < 1e-10, "original-period close mean");
    c.SetMovingAverages({{5,0xffa97e22},{20,0xff6966b0}});
    const auto before = c.GetViewport();
    c.ZoomAt(2,.3);
    const auto after = c.GetViewport();
    Require(std::abs((before.begin+.3*(before.end-before.begin))-(after.begin+.3*(after.end-after.begin))) < 1e-6,
            "cursor zoom anchor");
    Require(!c.SetTimeRange(0,1), "empty date range");
    const auto fixed = c.GetVisibleRange();
    ui::StockBar tail = c.GetData().Bar(c.GetData().Size()-1);
    tail.time += 86400;
    Require(c.UpsertBar(tail) && c.GetVisibleRange() == fixed, "history viewport stable on append");
    Require(!c.SetBars({{0,1,0,2,1,0}}) && c.GetVisibleRange() == fixed, "malformed input is atomic");
    auto old = c.GetData().Bar(0);
    const auto anchoredTime = c.GetData().Bar(fixed.first).time;
    old.time -= 86400;
    Require(c.UpsertBar(old) && c.GetData().Bar(c.GetVisibleRange().first).time == anchoredTime,
            "history viewport stable on prepend");
    CheckFrame(h,"candle_view");
    Require(c.SetBars({}) && !c.SetTimeRange(0,10), "empty series");
    h.Flush();
    Require(CheckTarget(c, backend, "check_end"), "render target changed during checks");
    return true;
}
}

int RunStockChecks() {
    try {
        CheckCharts(ui::ChartBackend::Cpu);
        CheckCharts(ui::ChartBackend::Direct2D);
        stock_example::CheckRenderPaths(ui::ChartBackend::Cpu);
        stock_example::CheckRenderPaths(ui::ChartBackend::Direct2D);
        std::puts("PASS: CPU and Direct2D window, intraday, candles, incremental redraw and viewport");
        if (CheckCharts(ui::ChartBackend::Direct2DHardware)) {
            stock_example::CheckRenderPaths(ui::ChartBackend::Direct2DHardware);
            std::puts("PASS: d2d-gpu hardware texture window and primitive checks");
        }
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr,"StockChart check: %s\n",e.what()); return 1; }
}
