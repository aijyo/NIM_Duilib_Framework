#pragma once
#include <chrono>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

namespace {
void require_ui(bool test, const char *why) {
    if (!test)
        throw std::runtime_error(why);
}
void check_replay(Workspace &window, Runtime &runtime, bool calendar_expected) {
    SetWindowPos(window.GetHWND(), HWND_TOP, 4, 4, 1200, 700, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    size_t daily = 0, minutes = 0;
    for (size_t series = 0; series < window.Series().size(); ++series) {
        window.Select(series);
        UpdateWindow(window.GetHWND());
        GdiFlush();
        const auto &key = window.Series()[series];
        const auto f = window.DisplayedAnalysis();
        const auto &model = window.chart->GetData();
        size_t i = 0;
        for (const auto &b : f.bars) {
            const bool minute = key.dataset == Dataset::Minutes;
            const auto *original = window.chart->At(b.time);
            require_ui(original && original->close == b.close, "original price or timestamp lost");
            const bool gap = std::any_of(f.coverage.begin(), f.coverage.end(), [&](const Coverage &c) {
                return c.kind == CoverageKind::Gap && c.begin <= b.time && b.time < c.end;
            });
            if (gap || b.state == PointState::Halted || b.state == PointState::Placeholder || !b.close ||
                (!minute && (!b.open || !b.low || !b.high)))
                continue;
            require_ui(i < model.Size(), "missing drawable bar");
            const auto at = minute ? model.Minute(i).time : model.Bar(i).time;
            const auto value = minute ? model.Minute(i).price : model.Bar(i).close;
            require_ui(at * second == b.time && value == b.close->value(), "projected price mismatch");
            ++i;
        }
        require_ui(i == model.Size() && window.chart->Version() == f.version,
                   "replay revision or count mismatch");
        if (key.dataset == Dataset::Minutes) {
            minutes += i;
            if (calendar_expected && i && f.instrument)
                require_ui(!model.Sessions().empty(), "missing minute sessions");
        } else
            daily += i;
        std::cout << key.instrument << " " << key.period << " committed=" << i << " revision=" << f.version
                  << " sessions=" << model.Sessions().size() << "\n";
        for (const auto &candidate : window.Keys()) {
            if (candidate.source != key.source || candidate.instrument != key.instrument ||
                candidate.dataset != Dataset::Quote)
                continue;
            const auto quotes = runtime.frame(candidate).quotes;
            if (quotes.empty())
                continue;
            const auto p = quotes.back().fields.find("current");
            if (p == quotes.back().fields.end())
                continue;
            for (int r = 0; r < window.quotes->GetRowCount(); ++r)
                if (window.quotes->GetCellText(r, 0) == Wide(candidate.instrument)) {
                    require_ui(window.quotes->GetCellText(r, 2) ==
                                   (p->second ? Wide(p->second->str()) : L"—"),
                               "quote precision or field validity lost");
                }
        }
    }
    std::cout << "checked_daily=" << daily << " checked_minutes=" << minutes << "\n";
}
void check_projection_rules(Workspace &window) {
    auto &chart = *window.chart;
    ChartFrame f;
    f.key = {"sim", "GAP", Dataset::Minutes, "1m"};
    f.generation = 42;
    f.version = 1;
    f.price_digits = 4;
    f.volume_digits = 1;
    for (int i = 0; i < 7; ++i) {
        Bar b;
        b.time = first_day + i * 60 * second;
        b.trading_day = 20240101;
        b.session = "regular";
        b.close = Decimal{123458 + i, 4};
        b.volume = Decimal{105, 1};
        f.bars.push_back(b);
    }
    f.bars[1].state = PointState::Halted;
    f.bars[2].state = PointState::Placeholder;
    f.coverage = {{f.bars[4].time, f.bars[4].time + 1, CoverageKind::Gap},
                  {f.bars[5].time + 1, f.bars[6].time - 1, CoverageKind::Gap}};
    chart.BeginView(f.key, 42);
    require_ui(chart.Present(f) && chart.GetData().Size() == 4 && chart.Omitted() == 3,
               "halt/placeholder/gap filtering");
    require_ui(chart.GetData().Minute(0).volume == 105 && chart.GetData().Minute(1).breakBefore &&
                   chart.GetData().Minute(2).breakBefore && chart.GetData().Minute(3).breakBefore,
               "lost volume precision or bridged explicit gap");
    f.volume_digits = 0;
    bool rejected = false;
    try {
        chart.Present(f);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require_ui(rejected && chart.GetData().Size() == 4, "lossy volume accepted");
    f = {};
    f.key = {"sim", "ADJUST", Dataset::Bars, "1d", "regular", "forward", "split-1"};
    f.version = 2;
    f.generation = 43;
    auto raw = example_events().front().bars;
    const Time split = raw[6].time;
    AdjustmentFactor factor{split, {5, 1}, {0, 0}, {2, 0}, {0, 0}};
    f.bars = adjust_raw_series(SeriesKey{"sim", "ADJUST"}, raw, {factor}, PriceAdjustment::Forward, 4);
    f.lines.push_back({evaluate(f.bars, {"SMA", {2}}).front()});
    chart.BeginView(f.key, 43);
    require_ui(chart.Present(f), "adjusted chart rejected");
    require_ui(f.bars[2].close->value() == raw[2].close->value() * .5 &&
                   chart.GetData().Bar(2).close == f.bars[2].close->value(),
               "adjustment projected incorrectly");
    chart.SetVisibleRange(4, 10);
    chart.SetCursorTime(true, f.bars[6].time / second);
    auto older = f.bars.front();
    older.time -= day;
    const __time64_t older_seconds = older.time / second;
    std::tm earlier{};
    require_ui(_gmtime64_s(&earlier, &older_seconds) == 0, "old bar outside calendar range");
    older.trading_day = (earlier.tm_year + 1900) * 10000 + (earlier.tm_mon + 1) * 100 + earlier.tm_mday;
    f.bars.insert(f.bars.begin(), older);
    f.lines[0].line = evaluate(f.bars, {"SMA", {2}}).front();
    ++f.version;
    require_ui(chart.Present(f), "historical page rejected");
    int64_t cursor = 0;
    require_ui(chart.GetVisibleRange().first == 5 && chart.GetCursorTime(cursor) && cursor == split / second,
               "historical prepend moved selected time");
    window.Select(0);
}
void check_worker_delivery(Workspace &window, Runtime &runtime, bool benchmark) {
    using Clock = std::chrono::steady_clock;
    auto &chart = *window.chart;
    const auto key = window.Series().front();
    Event update;
    update.key = key;
    update.kind = EventKind::Upsert;
    update.bars = {runtime.bars(key).back()};
    const int count = benchmark ? 120 : 1;
    std::vector<double> elapsed;
    for (int n = 0; n < count; ++n) {
        update.id = "ui-push-" + std::to_string(n);
        update.revision = 100 + n;
        update.bars[0].close = n % 2 ? update.bars[0].high : update.bars[0].low;
        Clock::time_point submitted;
        uint64_t commit = 0;
        const auto frames = chart.GetDiagnostics().paintedFrames;
        std::exception_ptr failure;
        std::thread source([&] {
            try {
                submitted = Clock::now();
                commit = runtime.ingest(update);
            } catch (...) {
                failure = std::current_exception();
            }
        });
        source.join();
        if (failure)
            std::rethrow_exception(failure);
        const auto deadline = Clock::now() + std::chrono::seconds(8);
        while (chart.Version() != commit && Clock::now() < deadline) {
            MSG message{};
            if (PeekMessage(&message, window.GetHWND(), frame_ready, frame_ready, PM_REMOVE))
                DispatchMessage(&message);
            else
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 2, QS_POSTMESSAGE);
        }
        UpdateWindow(window.GetHWND());
        GdiFlush();
        const auto painted = Clock::now();
        if (chart.Version() != commit || chart.PaintedVersion() != commit ||
            chart.GetDiagnostics().paintedFrames <= frames ||
            chart.At(update.bars[0].time)->close != update.bars[0].close) {
            std::cerr << "expected " << commit << " received " << chart.Version() << " painted "
                      << chart.PaintedVersion() << " frames " << frames << " -> "
                      << chart.GetDiagnostics().paintedFrames << " exact "
                      << chart.At(update.bars[0].time)->close->str() << " expected "
                      << update.bars[0].close->str() << "\n";
            throw std::runtime_error("worker update did not paint the committed revision");
        }
        if (!benchmark || n >= 20)
            elapsed.push_back(std::chrono::duration<double, std::milli>(painted - submitted).count());
    }
    std::sort(elapsed.begin(), elapsed.end());
    std::cout << "worker_to_gdi_flush_ms n=" << elapsed.size() << " p50=" << elapsed[(elapsed.size() - 1) / 2]
              << " p95=" << elapsed[(elapsed.size() * 95 + 99) / 100 - 1] << " max=" << elapsed.back()
              << "\n";
}
template <class T> T &skin_control(const Workspace &window, const wchar_t *name) {
    auto *control = dynamic_cast<T *>(window.FindControl(name));
    require_ui(control != nullptr, "missing or incorrectly typed skin control");
    return *control;
}
void check_indicator_controls(Workspace &window, Runtime &runtime) {
    auto &chart = *window.chart;
    auto click = [&](const wchar_t *id) { skin_control<ui::Control>(window, id).Activate(); };
    auto label = [&](const wchar_t *id) -> ui::Label & { return skin_control<ui::Label>(window, id); };
    auto &main = skin_control<ui::RichEdit>(window, L"main_params");
    auto &sub = skin_control<ui::RichEdit>(window, L"sub_params");
    auto chosen = [&](const std::vector<IndicatorSpec> &expected) {
        const auto f = window.DisplayedAnalysis();
        require_ui(f.version == chart.Version() && f.formulas.size() == expected.size(),
                   "displayed revision or formula count differs from selection");
        for (size_t i = 0; i < expected.size(); ++i)
            require_ui(f.formulas[i].name == expected[i].name && f.formulas[i].periods == expected[i].periods,
                       "selected formulas or parameters were lost");
        return f;
    };
    const auto initial = chosen({{"SMA", {5}}, {"VOL", {}}});
    require_ui(!sub.IsEnabled() && !label(L"main_legend_2").IsVisible() &&
                   label(L"sub_legend").GetText() == L"VOL\n" + Wide(initial.bars.back().volume->str()),
               "native volume legend or default input state is wrong");
    auto &next = skin_control<ui::Button>(window, L"step");
    require_ui(!next.IsEnabled(), "next event is enabled after the replay has finished");
    chart.SetVisibleRange(3, 22);
    const auto range = chart.GetVisibleRange();
    click(L"main_boll");
    click(L"sub_macd");
    chosen({{"BOLL", {20, 2}}, {"MACD", {12, 26, 9}}});
    require_ui(sub.IsEnabled() && label(L"sub_legend_3").IsVisible() &&
                   label(L"main_legend").GetStateTextColor(ui::kControlStateNormal) !=
                       label(L"main_legend_2").GetStateTextColor(ui::kControlStateNormal),
               "BOLL and MACD output keys are not individually visible");
    main.SetText(L"3, 2");
    sub.SetText(L"7, 4, 2");
    click(L"apply_params");
    chosen({{"BOLL", {20, 2}}, {"MACD", {12, 26, 9}}});
    require_ui(label(L"param_error").GetText().find(L"快线") != std::wstring::npos,
               "invalid MACD periods were not reported");
    sub.SetText(L"2，4，2");
    click(L"apply_params");
    auto f = chosen({{"BOLL", {3, 2}}, {"MACD", {2, 4, 2}}});
    require_ui(label(L"param_error").GetText().empty() && chart.GetVisibleRange() == range,
               "valid parameter application left an error or moved historical viewport");
    auto readouts = [&](size_t sample) {
        const wchar_t *labels[]{L"main_legend", L"main_legend_2", L"main_legend_3",
                                L"sub_legend",  L"sub_legend_2",  L"sub_legend_3"};
        require_ui(f.indicators.size() == std::size(labels), "missing BOLL or MACD lines");
        for (size_t i = 0; i < f.indicators.size(); ++i) {
            const auto &line = f.indicators[i];
            const auto expected = line.values.at(sample);
            double plotted = 0;
            require_ui(chart.GetIndicatorValueAt(Wide(line.name), f.bars[sample].time / second, plotted) ==
                               expected.has_value() &&
                           (!expected || plotted == *expected),
                       "plotted value differs from calculation");
            std::wostringstream number;
            number.imbue(std::locale::classic());
            if (expected)
                number << std::fixed << std::setprecision(2) << *expected;
            else
                number << L"—";
            require_ui(label(labels[i]).GetText() == Wide(line.name) + L"\n" + number.str(),
                       "legend does not follow active sample");
        }
    };
    readouts(f.bars.size() - 1);
    UpdateWindow(window.GetHWND());
    const auto plot = chart.GetPlotRect();
    ui::EventArgs event;
    event.Type = ui::kEventMouseMove;
    event.ptMouse = {plot.left + plot.GetWidth() / 2, plot.top + plot.GetHeight() / 2};
    chart.HandleMessage(event);
    int64_t cursor = 0;
    require_ui(chart.GetCursorTime(cursor), "crosshair did not pick a historical point");
    auto hit =
        std::find_if(f.bars.begin(), f.bars.end(), [&](const auto &b) { return b.time == cursor * second; });
    require_ui(hit != f.bars.end() && hit != f.bars.end() - 1,
               "crosshair did not reach historical timestamp");
    readouts(static_cast<size_t>(hit - f.bars.begin()));
    event.Type = ui::kEventMouseLeave;
    chart.HandleMessage(event);
    readouts(f.bars.size() - 1);
    std::ostringstream csv;
    write_analysis_csv(csv, window.DisplayedAnalysis(), f.bars.back().time, f.bars.back().time + 1);
    const auto output = csv.str();
    require_ui(output.find(",MID,UPPER,LOWER,DIF,DEA,MACD\r\n") != std::string::npos &&
                   output.find("[3,2]") != std::string::npos && output.find("[2,4,2]") != std::string::npos,
               "viewport export lost plotted columns or custom periods");
    runtime.wait_idle();
    click(L"period");
    const auto minute = chosen({{"BOLL", {3, 2}}, {"MACD", {2, 4, 2}}});
    require_ui(minute.key.dataset == Dataset::Minutes, "period button lost instrument context");
    for (int i = 0; i < window.quotes->GetRowCount(); ++i) {
        if (window.quotes->GetCellText(i, 0) == L"DEMO.STOCK") {
            require_ui(window.quotes->GetCellText(i, 1) == L"示例股票", "watch row missing descriptive name");
            window.quotes->SelectRow(i);
            break;
        }
    }
    click(L"main_ema");
    click(L"sub_kdj");
    runtime.wait_idle();
    MSG message{};
    while (PeekMessage(&message, window.GetHWND(), frame_ready, frame_ready, PM_REMOVE))
        DispatchMessage(&message);
    const auto other = chosen({{"EMA", {12}}, {"KDJ", {9, 3, 3}}});
    double value = 0;
    const auto t = other.bars.back().time / second;
    require_ui(other.key.instrument == "DEMO.STOCK" && other.key.dataset == Dataset::Minutes &&
                   chart.GetIndicatorValueAt(L"J", t, value) &&
                   !chart.GetIndicatorValueAt(L"DIF", t, value) &&
                   label(L"instrument_caption").GetText() == L"DEMO.STOCK",
               "old selection or pending frame replaced current instrument/indicators");
    click(L"main_none");
    click(L"sub_rsi");
    chosen({{"RSI", {14}}});
    require_ui(!main.IsEnabled() && label(L"main_legend").GetText() == L"无叠加" &&
                   !label(L"main_legend_2").IsVisible() && !label(L"sub_legend_2").IsVisible(),
               "disabled overlay or single-line secondary legend is incorrect");
    click(L"main_boll");
    click(L"sub_macd");
    chosen({{"BOLL", {3, 2}}, {"MACD", {2, 4, 2}}});
    click(L"main_sma");
    click(L"sub_vol");
    window.Select(0);
}
void check_workspace(Workspace &window, Runtime &runtime, bool benchmark) {
    auto &chart = *window.chart;
    const HWND hwnd = window.GetHWND();
    SetWindowPos(hwnd, HWND_TOP, 4, 4, 1200, 700, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    auto flush = [&] {
        UpdateWindow(hwnd);
        GdiFlush();
    };
    flush();
    auto n = chart.GetData().Size();
    require_ui(n == runtime.bars(window.Series().front()).size() && n >= 34,
               "daily replay is incomplete or has insufficient MACD history");
    require_ui(window.depth->GetRowCount() == 5 && window.trades->GetRowCount() == 8,
               "book/tape replay failed");
    const auto oldVersion = chart.Version();
    chart.SetVisibleRange(3, 12);
    const auto tailBefore = chart.TailUpdates();
    window.Step();
    require_ui(chart.Version() > oldVersion &&
                   chart.GetVisibleRange() == std::make_pair(size_t(3), size_t(12)),
               "correction changed a historical viewport");
    require_ui(chart.TailUpdates() == tailBefore + 1, "tail revision replaced the entire series");
    window.Select(1);
    require_ui(chart.GetData().IsMinute(), "minute period switch failed");
    window.Select(0);
    check_indicator_controls(window, runtime);
    check_worker_delivery(window, runtime, benchmark);
    ChartFrame stale;
    stale.key = {"demo", "DEMO.INDEX"};
    stale.generation = 0;
    stale.version = UINT64_MAX;
    require_ui(!chart.Present(stale), "old selection replaced the current chart");
    std::function<void(ChartFrame)> late;
    int wakes = 0;
    {
        ChartInbox inbox(stale.key, 0, [&] {
            ++wakes;
            return true;
        });
        late = inbox.Sink();
        stale.version = 3;
        late(stale);
        stale.version = 2;
        late(stale);
        auto pending = inbox.Take();
        require_ui(wakes == 1 && pending && pending->version == 3, "out-of-order UI coalescing");
    }
    late(stale);
    require_ui(wakes == 1, "posted after view destruction");
    window.quotes->SetQuotes({{"X", L"X", Decimal{10, 0}}, {"Y", L"Y", Decimal{2, 0}}});
    window.quotes->SelectRow(0);
    window.quotes->SortByColumn(2);
    require_ui(window.quotes->GetCellText(0, 0) == L"Y" && window.quotes->SelectedInstrument() == "X",
               "numeric sort or stable instrument selection");
    const auto visible = window.quotes->VisibleText();
    require_ui(visible.size() == 3 && visible[0][0] == L"证券" && visible[1][0] == L"Y",
               "visible quote export");
    check_projection_rules(window);
    for (UINT dpi : {96u, 144u, 192u}) {
        ui::DpiManager::GetInstance()->SetScale(dpi);
        chart.Invalidate();
        flush();
        require_ui(chart.GetPlotRect().GetWidth() > 0 && chart.GetDiagnostics().paintedFrames,
                   "DPI paint failed");
    }
    ui::DpiManager::GetInstance()->SetScale(96);
    for (auto backend :
         {ui::ChartBackend::Cpu, ui::ChartBackend::Direct2D, ui::ChartBackend::Direct2DHardware}) {
        chart.SetRenderer(backend);
        flush();
        require_ui(chart.GetActualRenderTarget() != ui::ChartRenderTarget::None,
                   "backend failed without recovery");
        std::cout << "requested_backend=" << int(backend)
                  << " actual_target=" << int(chart.GetActualRenderTarget())
                  << " fallback_hr=" << chart.GetFallbackReason() << "\n";
    }
    if (!benchmark)
        return;
    chart.SetRenderer(ui::ChartBackend::Cpu);
    constexpr size_t count = 1000000;
    std::vector<ui::StockBar> bars;
    ui::StockIndicatorSeries line{L"external", 0xff235f76, false, false, {}};
    bars.reserve(count);
    line.points.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const double close = 100 + std::sin(i * .01);
        bars.push_back({int64_t(i), close, close + .2, close - .3, close, 100});
        line.points.push_back({int64_t(i), close + .15});
    }
    require_ui(chart.SetBars(std::move(bars)), "benchmark bars rejected");
    std::vector<ui::StockIndicatorSeries> series;
    series.push_back(std::move(line));
    require_ui(chart.SetIndicatorSeries(std::move(series)), "benchmark line rejected");
    chart.SetSampleDetailFormatter({});
    chart.SetVisibleRange(250000, 750000);
    flush();
    const auto before = chart.GetDiagnostics();
    std::vector<double> frames;
    for (int i = 0; i < 168; ++i) {
        const auto start = std::chrono::steady_clock::now();
        chart.PanBy(i % 2 ? 800 : -800);
        flush();
        if (i >= 24)
            frames.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    const auto after = chart.GetDiagnostics();
    require_ui(after.plotRenders >= before.plotRenders + 168 && before.overviewBuilds == after.overviewBuilds,
               "benchmark did not draw all frames or rebuilt the overview");
    std::sort(frames.begin(), frames.end());
    PROCESS_MEMORY_COUNTERS_EX mem{};
    mem.cb = sizeof(mem);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&mem), sizeof(mem));
    std::cout << "bars=" << count
              << " visible=500000 external_lines=1 backend=" << int(chart.GetActualRenderTarget())
              << " frames=144 pan_p50_ms=" << frames[71] << " pan_p95_ms=" << frames[136]
              << " overview_rebuilds=" << (after.overviewBuilds - before.overviewBuilds)
              << " peak_working_set_mib=" << mem.PeakWorkingSetSize / (1024. * 1024.) << "\n";
}
} // namespace
