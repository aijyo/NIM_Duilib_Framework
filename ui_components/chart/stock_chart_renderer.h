#pragma once

#include "duilib/UIlib.h"
#include <functional>
#include <memory>
#include <string>

namespace ui {

enum class ChartBackend { Auto, Cpu, Direct2D, Direct2DHardware };
enum class ChartRenderTarget { None, CpuDib, Direct2DSharedBitmap, Direct2DHardwareTexture, Direct2DDeviceContext };

// Coordinates and stroke widths are local physical pixels. Colors are straight AARRGGBB.
struct ChartPoint { float x, y; };
struct ChartSegment { ChartPoint a, b; };
struct ChartRect { float left, top, right, bottom; };
struct ChartGradient {
    DWORD top_color, bottom_color;
    float top_y, bottom_y;
};

class ChartCanvas {
public:
    virtual ~ChartCanvas() {}
    virtual const RECT& Dirty() const = 0;
    // Clip replaces the previous plot clip. The dirty rectangle always applies.
    virtual void Clip(const ChartRect& rect) = 0;
    virtual void ResetClip() = 0;
    virtual void Lines(const ChartSegment* lines, size_t count, DWORD color, float width = 1) = 0;
    virtual void Rectangles(const ChartRect* rects, size_t count, DWORD color) = 0;
    virtual void Polyline(const ChartPoint* points, size_t count, DWORD color, float width = 1) = 0;
    // Pass one contiguous run. Color stops use plot coordinates, including on partial redraws.
    virtual void Area(const ChartPoint* points, size_t count, float baseline_y,
                      const ChartGradient& gradient) = 0;
    virtual void Dots(const ChartPoint* points, size_t count, DWORD color, float radius) = 0;
};

// Retains a premultiplied surface for just this chart. All calls occur on its UI thread.
class StockChartRenderer {
public:
    StockChartRenderer();
    ~StockChartRenderer();
    StockChartRenderer(const StockChartRenderer&) = delete;
    StockChartRenderer& operator=(const StockChartRenderer&) = delete;

    // Resizing or changing backends may expand the dirty region to the full chart.
    // The drawing callback must be replayable for recovery from a failed Direct2D draw.
    bool Render(ChartBackend backend, int width, int height, const RECT& dirty,
                const std::function<void(ChartCanvas&)>& draw);
    void Blit(IRenderContext* target, const RECT& dest, const RECT& dirtyLocal) const;
    ChartBackend ActualBackend() const;
    ChartRenderTarget ActualTarget() const;
    const std::wstring& AdapterName() const;
    HRESULT HardwareResult() const;
    HRESULT FallbackReason() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ui
