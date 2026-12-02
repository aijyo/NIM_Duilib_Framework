#pragma once

#include "stock_chart_data.h"
#include <algorithm>
#include <cmath>

namespace ui {

struct StockMaSample {
    std::size_t index;
    double value;
};

// The period is counted in source bars, including the bar at index. This is
// independent of zoom, viewport, and calendar gaps in the supplied OHLCV series.
inline bool StockMovingAverageAt(const StockChartData& data, std::size_t period,
                                 std::size_t index, double& value) {
    if (!period || data.IsMinute() || index >= data.Size() || index < period - 1) {
        value = (std::numeric_limits<double>::quiet_NaN)();
        return false;
    }
    value = data.CloseMean(index - (period - 1), index + 1);
    return std::isfinite(value);
}

// Retain the first and last valid SMA in every occupied screen column, with
// at most two vertices per candle bucket. Each value uses original closes,
// including those before the viewport. Individual hover values use the API above.
// Pass firstDirty only when the viewport, width and period match the previous call.
inline void BuildStockMovingAverage(const StockChartData& data, std::size_t period,
                                    const std::vector<StockBucket>& buckets,
                                    std::vector<StockMaSample>& out,
                                    std::size_t firstDirty = StockChartData::npos) {
    if (data.IsMinute() || !period || period > data.Size() || buckets.empty()) {
        out.clear();
        return;
    }
    auto bucket = buckets.begin();
    if (firstDirty != StockChartData::npos && !out.empty()) {
        bucket = std::lower_bound(bucket, buckets.end(), firstDirty,
            [](const StockBucket& b, std::size_t i) { return b.last < i; });
        if (bucket == buckets.end()) return;
        const auto keep = std::lower_bound(out.begin(), out.end(), bucket->first,
            [](const StockMaSample& p, std::size_t i) { return p.index < i; });
        out.erase(keep, out.end());
    } else {
        out.clear();
    }
    for (; bucket != buckets.end(); ++bucket) {
        const std::size_t first = (std::max)(bucket->first, period - 1);
        if (first > bucket->last) continue;
        double value;
        if (StockMovingAverageAt(data, period, first, value)) out.push_back({first, value});
        if (first != bucket->last && StockMovingAverageAt(data, period, bucket->last, value))
            out.push_back({bucket->last, value});
    }
}

}  // namespace ui
