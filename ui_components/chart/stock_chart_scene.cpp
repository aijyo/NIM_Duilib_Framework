#include "stdafx.h"
#include "stock_chart_impl.h"
#include "stock_chart_profile.h"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
ChartRect RectF(const UiRect& r) {
    return ChartRect{float(r.left), float(r.top), float(r.right), float(r.bottom)};
}
bool Intersects(const RECT& a, const RECT& b) {
    RECT out;
    return ::IntersectRect(&out, &a, &b) != FALSE;
}
std::wstring PriceText(double value) {
    wchar_t buffer[64];
    swprintf_s(buffer, L"%.2f", value);
    return buffer;
}
template <class Visit> void ExtremesInTimeOrder(const StockBucket& bucket, Visit visit) {
    size_t indices[] = {bucket.first, bucket.lowIndex, bucket.highIndex, bucket.last};
    std::sort(indices, indices + 4);
    for (int i = 0; i < 4; ++i)
        if (!i || indices[i] != indices[i - 1])
            visit(indices[i]);
}
// Curves need both neighbours when they cross a dirty edge. All input vectors are X-ordered.
template <class T> struct Span {
    const T* data;
    size_t size;
};
template <class T, class GetX>
Span<T> InDirty(const std::vector<T>& points, const RECT& dirty, float margin, GetX x,
                bool neighbours = false) {
    if (points.empty() || x(points.back()) < dirty.left - margin || x(points.front()) > dirty.right + margin)
        return Span<T>{nullptr, 0};
    auto first = std::lower_bound(points.begin(), points.end(), dirty.left - margin,
                                  [&](const T& p, float edge) { return x(p) < edge; });
    auto end = std::upper_bound(first, points.end(), dirty.right + margin,
                                [&](float edge, const T& p) { return edge < x(p); });
    if (neighbours && first != points.begin())
        --first;
    if (neighbours && end != points.end())
        ++end;
    return Span<T>{points.data() + (first - points.begin()), size_t(end - first)};
}
// Keep the complete, already pixel-binned stroke when it crosses the clip. Trimming vertices
// changes native join tessellation and may switch the renderer's dense-stroke algorithm.
void DrawRun(ChartCanvas& canvas, const std::vector<ChartPoint>& points, DWORD color) {
    if (points.empty() || points.back().x < canvas.Dirty().left - 2 ||
        points.front().x > canvas.Dirty().right + 2)
        return;
    if (points.size() > 1)
        canvas.Polyline(points.data(), points.size(), color);
    else
        canvas.Dots(points.data(), 1, color, 1.0f);
}
} // namespace

StockChart::Impl::Layout StockChart::Impl::Measure(int width, int height, int dpi) {
    Layout l;
    l.dpi = dpi;
    l.all = UiRect(0, 0, width, height);
    const int margin = (std::min)(Dip(8), width / 12);
    const int right = (std::max)(margin + 1, width - (std::min)(Dip(76), width / 4));
    const int navHeight = (std::min)(Dip(40), height / 6);
    const int navBottom = (std::max)(0, height - Dip(4));
    l.nav = UiRect(margin, (std::max)(0, navBottom - navHeight), right, navBottom);
    const int axisHeight = (std::min)(Dip(23), height / 8);
    l.axis = UiRect(margin, (std::max)(0, int(l.nav.top) - axisHeight - Dip(3)), right, l.nav.top);
    const int top = (std::min)(Dip(26), height / 7);
    const int volumeHeight = (std::max)(0, (int(l.axis.top) - top) / 5);
    l.volume = UiRect(margin, l.axis.top - volumeHeight, right, l.axis.top);
    l.price = UiRect(margin, top, right, (std::max)(top, int(l.volume.top) - Dip(5)));
    return l;
}
void StockChart::Impl::BuildPlot() {
    stock_profile::Scope profile(stock_profile::Stage::BuildPlot);
    size_t start = 0;
    if (!fullPlot && firstDirty != StockChartData::npos) {
        start = data.RefreshBucketsFrom(view, layout.price.GetWidth(), firstDirty, buckets);
    } else
        data.BuildBuckets(view, layout.price.GetWidth(), buckets);
    ++diagnostics.geometryBuilds;
    diagnostics.visibleBuckets = buckets.size();
    const Scale previous = scale;
    if (buckets.empty() || layout.price.IsRectEmpty()) {
        scene = Scene();
        plotPrefix.clear();
        plotCursors.clear();
        minuteAverages.clear();
        scale = Scale();
        return;
    }
    const bool useMinuteAverage = data.IsMinute() && style.showAverage;
    minuteAverages.resize(useMinuteAverage ? buckets.size() : 0);
    plotPrefix.resize(start);
    scale = Scale();
    if (start)
        scale = plotPrefix.back();
    double low = start ? scale.low : buckets.front().low, high = start ? scale.high : buckets.front().high;
    for (size_t k = start; k < buckets.size(); ++k) {
        const StockBucket& b = buckets[k];
        low = (std::min)(low, b.low);
        high = (std::max)(high, b.high);
        scale.maxVolume = (std::max)(scale.maxVolume, b.volume);
        if (useMinuteAverage) {
            data.BuildMinuteAverages(b, minuteAverages[k]);
            for (const StockAveragePoint& sample : minuteAverages[k]) {
                const double value = data.Minute(sample.index).average;
                low = (std::min)(low, value);
                high = (std::max)(high, value);
            }
        }
        scale.low = low;
        scale.high = high;
        plotPrefix.push_back(scale);
    }
    if (data.IsMinute() && previousClose > 0) {
        const double delta = (std::max)(std::fabs(high - previousClose), std::fabs(previousClose - low));
        low = previousClose - delta;
        high = previousClose + delta;
    }
    if (!data.IsMinute()) {
        for (auto& line : averages) {
            BuildStockMovingAverage(data, line.style.period, buckets, line.samples,
                                    fullPlot ? StockChartData::npos : firstDirty);
            for (const auto& v : line.samples) {
                low = (std::min)(low, v.value);
                high = (std::max)(high, v.value);
            }
        }
    }
    const double pad =
        (std::max)((high - low) * 0.045, high == low ? (std::max)(std::fabs(high) * 0.005, 0.01) : 0.0);
    scale.low = low - pad;
    scale.high = high + pad;
    if (!(scale.high > scale.low)) {
        scale.low = low;
        scale.high = std::nextafter(low, (std::numeric_limits<double>::infinity)());
    }
    const UiRect& price = layout.price;
    const auto yp = [&](double v) {
        return float(price.top + (scale.high - v) / (scale.high - scale.low) * (price.GetHeight() - 1));
    };
    const auto xp = [&](size_t i) { return Map(data.Position(i), view, price); };
    const size_t visible = buckets.back().last - buckets.front().first + 1;
    const float pitch = float(price.GetWidth() / (view.end - view.begin));
    const float body = data.IsMinute() ? float((std::max)(1, Dip(2)))
                                       : (std::max)(1.0f, (std::min)(float(Dip(23)), pitch * .68f));
    const bool wantDots =
        style.dots && visible < size_t((std::max)(1, price.GetWidth() / (std::max)(1, Dip(5))));
    if (previous.low != scale.low || previous.high != scale.high || previous.maxVolume != scale.maxVolume ||
        drawDots != wantDots) {
        start = 0;
        fullPlot = true;
    }
    if (!data.IsMinute()) {
        for (auto& line : averages) {
            size_t first = 0;
            if (start && start < buckets.size())
                first =
                    size_t(std::lower_bound(line.samples.begin(), line.samples.end(), buckets[start].first,
                                            [](const StockMaSample& s, size_t i) { return s.index < i; }) -
                           line.samples.begin());
            line.points.resize((std::min)(line.points.size(), first));
            for (size_t i = line.points.size(); i < line.samples.size(); ++i)
                line.points.push_back(ChartPoint{xp(line.samples[i].index), yp(line.samples[i].value)});
        }
    }
    drawDots = wantDots;
    if (start && start >= buckets.size())
        return;
    SceneCursor restore = {};
    if (start)
        restore = plotCursors[start];
    plotCursors.resize(start);
    scene.runs.resize(restore.price.count);
    if (!scene.runs.empty())
        scene.runs.back().price.resize(restore.price.tail);
    scene.meanRuns.resize(restore.mean.count);
    if (!scene.meanRuns.empty())
        scene.meanRuns.back().resize(restore.mean.tail);
    for (int side = 0; side < 2; ++side) {
        scene.wicks[side].resize(restore.candles[side]);
        scene.bodies[side].resize(restore.candles[side]);
        scene.volumes[side].resize(restore.volumes[side]);
    }
    scene.markers.resize(restore.markers);
    const auto cursor = [&]() {
        return SceneCursor{{scene.runs.size(), scene.runs.empty() ? 0 : scene.runs.back().price.size()},
                           {scene.meanRuns.size(), scene.meanRuns.empty() ? 0 : scene.meanRuns.back().size()},
                           {scene.wicks[0].size(), scene.wicks[1].size()},
                           {scene.volumes[0].size(), scene.volumes[1].size()},
                           scene.markers.size()};
    };
    auto marker = std::lower_bound(events.begin(), events.end(), Time(buckets[start].first),
                                   [](const StockChartEvent& e, int64_t time) { return e.time < time; });
    for (size_t k = start; k < buckets.size(); ++k) {
        const StockBucket& b = buckets[k];
        plotCursors.push_back(cursor());
        const float x = (xp(b.first) + xp(b.last)) * .5f;
        double reference = b.open;
        if (data.IsMinute()) {
            if (b.first > 0) reference = data.Minute(b.first - 1).price;
            else if (previousClose > 0) reference = previousClose;
        }
        const int side = b.close >= reference ? 0 : 1;
        if (data.IsMinute()) {
            if (scene.runs.empty() || b.breakBefore)
                scene.runs.emplace_back();
            std::vector<ChartPoint>& run = scene.runs.back().price;
            ExtremesInTimeOrder(b, [&](size_t i) {
                const StockMinute& v = data.Minute(i);
                run.push_back(ChartPoint{xp(i), yp(v.price)});
            });
            if (useMinuteAverage) {
                for (const StockAveragePoint& sample : minuteAverages[k]) {
                    if (sample.breakBefore || scene.meanRuns.empty())
                        scene.meanRuns.emplace_back();
                    scene.meanRuns.back().push_back(
                        ChartPoint{xp(sample.index), yp(data.Minute(sample.index).average)});
                }
            }
        } else {
            const float top = yp((std::max)(b.open, b.close));
            const float bottom = (std::max)(top + 1, yp((std::min)(b.open, b.close)));
            scene.wicks[side].push_back(ChartSegment{{x, yp(b.high)}, {x, yp(b.low)}});
            scene.bodies[side].push_back(ChartRect{x - body / 2, top, x + body / 2, bottom});
        }
        if (b.volume && layout.volume.GetHeight() > 0) {
            const float h =
                (std::max)(1.0f, float(double(b.volume) / scale.maxVolume * layout.volume.GetHeight()));
            scene.volumes[side].push_back(
                ChartRect{x - body / 2, layout.volume.bottom - h, x + body / 2, float(layout.volume.bottom)});
        }
        if (marker != events.end() && marker->time <= Time(b.last)) {
            const auto next =
                std::upper_bound(marker, events.end(), Time(b.last),
                                 [](int64_t time, const StockChartEvent& e) { return time < e.time; });
            // Dense columns display one event point. The crosshair still resolves the original time.
            const StockRange exact = data.TimeRange(marker->time, marker->time);
            if (exact.end > exact.begin) {
                const size_t i = data.LowerBoundPosition(exact.begin);
                if (i >= b.first && i <= b.last)
                    scene.markers.push_back(
                        ChartPoint{xp(i), yp(data.IsMinute() ? data.Minute(i).price : data.Bar(i).high)});
            }
            marker = next;
        }
    }
    plotCursors.push_back(cursor());
}

void StockChart::Impl::BuildOverview() {
    stock_profile::Scope profile(stock_profile::Stage::Overview);
    const UiRect& nav = layout.nav;
    const StockRange domain = data.Domain();
    size_t start = 0;
    if (!fullSurface && navFirstDirty != StockChartData::npos && domain.begin == navDomain.begin &&
        domain.end == navDomain.end)
        start = data.RefreshBucketsFrom(domain, nav.GetWidth(), navFirstDirty, overview);
    else
        data.BuildBuckets(domain, nav.GetWidth(), overview);
    navDomain = domain;
    navDirtyLeft = nav.left;
    ++diagnostics.overviewBuilds;
    diagnostics.overviewBuckets = overview.size();
    if (overview.empty() || nav.IsRectEmpty()) {
        overviewLines.clear();
        navCursors.clear();
        navPrefix.clear();
        return;
    }
    const Scale old = navPrefix.empty() ? Scale() : navPrefix.back();
    navPrefix.resize(start);
    double low = start ? navPrefix.back().low : overview.front().low;
    double high = start ? navPrefix.back().high : overview.front().high;
    for (size_t k = start; k < overview.size(); ++k) {
        const auto& b = overview[k];
        low = (std::min)(low, b.low);
        high = (std::max)(high, b.high);
        Scale range;
        range.low = low;
        range.high = high;
        navPrefix.push_back(range);
    }
    if (old.low != low || old.high != high)
        start = 0;
    if (start && start >= overview.size()) {
        navDirtyLeft = nav.right;
        return;
    }
    RunCursor restore = {0, 0};
    if (start) {
        restore = navCursors[start];
        navDirtyLeft = (std::max)(int(nav.left),
                                  int(Map(data.Position(overview[start - 1].first), domain, nav)) - Dip(3));
    }
    navCursors.resize(start);
    overviewLines.resize(restore.count);
    if (restore.count)
        overviewLines.back().resize(restore.tail);
    const double span = high > low ? high - low : 1;
    const auto point = [&](size_t i, double v) {
        return ChartPoint{Map(data.Position(i), domain, nav),
                          float(nav.bottom - 3 - (v - low) / span * (std::max)(1, nav.GetHeight() - 6))};
    };
    for (size_t k = start; k < overview.size(); ++k) {
        const StockBucket& b = overview[k];
        navCursors.push_back(
            RunCursor{overviewLines.size(), overviewLines.empty() ? 0 : overviewLines.back().size()});
        if (overviewLines.empty() || b.breakBefore)
            overviewLines.emplace_back();
        auto& line = overviewLines.back();
        if (!data.IsMinute() && b.first != b.last) {
            line.push_back(point(b.first, b.open));
            if (b.lowIndex <= b.highIndex) {
                line.push_back(point(b.lowIndex, b.low));
                line.push_back(point(b.highIndex, b.high));
            } else {
                line.push_back(point(b.highIndex, b.high));
                line.push_back(point(b.lowIndex, b.low));
            }
            line.push_back(point(b.last, b.close));
        } else if (data.IsMinute()) {
            ExtremesInTimeOrder(b, [&](size_t i) { line.push_back(point(i, data.Minute(i).price)); });
        } else
            line.push_back(point(b.first, b.close));
    }
    navCursors.push_back(
        RunCursor{overviewLines.size(), overviewLines.empty() ? 0 : overviewLines.back().size()});
}
void StockChart::Impl::DrawScene(ChartCanvas& canvas) const {
    const RECT& dirty = canvas.Dirty();
    const ChartRect clear = {float(dirty.left), float(dirty.top), float(dirty.right), float(dirty.bottom)};
    canvas.Rectangles(&clear, 1, style.background);
    const UiRect& price = layout.price;
    const auto pointX = [](const ChartPoint& p) { return p.x; };
    const auto wickX = [](const ChartSegment& s) { return s.a.x; };
    const auto boxX = [](const ChartRect& b) { return (b.left + b.right) * .5f; };
    const float margin = float(Dip(16));
    if (Intersects(dirty, price)) {
        canvas.Clip(RectF(price));
        ChartSegment grid[7];
        for (int i = 0; i < 4; ++i) {
            const float y = float(price.top + (price.GetHeight() - 1) * i / 3);
            grid[i] = ChartSegment{{float(price.left), y}, {float(price.right), y}};
        }
        for (int i = 1; i <= 3; ++i) {
            const float x = float(price.left + price.GetWidth() * i / 4);
            grid[3 + i] = ChartSegment{{x, float(price.top)}, {x, float(price.bottom)}};
        }
        canvas.Lines(grid, 7, style.grid);
        if (data.IsMinute()) {
            if (previousClose > 0 && scale.high > scale.low) {
                const float y = float(price.top + (scale.high - previousClose) / (scale.high - scale.low) *
                                                      (price.GetHeight() - 1));
                const ChartSegment reference = {{float(price.left), y}, {float(price.right), y}};
                canvas.Lines(&reference, 1, style.navigator);
            }
            const ChartGradient gradient = {style.areaTop, style.areaBottom, float(price.top),
                                            float(price.bottom)};
            for (const auto& run : scene.runs) {
                const auto& p = run.price;
                const auto slice = InDirty(p, dirty, margin, pointX, true);
                if (!slice.size)
                    continue;
                if (p.size() > 1 && style.connectPrices) {
                    if (style.gradient)
                        canvas.Area(p.data(), p.size(), float(price.bottom), gradient);
                    canvas.Polyline(p.data(), p.size(), style.line, float((std::max)(1, Dip(2))));
                }
                if (p.size() == 1 || drawDots || !style.connectPrices)
                    canvas.Dots(slice.data, slice.size, style.line, float((std::max)(1, Dip(2))));
            }
            for (const auto& p : scene.meanRuns)
                DrawRun(canvas, p, style.average);
        } else {
            for (int side = 0; side < 2; ++side) {
                const DWORD color = side ? style.fall : style.rise;
                const auto w = InDirty(scene.wicks[side], dirty, margin, wickX);
                const auto b = InDirty(scene.bodies[side], dirty, margin, boxX);
                if (w.size)
                    canvas.Lines(w.data, w.size, color);
                if (b.size)
                    canvas.Rectangles(b.data, b.size, color);
            }
            for (const auto& line : averages)
                DrawRun(canvas, line.points, line.style.color);
        }
        const auto markers = InDirty(scene.markers, dirty, margin, pointX);
        if (markers.size)
            canvas.Dots(markers.data, markers.size, style.marker, float((std::max)(2, Dip(3))));
        canvas.ResetClip();
    }
    if (Intersects(dirty, layout.volume)) {
        canvas.Clip(RectF(layout.volume));
        for (int side = 0; side < 2; ++side) {
            const auto bars = InDirty(scene.volumes[side], dirty, margin, boxX);
            if (bars.size)
                canvas.Rectangles(bars.data, bars.size, side ? style.fall : style.rise);
        }
        canvas.ResetClip();
    }
    if (Intersects(dirty, layout.nav)) {
        canvas.Clip(RectF(layout.nav));
        for (const auto& l : overviewLines)
            DrawRun(canvas, l, style.navigator);
        canvas.ResetClip();
    }
}

bool StockChart::Impl::UpdateSurface(const UiRect& dest) {
    const int w = dest.GetWidth(), h = dest.GetHeight(), dpi = DpiManager::GetInstance()->GetScale();
    if (layout.all.GetWidth() != w || layout.all.GetHeight() != h || layout.dpi != dpi) {
        if (incrementalPaintRequested)
            requestFullAfterPaint = true;
        layout = Measure(w, h, dpi);
        ResetSurface();
    }
    if (!plotDirty && !navDirty && !fullSurface)
        return true;
    const Scale before = scale;
    if (plotDirty)
        BuildPlot();
    if (navDirty)
        BuildOverview();
    if (incrementalPaintRequested && (fullPlot || (navDirty && navDirtyLeft <= layout.nav.left)))
        requestFullAfterPaint = true;
    const auto paint = [&](const RECT& dirty) {
        if (::IsRectEmpty(&dirty))
            return true;
        return renderer.Render(requested, w, h, dirty, [&](ChartCanvas& canvas) {
            if (incrementalPaintRequested && !::EqualRect(&canvas.Dirty(), &dirty))
                requestFullAfterPaint = true;
            DrawScene(canvas);
        });
    };
    // A fixed trading-session axis can extend hours past the latest tick. Its unused
    // background and grid already live in the surface. Keep the antialias fringe.
    const auto clipFuture = [&](UiRect& dirty, const UiRect& band, StockRange range) {
        if (data.IsMinute() && !data.Sessions().empty() && data.Size()) {
            const double last = data.Position(data.Size() - 1);
            if (last >= range.begin && last < range.end)
                dirty.right = (std::min)(dirty.right,
                    LONG(std::ceil(Map(last, range, band))) + Dip(16));
        }
    };
    if (fullSurface) {
        if (!paint(layout.all))
            return false;
        ++diagnostics.plotRenders;
    } else {
        if (plotDirty) {
            UiRect dirty(layout.price.left, layout.price.top, layout.price.right, layout.volume.bottom);
            if (!fullPlot && firstDirty < data.Size() && before.low == scale.low &&
                before.high == scale.high && before.maxVolume == scale.maxVolume) {
                // Include the previous pixel bucket for the joining segment and for candle
                // width/antialiasing.
                auto it = std::lower_bound(buckets.begin(), buckets.end(), firstDirty,
                                           [](const StockBucket& b, size_t index) { return b.last < index; });
                if (it != buckets.end()) {
                    if (it != buckets.begin())
                        --it;
                    const int x =
                        static_cast<int>(std::floor(Map(data.Position(it->first), view, layout.price)));
                    dirty.left = (std::max)(dirty.left, LONG(x - Dip(16)));
                    clipFuture(dirty, layout.price, view);
                }
            }
            if (!paint(dirty))
                return false;
            ++diagnostics.plotRenders;
            if (dirty.left > layout.price.left)
                ++diagnostics.partialRenders;
        }
        if (navDirty) {
            UiRect dirty = layout.nav;
            dirty.left = navDirtyLeft;
            if (dirty.left > layout.nav.left)
                clipFuture(dirty, layout.nav, navDomain);
            if (!paint(dirty))
                return false;
        }
    }
    fullSurface = fullPlot = plotDirty = navDirty = false;
    incrementalPaintRequested = false;
    firstDirty = navFirstDirty = StockChartData::npos;
    return true;
}
UiRect StockChart::Impl::Selection() const {
    const StockRange domain = data.Domain();
    UiRect r = layout.nav;
    r.left = static_cast<LONG>(std::floor(Map(view.begin, domain, layout.nav)));
    r.right = static_cast<LONG>(std::ceil(Map(view.end, domain, layout.nav)));
    return r;
}
UiRect StockChart::Impl::QuoteRect(bool inspecting) const {
    // The latest quote has a bounded readout. A hovered aggregate can use the entire row.
    const int right = inspecting ? int(layout.all.right)
                                 : (std::min)(int(layout.all.right),
                                              int(layout.price.left) + Dip(data.IsMinute() ? 480 : 740));
    return UiRect(layout.price.left, 0, right, layout.price.top);
}
bool StockChart::Impl::TailDamage(size_t changed, UiRect& damage) const {
    const StockRange domain = data.Domain();
    if (fullPlot || fullSurface || hover || firstDirty == StockChartData::npos ||
        (!data.IsMinute() && !averages.empty()) ||
        domain.begin != navDomain.begin || domain.end != navDomain.end || changed + 1 != data.Size() ||
        buckets.size() < 2 || overview.size() < 2 || firstDirty < buckets.back().first ||
        navFirstDirty < overview.back().first || layout.dpi != int(DpiManager::GetInstance()->GetScale()))
        return false;
    // Compare the changed suffix to the cached extrema of the untouched prefix. If either axis
    // could move, request a full window repaint before the next WM_PAINT.
    const auto boundsUnchanged = [&](StockRange range, const UiRect& rect,
                                     const std::vector<StockBucket>& before, const std::vector<Scale>& prefix,
                                     size_t dirty, bool main) {
        if (prefix.size() != before.size() || before.empty())
            return false;
        const double x = data.Position(dirty);
        if (x >= range.end)
            return true;
        const int column = int(std::floor((x - range.begin) / (range.end - range.begin) * rect.GetWidth()));
        auto from = std::lower_bound(before.begin(), before.end(), column,
                                     [](const StockBucket& b, int c) { return b.column < c; });
        if (from == before.begin())
            return false;
        Scale next = prefix[size_t(from - before.begin()) - 1];
        std::vector<StockBucket> suffix;
        data.RefreshBucketsFrom(range, rect.GetWidth(), dirty, suffix);
        std::vector<StockAveragePoint> mean;
        for (const auto& b : suffix) {
            next.low = (std::min)(next.low, b.low);
            next.high = (std::max)(next.high, b.high);
            next.maxVolume = (std::max)(next.maxVolume, b.volume);
            if (main && data.IsMinute() && style.showAverage) {
                data.BuildMinuteAverages(b, mean);
                for (const auto& m : mean) {
                    const double value = data.Minute(m.index).average;
                    next.low = (std::min)(next.low, value);
                    next.high = (std::max)(next.high, value);
                }
            }
        }
        const Scale& old = prefix.back();
        return next.low == old.low && next.high == old.high && (!main || next.maxVolume == old.maxVolume);
    };
    if (!boundsUnchanged(view, layout.price, buckets, plotPrefix, firstDirty, true) ||
        !boundsUnchanged(domain, layout.nav, overview, navPrefix, navFirstDirty, false))
        return false;
    const auto strip = [&](const UiRect& band, StockRange range, const std::vector<StockBucket>& before,
                           size_t dirty) {
        // Include the old final segment, the new final point and the widest candle/grip fringes.
        const size_t previous = (std::min)(dirty, before[before.size() - 2].first);
        const int left = int(std::floor(Map(data.Position(previous), range, band))) - Dip(16);
        const int right = int(std::ceil(Map(data.Position(data.Size() - 1), range, band))) + Dip(16);
        return UiRect((std::max)(left, int(band.left)), band.top, (std::min)(right, int(band.right)),
                      band.bottom);
    };
    damage = strip(layout.nav, domain, overview, navFirstDirty);
    if (data.Position(firstDirty) < view.end) {
        UiRect plot = layout.price;
        plot.bottom = layout.volume.bottom;
        damage.Union(strip(plot, view, buckets, firstDirty));
        damage.Union(QuoteRect(false));
    }
    return !damage.IsRectEmpty();
}
void StockChart::Impl::DrawOverlay(IRenderContext* target, const UiRect& dest) const {
    stock_profile::Scope profile(stock_profile::Stage::Overlay);
    const auto screen = [&](UiRect r) {
        r.Offset(dest.left, dest.top);
        return r;
    };
    const auto text = [&](UiRect r, const std::wstring& value, UINT flags) {
        if (!r.IsRectEmpty())
            target->DrawText(screen(r), value, style.text, font,
                             flags | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    };
    if (!data.Size()) {
        text(layout.all, L"No data", DT_CENTER);
        return;
    }
    const UiRect& p = layout.price;
    const int lineHeight = (std::max)(1, Dip(18));
    for (int i = 0; i < 4 && !buckets.empty(); ++i) {
        const int y = p.top + (p.GetHeight() - 1) * i / 3;
        const double value = scale.high - (scale.high - scale.low) * i / 3;
        text(UiRect(p.right + Dip(4), y - lineHeight / 2, layout.all.right, y + lineHeight / 2),
             PriceText(value), DT_LEFT);
        if (data.IsMinute() && previousClose > 0 && p.GetHeight() > lineHeight * 7) {
            const double change = (value / previousClose - 1) * 100;
            text(UiRect(p.right + Dip(4), y + lineHeight / 2, layout.all.right, y + lineHeight * 3 / 2),
                 (change > 0 ? L"+" : L"") + PriceText(change) + L"%", DT_LEFT);
        }
    }
    if (!buckets.empty()) {
        const size_t first = buckets.front().first, last = buckets.back().last;
        const UiRect axis = layout.axis;
        const int middle = (axis.left + axis.right) / 2;
        int64_t from = Time(first), until = Time(last);
        if (data.IsMinute() && !data.Sessions().empty()) {
            data.TimeAtPosition(view.begin, from);
            data.TimeAtPosition(std::nextafter(view.end, view.begin), until);
            int lastLabel = axis.left + Dip(75);
            // Only inspect the sessions in view. Keep the endpoint labels clear.
            auto it =
                std::upper_bound(data.Sessions().begin(), data.Sessions().end(), from,
                                 [](int64_t t, const StockSession& session) { return t < session.begin; });
            for (; it != data.Sessions().end() && it->begin <= until; ++it) {
                const size_t i = size_t(it - data.Sessions().begin());
                const int x = int(Map(data.SessionRange(i).begin, view, axis));
                if (x - Dip(44) < lastLabel || x + Dip(44) > axis.right - Dip(68))
                    continue;
                const std::wstring stamp =
                    FormatTime(data.Sessions()[i - 1].end, false) + L" / " + FormatTime(it->begin, false);
                text(UiRect(x - Dip(52), axis.top, x + Dip(52), axis.bottom), stamp, DT_CENTER);
                lastLabel = x + Dip(56);
            }
        }
        text(UiRect(axis.left, axis.top, middle, axis.bottom), FormatTime(from, false), DT_LEFT);
        if (from != until)
            text(UiRect(middle, axis.top, axis.right, axis.bottom), FormatTime(until, false), DT_RIGHT);
        if (layout.volume.GetHeight() >= lineHeight) {
            text(UiRect(p.right + Dip(4), layout.volume.top, layout.all.right, layout.volume.bottom), L"VOL",
                 DT_LEFT);
        }
    }
    const UiRect sel = Selection();
    if (!sel.IsRectEmpty()) {
        target->DrawColor(screen(sel), style.selection);
        const int grip = (std::max)(2, Dip(3));
        for (int x : {int(sel.left), int(sel.right) - grip})
            target->DrawColor(screen(UiRect(x, sel.top, x + grip, sel.bottom)), style.line);
    }
    if (!p.GetWidth() || buckets.empty())
        return;
    size_t chosen = buckets.back().last;
    bool inspecting = hover && drag == None;
    if (inspecting) {
        const double position =
            view.begin + double(pointer.x - p.left) / p.GetWidth() * (view.end - view.begin);
        const size_t hit = data.Hit(position);
        inspecting =
            hit != StockChartData::npos && hit >= buckets.front().first && hit <= buckets.back().last;
        if (inspecting)
            chosen = hit;
    }
    if (inspecting) {
        const int x = int(Map(data.Position(chosen), view, p));
        target->DrawColor(screen(UiRect(x, p.top, x + 1, layout.volume.bottom)), style.crosshair);
        const UiRect& region = pointer.y >= layout.volume.top ? layout.volume : p;
        target->DrawColor(screen(UiRect(region.left, pointer.y, region.right, pointer.y + 1)),
                          style.crosshair);
    }
    std::wstring info = FormatTime(Time(chosen), true);
    if (data.IsMinute()) {
        const auto& v = data.Minute(chosen);
        info += L"    P " + PriceText(v.price);
        if (std::isfinite(v.average) && style.showAverage)
            info += L"    AVG " + PriceText(v.average);
        info += L"    VOL " + std::to_wstring(v.volume);
    } else {
        const auto& b = data.Bar(chosen);
        const auto bin = std::lower_bound(buckets.begin(), buckets.end(), chosen,
                                          [](const StockBucket& v, size_t index) { return v.last < index; });
        if (inspecting && bin != buckets.end() && bin->first != bin->last) {
            info += L"    C " + PriceText(b.close) + L"   |   " + FormatTime(Time(bin->first), false) +
                    L" - " + FormatTime(Time(bin->last), false) + L"    O " + PriceText(bin->open) +
                    L"    H " + PriceText(bin->high) + L"    L " + PriceText(bin->low) + L"    C " +
                    PriceText(bin->close) + L"    VOL " + std::to_wstring(bin->volume);
        } else {
            info += L"    O " + PriceText(b.open) + L"    H " + PriceText(b.high) + L"    L " +
                    PriceText(b.low) + L"    C " + PriceText(b.close) + L"    VOL " +
                    std::to_wstring(b.volume);
        }
        for (const auto& line : averages) {
            double value = 0;
            if (StockMovingAverageAt(data, line.style.period, chosen, value))
                info += L"    MA" + std::to_wstring(line.style.period) + L" " + PriceText(value);
        }
    }
    auto event = std::lower_bound(events.begin(), events.end(), Time(chosen),
                                  [](const StockChartEvent& e, int64_t value) { return e.time < value; });
    if (event != events.end() && event->time == Time(chosen))
        info += L"    " + event->label;
    text(QuoteRect(inspecting), info, DT_LEFT);
}
} // namespace ui
