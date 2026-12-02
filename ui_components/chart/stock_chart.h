#pragma once

#include "stock_chart_data.h"
#include "stock_chart_renderer.h"
#include <memory>
#include <utility>
#include <vector>

namespace ui {

struct StockChartStyle {
    DWORD background = 0xfff9fbfc, grid = 0xffdce5e9, text = 0xff384c58;
    DWORD rise = 0xffc94844, fall = 0xff16836a, line = 0xff157d9b, average = 0xffaf740e;
    DWORD areaTop = 0x5b219aba, areaBottom = 0x05219aba, marker = 0xff9152a6;
    DWORD navigator = 0xff7999a5, selection = 0x301985a4, crosshair = 0xff63808c;
    bool gradient = true, dots = false, showAverage = true, connectPrices = true;
};

struct StockChartEvent {
    int64_t time;
    std::wstring label;
};
enum class StockBarPeriod { Day, Week, Month, Year };
struct StockMaStyle {
    size_t period;
    DWORD color;
};

struct StockChartDiagnostics {
    uint64_t paintedFrames = 0, plotRenders = 0, partialRenders = 0;
    uint64_t geometryBuilds = 0, overviewBuilds = 0;
    size_t visibleBuckets = 0, overviewBuckets = 0;
};

class StockChart : public Control {
public:
    StockChart();
    ~StockChart() override;

    bool SetBars(std::vector<StockBar> bars);
    bool SetIntradayPoints(std::vector<StockMinute> points);
    bool SetSessions(std::vector<StockSession> sessions);
    bool UpsertBar(const StockBar& bar);
    bool UpsertMinute(const StockMinute& point);
    const StockChartData& GetData() const;

    void SetRenderer(ChartBackend renderer);
    ChartBackend GetActualRenderer() const;
    ChartRenderTarget GetActualRenderTarget() const;
    const std::wstring& GetRendererAdapterName() const;
    // S_FALSE until a physical adapter is tried, S_OK on success, or its failure HRESULT.
    HRESULT GetHardwareResult() const;
    HRESULT GetFallbackReason() const;
    const StockChartDiagnostics& GetDiagnostics() const;
    void SetStyle(const StockChartStyle& style);
    const StockChartStyle& GetStyle() const;
    void SetEventMarkers(std::vector<StockChartEvent> markers);
    void SetDisplayUtcOffsetMinutes(int minutes);
    void SetBarPeriod(StockBarPeriod period);
    void SetPreviousClose(double price); // A non-positive or non-finite value hides the reference.
    void SetMovingAverages(std::vector<StockMaStyle> lines);

    StockRange GetViewport() const;
    void SetViewport(StockRange range);
    // [first,lastExclusive) raw indices. Date-based range endpoints are inclusive Unix seconds.
    void SetVisibleRange(size_t first, size_t lastExclusive);
    std::pair<size_t, size_t> GetVisibleRange() const;
    bool SetTimeRange(int64_t firstInclusive, int64_t lastInclusive);
    void PanBy(int64_t bars);
    void ZoomAt(double factor, double anchorFraction);
    // Coordinates in the hosting window's client area, including scroll offsets.
    UiRect GetNavigatorRect() const;
    UiRect GetPlotRect() const;

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void HandleMessage(EventArgs& event) override;

protected:
    void PaintStatusImage(IRenderContext* render) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    void ResetSeries();
    void AfterUpsert(StockRange oldDomain, int64_t time);
};

} // namespace ui
