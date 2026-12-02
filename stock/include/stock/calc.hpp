#pragma once

#include "stock/core.hpp"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace stock {

struct IndicatorSpec {
    std::string name;
    std::vector<int> periods;
};
struct IndicatorLine {
    std::string name;
    std::vector<std::optional<double>> values;
};
inline constexpr int indicator_formula_version = 1;
std::vector<IndicatorLine> evaluate(const std::vector<Bar>& bars, const IndicatorSpec& spec);

enum class ValueOrigin { Missing, Provider, Derived };
struct QuoteChange {
    std::optional<Decimal> amount;
    std::optional<double> ratio; // Unit fraction, e.g. 0.05 is five percent.
    ValueOrigin amount_origin = ValueOrigin::Missing;
    ValueOrigin ratio_origin = ValueOrigin::Missing;
};
QuoteChange quote_change(std::optional<Decimal> current, std::optional<Decimal> previous_close,
    std::optional<Decimal> reported_amount = {}, std::optional<Decimal> reported_ratio = {});

// Reuse the unchanged prefix [0, first_changed). Inputs are ordered by unique time.
class IndicatorCalculator {
public:
    explicit IndicatorCalculator(IndicatorSpec spec);
    ~IndicatorCalculator();
    IndicatorCalculator(IndicatorCalculator&&) noexcept;
    IndicatorCalculator& operator=(IndicatorCalculator&&) noexcept;
    const std::vector<IndicatorLine>& update(const std::vector<Bar>& bars, std::size_t first_changed = 0);
private:
    friend std::vector<IndicatorLine> evaluate(const std::vector<Bar>&, const IndicatorSpec&);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class AverageMethod { Source, VolumeWeighted, ArithmeticClose };
// One ordered series per call. Reset at the trading day boundary; callers select sessions.
std::vector<std::optional<double>> intraday_average(const std::vector<Bar>& minutes, AverageMethod method);

struct TradingMinute {
    int trading_day;
    std::string session;
    int ordinal; // Minutes of eligible trading since this calendar day's first session.
    bool operator<(const TradingMinute& rhs) const;
};
TradingMinute trading_minute_at(const Calendar& calendar, Time time);
enum class RatioStatus { Ready, MissingVolume, MissingHistory, ZeroBaseline };
struct VolumeRatio {
    RatioStatus status;
    std::optional<double> value;
};
// Historical entries and current are cumulative quantities in the same unit and session policy.
VolumeRatio minute_volume_ratio(const TradingMinute& current, std::optional<Decimal> current_cumulative,
    const std::array<int, 5>& preceding_trading_days, const std::map<TradingMinute, Decimal>& history);

// Each event contains vendor-specified cumulative affine transforms to a fixed anchor.
// Forward selects the next effective event; backward selects the latest effective event.
struct AdjustmentFactor {
    Time effective;
    Decimal forward_multiplier;
    Decimal forward_offset;
    Decimal backward_multiplier;
    Decimal backward_offset;
};
enum class PriceAdjustment { Forward, Backward };
Bar adjust_raw_bar(const Bar& raw, const std::vector<AdjustmentFactor>& factors, PriceAdjustment direction,
                   unsigned output_scale, std::optional<Time> previous_close_time = {});
std::vector<Bar> adjust_raw_series(const SeriesKey& raw_key, const std::vector<Bar>& raw,
    const std::vector<AdjustmentFactor>& factors, PriceAdjustment direction, unsigned output_scale,
    const std::map<Time, Time>& previous_close_times = {});

struct BarBucket {
    Time start;
    int trading_day;
    std::string session;
};
// The calendar determines each period boundary, including shortened sessions and long periods.
std::vector<Bar> aggregate_bars(const std::vector<Bar>& ordered,
    const std::function<BarBucket(const Bar&)>& bucket_for);
std::vector<Bar> aggregate_minutes(const std::vector<Bar>& minutes, const Calendar& calendar, int period_minutes);
enum class CalendarPeriod { Day, Week, Month, Quarter, Year };
std::vector<Bar> aggregate_calendar_bars(const std::vector<Bar>& bars, const Calendar& calendar, CalendarPeriod period);

struct BasketMember {
    std::string instrument;
    Decimal shares;
};
struct BasketComposition {
    int effective_day;
    std::string currency;
    std::vector<BasketMember> members;
};
struct BasketPrices {
    Time as_of;
    int trading_day;
    std::string currency;
    std::map<std::string, Decimal> prices;
};
struct BasketPoint {
    std::optional<double> value;
    std::vector<std::string> missing;
};
class BasketIndex {
public:
    BasketIndex(BasketComposition base, const BasketPrices& base_prices, double base_points);
    BasketPoint at(const BasketPrices& prices) const;
    // Supplies both sides of a change at the same instant, including split-adjusted prices.
    void rebalance(BasketComposition next, const BasketPrices& before, const BasketPrices& after);
    double divisor(int trading_day) const;
private:
    struct Version { BasketComposition composition; double divisor; };
    const Version& version(int trading_day) const;
    std::vector<Version> versions_;
};

} // namespace stock
