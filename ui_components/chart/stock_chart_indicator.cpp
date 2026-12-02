#include "stdafx.h"
#include "stock_chart_impl.h"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
const size_t blockSize = 64;

void Include(const std::vector<StockIndicatorPoint> &pts, size_t i, size_t &lo, size_t &hi) {
    if (pts[i].value < pts[lo].value)
        lo = i;
    if (pts[i].value > pts[hi].value)
        hi = i;
}
} // namespace

bool StockChart::SetIndicatorSeries(std::vector<StockIndicatorSeries> series) {
    if (series.empty() && impl_->indicators.empty())
        return true;
    std::vector<Impl::Indicator> prepared;
    bool secondary = false;
    for (auto &input : series) {
        Impl::Indicator line;
        line.series = std::move(input);
        const auto &pts = line.series.points;
        size_t source = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
            if ((i && pts[i - 1].time >= pts[i].time) || std::isinf(pts[i].value))
                return false;
            while (source < impl_->data.Size() && impl_->Time(source) < pts[i].time)
                ++source;
            if (source == impl_->data.Size() || impl_->Time(source) != pts[i].time)
                return false;
            if (std::isnan(pts[i].value))
                continue;
            if (line.runs.empty() || pts[i].breakBefore || line.runs.back().second != i ||
                (source && i && impl_->Time(source - 1) != pts[i - 1].time))
                line.runs.emplace_back(i, i + 1);
            else
                line.runs.back().second = i + 1;
        }
        for (size_t start = 0; start < pts.size(); start += blockSize) {
            size_t lo = start, hi = start;
            for (size_t i = start + 1; i < (std::min)(start + blockSize, pts.size()); ++i)
                Include(pts, i, lo, hi);
            line.blockExtremes.emplace_back(lo, hi);
        }
        secondary = secondary || line.series.secondary;
        prepared.push_back(std::move(line));
    }
    impl_->indicators.swap(prepared);
    if (impl_->secondaryPanel != secondary)
        impl_->ResetSurface();
    else
        impl_->DirtyView();
    impl_->secondaryPanel = secondary;
    Invalidate();
    return true;
}
bool StockChart::GetIndicatorValueAt(const std::wstring& name, int64_t time, double& value) const {
    for (const auto& indicator : impl_->indicators) {
        const auto& series = indicator.series;
        if (series.name != name) continue;
        const auto at = std::lower_bound(series.points.begin(), series.points.end(), time,
            [](const StockIndicatorPoint& p, int64_t t) { return p.time < t; });
        if (at == series.points.end() || at->time != time || !std::isfinite(at->value)) return false;
        value = at->value;
        return true;
    }
    return false;
}

void StockChart::Impl::BuildIndicators(double &low, double &high) {
    secondaryLow = (std::numeric_limits<double>::infinity)();
    secondaryHigh = -secondaryLow;
    for (auto &line : indicators) {
        line.sampled.clear();
        const auto &pts = line.series.points;
        size_t previous = StockChartData::npos;
        size_t currentRun = 0;
        for (const auto &bucket : buckets) {
            const auto at =
                std::lower_bound(pts.begin(), pts.end(), Time(bucket.first),
                                 [](const StockIndicatorPoint &p, int64_t t) { return p.time < t; });
            const auto after =
                std::upper_bound(at, pts.end(), Time(bucket.last),
                                 [](int64_t t, const StockIndicatorPoint &p) { return t < p.time; });
            const size_t from = size_t(at - pts.begin()), to = size_t(after - pts.begin());
            if (bucket.breakBefore)
                previous = StockChartData::npos;
            while (currentRun < line.runs.size() && line.runs[currentRun].second <= from)
                ++currentRun;
            for (size_t r = currentRun; r < line.runs.size() && line.runs[r].first < to; ++r) {
                const size_t begin = (std::max)(from, line.runs[r].first);
                const size_t end = (std::min)(to, line.runs[r].second);
                if (begin >= end)
                    continue;
                if (r != previous)
                    line.sampled.emplace_back();
                previous = r;
                size_t lo = begin, hi = begin;
                for (size_t i = begin; i < end;) {
                    if (i % blockSize == 0 && end - i >= blockSize) {
                        const auto &ext = line.blockExtremes[i / blockSize];
                        Include(pts, ext.first, lo, hi);
                        Include(pts, ext.second, lo, hi);
                        i += blockSize;
                    } else
                        Include(pts, i++, lo, hi);
                }
                double &yMin = line.series.secondary ? secondaryLow : low;
                double &yMax = line.series.secondary ? secondaryHigh : high;
                yMin = (std::min)(yMin, pts[lo].value);
                yMax = (std::max)(yMax, pts[hi].value);
                if (line.series.histogram) {
                    yMin = (std::min)(yMin, 0.0);
                    yMax = (std::max)(yMax, 0.0);
                }
                size_t indices[] = {begin, (std::min)(lo, hi), (std::max)(lo, hi), end - 1};
                auto &sampled = line.sampled.back();
                sampled.insert(sampled.end(), indices, std::unique(indices, indices + 4));
            }
        }
    }
    hasSecondaryValues = std::isfinite(secondaryLow);
    if (!hasSecondaryValues) {
        secondaryLow = 0;
        secondaryHigh = 1;
    }
    const double pad = secondaryHigh == secondaryLow
        ? (std::max)(std::fabs(secondaryHigh) * .01, .01)
        : (secondaryHigh - secondaryLow) * .05;
    secondaryLow -= pad;
    secondaryHigh += pad;
}

void StockChart::Impl::MapIndicators() {
    for (auto &line : indicators) {
        const bool secondary = line.series.secondary;
        const auto &rect = secondary ? layout.secondary : layout.price;
        const double lo = secondary ? secondaryLow : scale.low;
        const double hi = secondary ? secondaryHigh : scale.high;
        const auto y = [&](double v) {
            return float(rect.top + (hi - v) / (hi - lo) * (rect.GetHeight() - 1));
        };
        line.lines.clear();
        line.columns.clear();
        for (const auto &run : line.sampled) {
            if (!line.series.histogram)
                line.lines.emplace_back();
            for (size_t i : run) {
                const auto &point = line.series.points[i];
                const StockRange exact = data.TimeRange(point.time, point.time);
                if (exact.end <= exact.begin)
                    continue;
                const size_t index = data.LowerBoundPosition(exact.begin);
                ChartPoint p = {Map(data.Position(index), view, rect), y(point.value)};
                if (line.series.histogram) {
                    if (point.value != 0) {
                        const float half = ColumnWidth(index, rect) / 2;
                        const float base = y(0);
                        const float top = (std::min)(p.y, base);
                        line.columns.push_back({p.x - half, top, p.x + half,
                            (std::max)(top + 1.f, (std::max)(p.y, base))});
                    }
                } else
                    line.lines.back().push_back(p);
            }
        }
    }
}

void StockChart::Impl::DrawIndicators(ChartCanvas &canvas, bool secondary) const {
    // Histogram fills sit behind every line, independent of the caller's series order.
    for (const auto& line : indicators)
        if (line.series.secondary == secondary && !line.columns.empty())
            canvas.Rectangles(line.columns.data(), line.columns.size(), line.series.color);
    for (const auto &line : indicators) {
        if (line.series.secondary != secondary)
            continue;
        for (const auto &run : line.lines) {
            if (run.size() == 1)
                canvas.Dots(run.data(), 1, line.series.color, 1);
            else if (!run.empty())
                canvas.Polyline(run.data(), run.size(), line.series.color);
        }
    }
}
} // namespace ui
