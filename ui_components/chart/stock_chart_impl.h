#pragma once

#include "stock_chart.h"
#include "../skin_color_bindings.h"
#include "stock_chart_ma.h"
#include <limits>

namespace ui {

struct StockChart::Impl {
    enum Drag { None, Plot, Navigator, LeftHandle, RightHandle };
    struct Layout {
        UiRect price, volume, axis, nav, all;
        int dpi = 0;
    };
    struct Scale {
        double low = 0, high = 1;
        uint64_t maxVolume = 1;
    };
    struct PriceRun {
        std::vector<ChartPoint> price;
    };
    struct Scene {
        std::vector<PriceRun> runs;
        std::vector<std::vector<ChartPoint>> meanRuns;
        std::vector<ChartSegment> wicks[2];
        std::vector<ChartRect> bodies[2], volumes[2];
        std::vector<ChartPoint> markers;
    };
    // Counts immediately before each pixel bucket, allowing a corrected suffix to be replaced in place.
    struct RunCursor {
        size_t count, tail;
    };
    struct SceneCursor {
        RunCursor price, mean;
        size_t candles[2], volumes[2], markers;
    };

    StockChartData data;
    StockChartRenderer renderer;
    ChartBackend requested = ChartBackend::Auto;
    StockChartStyle style;
    SkinColorBindings skinColors;
    StockChartDiagnostics diagnostics;
    StockRange view = {0, 0}, dragStart = {0, 0};
    Layout layout;
    Scale scale;
    Scene scene;
    std::vector<StockBucket> buckets, overview;
    std::vector<std::vector<StockAveragePoint>> minuteAverages;
    std::vector<StockChartEvent> events;
    struct MovingAverage {
        StockMaStyle style;
        std::vector<StockMaSample> samples;
        std::vector<ChartPoint> points;
    };
    std::vector<MovingAverage> averages;
    double previousClose = 0;
    StockBarPeriod period = StockBarPeriod::Day;
    std::vector<std::vector<ChartPoint>> overviewLines;
    std::vector<SceneCursor> plotCursors;
    std::vector<RunCursor> navCursors;
    std::vector<Scale> plotPrefix, navPrefix;
    StockRange navDomain = {0, 0};
    size_t navFirstDirty = StockChartData::npos;
    int navDirtyLeft = 0;
    bool drawDots = false;
    bool incrementalPaintRequested = false, requestFullAfterPaint = false;
    bool fullSurface = true, fullPlot = true, plotDirty = true, navDirty = true;
    size_t firstDirty = StockChartData::npos;
    Drag drag = None;
    CPoint pointer = {-1, -1};
    bool hover = false;
    int dragX = 0, utcOffset = 0;
    std::wstring font;

    static Layout Measure(int width, int height, int dpi);
    static int Dip(int logical);
    static double Clamp(double x, double low, double high);
    static float Map(double value, StockRange range, const UiRect& rect);
    int64_t Time(size_t index) const;
    std::wstring FormatTime(int64_t time, bool withDate) const;
    void ResetSurface();
    void DirtyView();
    bool View(StockRange range);
    void BuildPlot();
    void BuildOverview();
    bool TailDamage(size_t changed, UiRect& damage) const;
    UiRect QuoteRect(bool inspecting) const;
    void DrawScene(ChartCanvas& canvas) const;
    void DrawOverlay(IRenderContext* target, const UiRect& dest) const;
    bool UpdateSurface(const UiRect& dest);
    UiRect Selection() const;
    Drag HitTestNavigator(const Layout& l, CPoint pt) const;
    static LPCTSTR CursorForNavigator(Drag mode);
};

} // namespace ui
