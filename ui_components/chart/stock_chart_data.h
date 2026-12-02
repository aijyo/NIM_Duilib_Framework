#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace ui {

// Times are Unix seconds. Supply already aggregated OHLCV for the chosen period.
struct StockBar {
    std::int64_t time;
    double open, high, low, close;
    std::uint64_t volume;
};

struct StockMinute {
    std::int64_t time;
    double price;
    double average = (std::numeric_limits<double>::quiet_NaN)();
    std::uint64_t volume = 0;
    bool breakBefore = false;

    StockMinute(std::int64_t at = 0, double value = 0,
                double mean = (std::numeric_limits<double>::quiet_NaN)(),
                std::uint64_t quantity = 0, bool startsSegment = false)
        : time(at), price(value), average(mean), volume(quantity), breakBefore(startsSegment) {}
};

// Both ends are inclusive so that an exact closing quote belongs to its session.
struct StockSession {
    std::int64_t begin, end;
};

// Half-open interval in trading coordinates. Indexed bars are centered at i + 0.5.
struct StockRange {
    double begin, end;
};

struct StockBucket {
    int column;
    std::size_t first, last, lowIndex, highIndex; // Original sample indices, inclusive.
    double open, high, low, close;
    std::uint64_t volume; // Total for this column, saturated at UINT64_MAX on overflow.
    bool breakBefore;
};

struct StockAveragePoint {
    std::size_t index;
    bool breakBefore;
};

// UI-thread data model. Bulk setters take ownership of a moved vector. Failed validation
// leaves all previous data and indexes intact. Upserts are complete snapshots keyed by time.
class StockChartData {
public:
    static const std::size_t npos = static_cast<std::size_t>(-1);
    bool SetBars(std::vector<StockBar> bars);
    bool SetMinutes(std::vector<StockMinute> minutes);
    bool SetSessions(std::vector<StockSession> sessions);
    bool UpsertBar(const StockBar& bar);
    bool UpsertMinute(const StockMinute& minute);

    std::size_t Size() const { return minuteMode_ ? minutes_.size() : bars_.size(); }
    bool IsMinute() const { return minuteMode_; }
    const StockBar& Bar(std::size_t i) const { return bars_[i]; }
    const StockMinute& Minute(std::size_t i) const { return minutes_[i]; }
    StockRange Domain() const;
    // Both timestamps are inclusive. Empty intersection returns an empty range.
    StockRange TimeRange(std::int64_t first, std::int64_t last) const;
    double Position(std::size_t i) const;
    // Axis labels can address the full fixed trading day, including hours without quotes.
    bool TimeAtPosition(double position, std::int64_t& time) const;
    const std::vector<StockSession>& Sessions() const { return sessions_; }
    StockRange SessionRange(std::size_t session) const;
    std::size_t LowerBoundPosition(double position) const;
    std::size_t Hit(double position) const;
    // SMA on the original K-line close series. Empty/invalid ranges return NaN.
    double CloseMean(std::size_t first, std::size_t end) const;
    // Output reuses its capacity. Prices and volume are aggregated from the raw series.
    void BuildBuckets(StockRange range, int width, std::vector<StockBucket>& out) const;
    // For the same range and width, refresh from the first changed raw index. Returns
    // the number of cached buckets kept (including on sparse or disconnected series).
    std::size_t RefreshBucketsFrom(StockRange range, int width, std::size_t firstDirty,
                                   std::vector<StockBucket>& cached) const;
    // Chronological first/low/high/last for each uninterrupted sequence of minute averages.
    void BuildMinuteAverages(const StockBucket& bucket, std::vector<StockAveragePoint>& out) const;

private:
    struct Summary {
        std::size_t low, high;
        std::uint64_t volume;
        double closeMean;
    };
    struct AverageExtremes { std::size_t low, high; };
    struct IndexRange { std::size_t begin, end; };
    double Low(std::size_t i) const { return minuteMode_ ? minutes_[i].price : bars_[i].low; }
    double High(std::size_t i) const { return minuteMode_ ? minutes_[i].price : bars_[i].high; }
    std::int64_t Time(std::size_t i) const { return minuteMode_ ? minutes_[i].time : bars_[i].time; }
    Summary Sample(std::size_t i) const;
    void Merge(Summary& into, const Summary& part) const;
    Summary Summarize(std::size_t first, std::size_t end) const;
    std::size_t RangeLevel(std::size_t first, std::size_t remaining) const;
    void RefreshIndex(std::size_t first, std::size_t end);
    std::size_t SessionAt(std::int64_t time) const;
    void RefreshBreaks(std::size_t first);
    void RefreshAverageRuns(std::size_t first);
    AverageExtremes AverageAt(std::size_t index) const;
    void MergeAverages(AverageExtremes& into, const AverageExtremes& part) const;
    std::size_t BoundTime(std::int64_t time, bool inclusiveUpper) const;
    bool FixedAxis() const { return minuteMode_ && !sessions_.empty(); }
    void AppendBuckets(StockRange range, int width, std::size_t begin, std::size_t end,
                       bool firstInView, std::vector<StockBucket>& out) const;

    bool minuteMode_ = false;
    std::vector<StockBar> bars_;
    std::vector<StockMinute> minutes_;
    std::vector<StockSession> sessions_;
    std::vector<double> sessionOffsets_; // One extra element is the full trading-axis span.
    std::vector<std::size_t> breaks_;    // Start index of each continuous price segment.
    std::vector<std::vector<Summary> > levels_;
    std::vector<IndexRange> averageRuns_;
    std::vector<std::vector<AverageExtremes> > averageLevels_;
    std::vector<std::size_t> strides_;
};

} // namespace ui
