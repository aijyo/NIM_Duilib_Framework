#pragma once

#include "ui_components/chart/stock_chart_data.h"
#include <cmath>
#include <algorithm>
#include <ctime>

namespace stock_example {

inline int64_t Utc(int year, int month, int day, int hour = 0, int minute = 0) {
    tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    return _mkgmtime64(&value);
}

// Deterministic synthetic prices. Each period has a full OHLCV snapshot.
inline ui::StockBar Sample(size_t i, int64_t time) {
    const double x = static_cast<double>(i);
    const double open = 57 + 4.6 * std::sin(x * .0081) + 1.85 * std::cos(x * .093);
    const double close = open + .81 * std::sin(x * 1.619) - .34 * std::cos(x * .71);
    ui::StockBar bar = {time, open, (std::max)(open, close) + .28 + .2 * std::sin(x * .23),
        (std::min)(open, close) - .31 - .16 * std::cos(x * .47), close, 1000 + (i * 853ull) % 12713};
    return bar;
}

inline std::vector<ui::StockBar> Daily(bool yearly) {
    std::vector<ui::StockBar> bars;
    int previousYear = -1;
    size_t sample = 0;
    for (int64_t date = Utc(2000, 1, 3), last = Utc(2026, 12, 2); date <= last; date += 86400) {
        tm parts = {};
        _gmtime64_s(&parts, &date);
        if (parts.tm_wday == 0 || parts.tm_wday == 6) continue;
        const auto bar = Sample(sample++, date);
        if (!yearly || parts.tm_year != previousYear) {
            bars.push_back(bar);
        } else {
            auto& year = bars.back();
            year.high = (std::max)(year.high, bar.high);
            year.low = (std::min)(year.low, bar.low);
            year.close = bar.close;
            year.volume += bar.volume;
        }
        previousYear = parts.tm_year;
    }
    return bars;
}

inline std::vector<ui::StockSession> Sessions() {
    const int64_t midnight = Utc(2026, 12, 2);
    // Exchange clock UTC+8. Sample leaves the remaining afternoon blank.
    return {{midnight + 90 * 60, midnight + 210 * 60}, {midnight + 300 * 60, midnight + 420 * 60}};
}

inline std::vector<ui::StockMinute> Minutes() {
    std::vector<ui::StockMinute> points;
    double turnover = 0;
    uint64_t volume = 0;
    for (const auto& session : Sessions()) {
        for (auto time = session.begin; time <= session.end && points.size() < 196; time += 60) {
            const auto bar = Sample(points.size(), time);
            turnover += bar.close * bar.volume;
            volume += bar.volume;
            points.emplace_back(time, bar.close, turnover / volume, bar.volume, time == session.begin);
        }
    }
    return points;
}

} // namespace stock_example
