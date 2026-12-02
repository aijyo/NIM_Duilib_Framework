#include "stdafx.h"
#include "stock_chart_data.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ui {
namespace {
const std::size_t kLeafSize = 32;
const std::size_t kFanout = 8;

bool Valid(const StockBar& bar) {
    return std::isfinite(bar.open) && std::isfinite(bar.low) &&
           std::isfinite(bar.high) && std::isfinite(bar.close) &&
           bar.low <= (std::min)(bar.open, bar.close) &&
           bar.high >= (std::max)(bar.open, bar.close);
}

bool Valid(const StockMinute& minute) {
    return std::isfinite(minute.price) &&
           (std::isfinite(minute.average) || std::isnan(minute.average));
}

template<class T>
bool ValidSeries(const std::vector<T>& data) {
    for (std::size_t i = 0; i < data.size(); ++i) {
        if (!Valid(data[i]) || (i && data[i - 1].time >= data[i].time))
            return false;
    }
    return true;
}

std::size_t FindSession(const std::vector<StockSession>& sessions, std::int64_t time) {
    const auto it = std::lower_bound(sessions.begin(), sessions.end(), time,
        [](const StockSession& s, std::int64_t t) { return s.end < t; });
    return it != sessions.end() && it->begin <= time
        ? static_cast<std::size_t>(it - sessions.begin()) : StockChartData::npos;
}

double ColumnBoundary(StockRange range, int width, int column) {
    return range.begin + (range.end - range.begin) * (static_cast<double>(column) / width);
}

int ColumnAt(StockRange range, int width, double x) {
    const double offset = (x - range.begin) / (range.end - range.begin) * width;
    int column = (std::min)(width - 1, (std::max)(0, static_cast<int>(offset)));
    // Assign bins and end them with the same boundary calculation, including ties.
    if (column > 0 && x < ColumnBoundary(range, width, column)) --column;
    while (column < width - 1 && x >= ColumnBoundary(range, width, column + 1)) ++column;
    return column;
}

bool ValidWindow(StockRange range, int width) {
    return width > 0 && range.end > range.begin && std::isfinite(range.end - range.begin);
}

// Weighted means stay finite even for several closes near DBL_MAX. Taking the
// difference only for same-sign values also avoids overflow at opposite extremes.
double CombineMeans(double a, std::size_t countA, double b, std::size_t countB) {
    if (!countA || a == b) return b;
    const double weight = static_cast<double>(countB) / static_cast<double>(countA + countB);
    if ((a < 0.0) == (b < 0.0)) return a + (b - a) * weight;
    return a * (1.0 - weight) + b * weight;
}
} // namespace

const std::size_t StockChartData::npos;

bool StockChartData::SetBars(std::vector<StockBar> bars) {
    if (!ValidSeries(bars)) return false;
    bars_.swap(bars);
    std::vector<StockMinute>().swap(minutes_);
    minuteMode_ = false;
    std::vector<std::size_t>().swap(breaks_);
    std::vector<IndexRange>().swap(averageRuns_);
    averageLevels_.clear();
    levels_.clear();
    RefreshIndex(0, Size());
    return true;
}

bool StockChartData::SetMinutes(std::vector<StockMinute> minutes) {
    if (!ValidSeries(minutes)) return false;
    if (!sessions_.empty()) {
        for (const StockMinute& sample : minutes)
            if (SessionAt(sample.time) == npos) return false;
    }
    minutes_.swap(minutes);
    std::vector<StockBar>().swap(bars_);
    minuteMode_ = true;
    RefreshBreaks(0);
    RefreshAverageRuns(0);
    levels_.clear();
    averageLevels_.clear();
    RefreshIndex(0, Size());
    return true;
}

bool StockChartData::SetSessions(std::vector<StockSession> sessions) {
    std::vector<double> offsets(1, 0.0);
    for (std::size_t i = 0; i < sessions.size(); ++i) {
        const StockSession& s = sessions[i];
        if (s.end < s.begin || (i && sessions[i - 1].end >= s.begin)) return false;
        // Trading coordinates use half-second centers. Beyond 2^52 seconds a double
        // cannot uniquely represent all centers and edges. Subtract before converting.
        const std::uint64_t duration = static_cast<std::uint64_t>(s.end) - static_cast<std::uint64_t>(s.begin);
        const std::uint64_t limit = std::uint64_t(1) << 52;
        if (duration >= limit - static_cast<std::uint64_t>(offsets.back())) return false;
        const double span = static_cast<double>(duration + 1);
        offsets.push_back(offsets.back() + span);
    }
    if (!sessions.empty()) {
        for (const StockMinute& sample : minutes_)
            if (FindSession(sessions, sample.time) == npos) return false;
    }
    sessions_.swap(sessions);
    sessionOffsets_.swap(offsets);
    RefreshBreaks(0);
    return true;
}

std::size_t StockChartData::SessionAt(std::int64_t time) const {
    return FindSession(sessions_, time);
}

void StockChartData::RefreshBreaks(std::size_t first) {
    breaks_.erase(std::lower_bound(breaks_.begin(), breaks_.end(), first), breaks_.end());
    if (!minuteMode_ || first >= Size()) return;
    std::size_t session = first && FixedAxis() ? SessionAt(Time(first - 1)) : npos;
    for (std::size_t i = first; i < minutes_.size(); ++i) {
        std::size_t current = FixedAxis() ? SessionAt(minutes_[i].time) : npos;
        if (!i || minutes_[i].breakBefore || session != current)
            breaks_.push_back(i);
        session = current;
    }
}

void StockChartData::RefreshAverageRuns(std::size_t first) {
    const auto discard = std::lower_bound(averageRuns_.begin(), averageRuns_.end(), first,
        [](const IndexRange& run, std::size_t i) { return run.begin < i; });
    averageRuns_.erase(discard, averageRuns_.end());
    if (!averageRuns_.empty() && averageRuns_.back().end > first)
        averageRuns_.back().end = first;
    for (std::size_t i = first; i < minutes_.size(); ++i) {
        if (!std::isfinite(minutes_[i].average)) continue;
        if (!averageRuns_.empty() && averageRuns_.back().end == i) ++averageRuns_.back().end;
        else averageRuns_.push_back({ i, i + 1 });
    }
}

std::size_t StockChartData::BoundTime(std::int64_t time, bool inclusiveUpper) const {
    std::size_t first = 0, end = Size();
    while (first < end) {
        const std::size_t mid = first + (end - first) / 2;
        const std::int64_t at = Time(mid);
        if (at < time || (inclusiveUpper && at == time)) first = mid + 1;
        else end = mid;
    }
    return first;
}

bool StockChartData::UpsertBar(const StockBar& bar) {
    if (minuteMode_ || !Valid(bar)) return false;
    std::size_t i = bars_.empty() || bars_.back().time < bar.time ? Size() : BoundTime(bar.time, false);
    if (i < Size() && bars_[i].time == bar.time) {
        bars_[i] = bar;
        RefreshIndex(i, i + 1);
    } else {
        bars_.insert(bars_.begin() + i, bar);
        RefreshIndex(i, Size());
    }
    return true;
}

bool StockChartData::UpsertMinute(const StockMinute& minute) {
    if (!minuteMode_ || !Valid(minute) || (FixedAxis() && SessionAt(minute.time) == npos))
        return false;
    std::size_t i = minutes_.empty() || minutes_.back().time < minute.time ? Size() : BoundTime(minute.time, false);
    if (i < Size() && minutes_[i].time == minute.time) {
        bool changedBreak = minutes_[i].breakBefore != minute.breakBefore;
        bool changedAverageGap = std::isfinite(minutes_[i].average) != std::isfinite(minute.average);
        minutes_[i] = minute;
        if (changedAverageGap) RefreshAverageRuns(i);
        if (changedBreak) {
            auto pos = std::lower_bound(breaks_.begin(), breaks_.end(), i);
            bool needsBreak = !i || minute.breakBefore ||
                (FixedAxis() && SessionAt(Time(i - 1)) != SessionAt(minute.time));
            if (needsBreak && (pos == breaks_.end() || *pos != i)) breaks_.insert(pos, i);
            else if (!needsBreak && pos != breaks_.end() && *pos == i) breaks_.erase(pos);
        }
        RefreshIndex(i, i + 1);
    } else {
        minutes_.insert(minutes_.begin() + i, minute);
        RefreshBreaks(i);
        RefreshAverageRuns(i);
        RefreshIndex(i, Size());
    }
    return true;
}

StockChartData::Summary StockChartData::Sample(std::size_t i) const {
    return { i, i, minuteMode_ ? minutes_[i].volume : bars_[i].volume,
             minuteMode_ ? 0.0 : bars_[i].close };
}

StockChartData::AverageExtremes StockChartData::AverageAt(std::size_t i) const {
    if (std::isfinite(minutes_[i].average)) return { i, i };
    return { npos, npos };
}

void StockChartData::MergeAverages(AverageExtremes& into, const AverageExtremes& part) const {
    if (part.low == npos) return;
    if (into.low == npos) {
        into = part;
        return;
    }
    if (minutes_[part.low].average < minutes_[into.low].average) into.low = part.low;
    if (minutes_[part.high].average > minutes_[into.high].average) into.high = part.high;
}

void StockChartData::Merge(Summary& into, const Summary& part) const {
    if (Low(part.low) < Low(into.low)) into.low = part.low;
    if (High(part.high) > High(into.high)) into.high = part.high;
    const std::uint64_t maxVolume = (std::numeric_limits<std::uint64_t>::max)();
    into.volume += (std::min)(part.volume, maxVolume - into.volume);
}

// Each leaf summarizes 32 records. Higher levels summarize eight contiguous children.
// A final-bar replacement touches just one node on each level.
void StockChartData::RefreshIndex(std::size_t first, std::size_t end) {
    const bool haveAverages = !averageRuns_.empty();
    if (!haveAverages) averageLevels_.clear();
    if (!Size()) {
        levels_.clear();
        strides_.clear();
        return;
    }
    std::size_t count = Size(), fanout = kLeafSize, stride = kLeafSize;
    for (std::size_t level = 0; ; ++level) {
        const std::size_t nodeCount = 1 + (count - 1) / fanout;
        if (level == levels_.size()) levels_.emplace_back();
        if (level == strides_.size()) strides_.push_back(stride);
        auto& nodes = levels_[level];
        nodes.resize(nodeCount);
        if (haveAverages) {
            if (level == averageLevels_.size()) averageLevels_.emplace_back();
            averageLevels_[level].resize(nodeCount, AverageExtremes{ npos, npos });
        }
        first /= fanout;
        end = 1 + (end - 1) / fanout;
        // If a new root appeared when appending, its first node must include prior children.
        for (std::size_t j = first; j < end; ++j) {
            const std::size_t base = j * fanout;
            const std::size_t limit = (std::min)(base + fanout, count);
            Summary s = level ? levels_[level - 1][base] : Sample(base);
            const std::size_t childSize = level ? strides_[level - 1] : 1;
            for (std::size_t i = base + 1; i < limit; ++i) {
                const Summary& child = level ? levels_[level - 1][i] : Sample(i);
                Merge(s, child);
                if (!minuteMode_) {
                    const std::size_t sampleCount = (std::min)(childSize, Size() - i * childSize);
                    s.closeMean = CombineMeans(s.closeMean, (i - base) * childSize,
                                               child.closeMean, sampleCount);
                }
            }
            nodes[j] = s;
            if (haveAverages) {
                AverageExtremes bounds = { npos, npos };
                for (std::size_t i = base; i < limit; ++i)
                    MergeAverages(bounds, level ? averageLevels_[level - 1][i] : AverageAt(i));
                averageLevels_[level][j] = bounds;
            }
        }
        if (nodeCount == 1) {
            levels_.resize(level + 1);
            strides_.resize(level + 1);
            if (haveAverages) averageLevels_.resize(level + 1);
            return;
        }
        count = nodeCount;
        fanout = kFanout;
        stride *= kFanout;
    }
}

std::size_t StockChartData::RangeLevel(std::size_t first, std::size_t remaining) const {
    if (first % kLeafSize || remaining < kLeafSize) return npos;
    std::size_t level = 0;
    while (level + 1 < strides_.size() && strides_[level + 1] <= remaining &&
           first % strides_[level + 1] == 0) ++level;
    return level;
}

StockChartData::Summary StockChartData::Summarize(std::size_t first, std::size_t end) const {
    Summary result = { first, first, 0, 0.0 };
    while (first < end) {
        const std::size_t level = RangeLevel(first, end - first);
        if (level == npos) {
            Merge(result, Sample(first++));
        } else {
            Merge(result, levels_[level][first / strides_[level]]);
            first += strides_[level];
        }
    }
    return result;
}

double StockChartData::CloseMean(std::size_t first, std::size_t end) const {
    if (minuteMode_ || first >= end || end > Size())
        return (std::numeric_limits<double>::quiet_NaN)();
    const std::size_t begin = first;
    double mean = 0.0;
    while (first < end) {
        const std::size_t level = RangeLevel(first, end - first);
        const std::size_t count = level == npos ? 1 : strides_[level];
        const double part = level == npos ? bars_[first].close : levels_[level][first / count].closeMean;
        mean = CombineMeans(mean, first - begin, part, count);
        first += count;
    }
    return mean;
}

void StockChartData::BuildMinuteAverages(const StockBucket& bucket,
                                        std::vector<StockAveragePoint>& out) const {
    out.clear();
    if (averageRuns_.empty() || bucket.first > bucket.last || bucket.last >= Size()) return;
    auto run = std::upper_bound(averageRuns_.begin(), averageRuns_.end(), bucket.first,
        [](std::size_t i, const IndexRange& r) { return i < r.end; });
    for (; run != averageRuns_.end() && run->begin <= bucket.last; ++run) {
        const std::size_t first = (std::max)(bucket.first, run->begin);
        const std::size_t end = (std::min)(bucket.last + 1, run->end);
        AverageExtremes bounds = { first, first };
        for (std::size_t i = first; i < end;) {
            const std::size_t level = RangeLevel(i, end - i);
            if (level == npos) {
                MergeAverages(bounds, AverageAt(i++));
            } else {
                MergeAverages(bounds, averageLevels_[level][i / strides_[level]]);
                i += strides_[level];
            }
        }
        std::size_t indices[] = { first, bounds.low, bounds.high, end - 1 };
        std::sort(indices, indices + 4);
        const bool broken = first == run->begin || (first == bucket.first && bucket.breakBefore);
        for (int j = 0; j < 4; ++j)
            if (!j || indices[j] != indices[j - 1]) out.push_back({ indices[j], j == 0 && broken });
    }
}

StockRange StockChartData::Domain() const {
    return { 0.0, FixedAxis() ? sessionOffsets_.back() : static_cast<double>(Size()) };
}

double StockChartData::Position(std::size_t i) const {
    if (!FixedAxis()) return static_cast<double>(i) + 0.5;
    const std::size_t session = SessionAt(Time(i));
    return sessionOffsets_[session] + static_cast<double>(Time(i) - sessions_[session].begin) + 0.5;
}

StockRange StockChartData::SessionRange(std::size_t session) const {
    if (!FixedAxis() || session >= sessions_.size()) return { 0.0, 0.0 };
    return { sessionOffsets_[session], sessionOffsets_[session + 1] };
}

bool StockChartData::TimeAtPosition(double position, std::int64_t& time) const {
    const double last = Domain().end;
    if (!(position >= 0.0 && position <= last) || last <= 0.0) return false;
    if (!FixedAxis()) {
        const std::size_t index = position == last ? Size() - 1 : static_cast<std::size_t>(position);
        time = Time(index);
    } else if (position == last) {
        time = sessions_.back().end;
    } else {
        const auto next = std::upper_bound(sessionOffsets_.begin(), sessionOffsets_.end(), position);
        const std::size_t index = static_cast<std::size_t>(next - sessionOffsets_.begin() - 1);
        time = sessions_[index].begin + static_cast<std::int64_t>(position - sessionOffsets_[index]);
    }
    return true;
}

StockRange StockChartData::TimeRange(std::int64_t first, std::int64_t last) const {
    if (first > last) return { 0.0, 0.0 };
    const std::size_t begin = BoundTime(first, false), end = BoundTime(last, true);
    if (begin >= end) return { 0.0, 0.0 };
    return { Position(begin) - 0.5, Position(end - 1) + 0.5 };
}

std::size_t StockChartData::LowerBoundPosition(double position) const {
    if (!(position > 0.0)) return 0;
    if (position >= Domain().end) return Size();
    if (!FixedAxis())
        return static_cast<std::size_t>((std::max)(0.0, std::ceil(position - 0.5)));
    const auto it = std::upper_bound(sessionOffsets_.begin(), sessionOffsets_.end(), position);
    const std::size_t s = static_cast<std::size_t>(it - sessionOffsets_.begin() - 1);
    const double delta = std::ceil(position - sessionOffsets_[s] - 0.5);
    // At a session's last half-slot its closing sample is already to the left.
    if (delta > static_cast<double>(sessions_[s].end - sessions_[s].begin))
        return BoundTime(sessions_[s].end, true);
    return BoundTime(sessions_[s].begin + static_cast<std::int64_t>(delta), false);
}

std::size_t StockChartData::Hit(double position) const {
    if (!Size() || !(position >= 0.0 && position < Domain().end)) return npos;
    if (!FixedAxis()) return (std::min)(static_cast<std::size_t>(position), Size() - 1);
    const std::size_t right = LowerBoundPosition(position);
    if (right < Size() && Position(right) - position <= 0.5) return right;
    if (right && position - Position(right - 1) <= 0.5) return right - 1;
    if (!right || right == Size() || std::binary_search(breaks_.begin(), breaks_.end(), right))
        return npos;
    return position - Position(right - 1) <= Position(right) - position ? right - 1 : right;
}

void StockChartData::BuildBuckets(StockRange range, int width, std::vector<StockBucket>& out) const {
    out.clear();
    if (!ValidWindow(range, width) || !Size()) return;
    AppendBuckets(range, width, LowerBoundPosition(range.begin), LowerBoundPosition(range.end),
                  true, out);
}

std::size_t StockChartData::RefreshBucketsFrom(StockRange range, int width, std::size_t firstDirty,
                                              std::vector<StockBucket>& cached) const {
    if (!ValidWindow(range, width) || !Size()) {
        cached.clear();
        return 0;
    }
    const std::size_t viewBegin = LowerBoundPosition(range.begin), viewEnd = LowerBoundPosition(range.end);
    if (firstDirty >= viewEnd || viewBegin == viewEnd) return cached.size();
    const double x = Position((std::max)(viewBegin, firstDirty));
    const int column = ColumnAt(range, width, x);
    auto from = std::lower_bound(cached.begin(), cached.end(), column,
        [](const StockBucket& bucket, int c) { return bucket.column < c; });
    const std::size_t kept = static_cast<std::size_t>(from - cached.begin());
    cached.erase(from, cached.end());
    const std::size_t first = column ? LowerBoundPosition(ColumnBoundary(range, width, column)) : viewBegin;
    AppendBuckets(range, width, first, viewEnd, first == viewBegin, cached);
    return kept;
}

void StockChartData::AppendBuckets(StockRange range, int width, std::size_t first, std::size_t visibleEnd,
                                   bool firstInView, std::vector<StockBucket>& out) const {
    auto nextBreak = std::upper_bound(breaks_.begin(), breaks_.end(), first);
    bool startsSegment = firstInView || std::binary_search(breaks_.begin(), breaks_.end(), first);
    while (first < visibleEnd) {
        const int column = ColumnAt(range, width, Position(first));
        const double nextColumn = ColumnBoundary(range, width, column + 1);
        std::size_t end = column == width - 1 ? visibleEnd :
            (std::max)(first + 1, LowerBoundPosition(nextColumn));
        if (nextBreak != breaks_.end()) end = (std::min)(end, *nextBreak);
        end = (std::min)(end, visibleEnd);
        const Summary stats = end == first + 1 ? Sample(first) : Summarize(first, end);
        const std::size_t last = end - 1;
        const double open = minuteMode_ ? minutes_[first].price : bars_[first].open;
        const double close = minuteMode_ ? minutes_[last].price : bars_[last].close;
        out.push_back({ column, first, last, stats.low, stats.high, open,
                        High(stats.high), Low(stats.low), close, stats.volume, startsSegment });
        first = end;
        startsSegment = nextBreak != breaks_.end() && *nextBreak == first;
        if (startsSegment) ++nextBreak;
    }
}
} // namespace ui
