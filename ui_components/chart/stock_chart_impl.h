#pragma once

#include "stock_chart.h"
#include "../skin_color_bindings.h"
#include "stock_chart_ma.h"
#include <limits>

namespace ui {

struct StockChart::Impl {
    enum Drag { None, Plot, Navigator, LeftHandle, RightHandle };
    struct Layout {
        UiRect price, secondary, volume, axis, nav, all;
        int dpi = 0;
        bool percentColumn = false;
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
    struct Indicator {
        StockIndicatorSeries series;
        std::vector<std::pair<size_t, size_t>> runs, blockExtremes;
        std::vector<std::vector<size_t>> sampled;
        std::vector<std::vector<ChartPoint>> lines;
        std::vector<ChartRect> columns;
    };
    std::vector<Indicator> indicators;
    bool secondaryPanel = false, hasSecondaryValues = false, linkedCursor = false;
    bool volumeVisible = true, indicatorReadout = true;
    int64_t cursorTime = 0;
    double secondaryLow = 0, secondaryHigh = 1;
    std::function<std::wstring(double)> priceFormat;
    std::function<std::wstring(uint64_t)> volumeFormat;
    std::function<std::wstring(int64_t, bool)> timeFormat;
    std::function<std::wstring(int64_t)> sampleDetail;
    std::function<void(StockRange)> viewListener;
    std::function<void(bool, int64_t)> cursorListener;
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

    Layout Measure(int width, int height, int dpi) const;
    float ColumnWidth(size_t index, const UiRect& pane) const;
    static int Dip(int logical);
    static double Clamp(double x, double low, double high);
    static float Map(double value, StockRange range, const UiRect& rect);
    int64_t Time(size_t index) const;
    std::wstring FormatTime(int64_t time, bool withDate) const;
    std::wstring PriceText(double value) const;
    std::wstring VolumeText(uint64_t value) const;
    void BuildIndicators(double& low, double& high);
    void MapIndicators();
    void DrawIndicators(ChartCanvas& canvas, bool secondary) const;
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
