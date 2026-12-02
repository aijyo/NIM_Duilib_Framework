#include "stock/calc.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace stock {
namespace {
using Value = std::optional<double>;

bool usable(const Bar& bar) {
    return bar.state == PointState::Final || bar.state == PointState::Forming;
}
void ordered_from(const std::vector<Bar>& bars, std::size_t begin) {
    for (auto i = std::max<std::size_t>(1, begin); i < bars.size(); ++i) {
        if (bars[i].time <= bars[i - 1].time)
            throw std::invalid_argument("bars must have unique increasing timestamps");
    }
}
enum class Kind { Vol, Sma, Ema, Macd, Rsi, Kdj, Boll };
struct Formula {
    Kind kind;
    std::vector<int> periods;
    std::vector<std::string> lines;
};
Formula describe(const IndicatorSpec& spec) {
    static const std::map<std::string, Formula> definitions{
        {"VOL", {Kind::Vol, {}, {"VOL"}}},
        {"SMA", {Kind::Sma, {5}, {"SMA"}}},
        {"EMA", {Kind::Ema, {12}, {"EMA"}}},
        {"MACD", {Kind::Macd, {12, 26, 9}, {"DIF", "DEA", "MACD"}}},
        {"RSI", {Kind::Rsi, {14}, {"RSI"}}},
        {"KDJ", {Kind::Kdj, {9, 3, 3}, {"K", "D", "J"}}},
        {"BOLL", {Kind::Boll, {20, 2}, {"MID", "UPPER", "LOWER"}}}
    };
    const auto found = definitions.find(spec.name);
    if (found == definitions.end()) throw std::invalid_argument("unknown indicator: " + spec.name);
    Formula result = found->second;
    if (!spec.periods.empty()) {
        if (spec.periods.size() != result.periods.size())
            throw std::invalid_argument("wrong indicator parameter count");
        result.periods = spec.periods;
    }
    for (int p : result.periods)
        if (p < 1) throw std::invalid_argument("indicator parameters must be positive");
    if (result.kind == Kind::Macd && result.periods[0] >= result.periods[1])
        throw std::invalid_argument("MACD fast period must precede slow period");
    return result;
}

struct MovingEma {
    std::size_t count = 0;
    double value = 0;
    Value push(double price, int period) {
        if (count < static_cast<std::size_t>(period)) {
            value += (price - value) / static_cast<double>(++count);
            return count == static_cast<std::size_t>(period) ? Value(value) : std::nullopt;
        }
        value += (price - value) * (2.0 / (1.0 + period));
        return value;
    }
};
// Keep the first and second central moments directly to avoid subtracting two large squares.
struct RollingStats {
    std::deque<double> values;
    double mean = 0;
    double m2 = 0;
    bool push(double price, int period) {
        if (values.size() == static_cast<std::size_t>(period)) {
            const double first = values.front();
            values.pop_front();
            if (values.empty()) {
                mean = m2 = 0;
            } else {
                const double difference = first - mean;
                mean -= difference / static_cast<double>(values.size());
                m2 -= difference * (first - mean);
                m2 = std::max(0.0, m2);
            }
        }
        values.push_back(price);
        const double delta = price - mean;
        mean += delta / static_cast<double>(values.size());
        m2 += delta * (price - mean);
        return values.size() == static_cast<std::size_t>(period);
    }
};
struct Extremes {
    using Entry = std::pair<std::size_t, double>;
    std::deque<Entry> lows, highs;
    std::size_t count = 0;
    bool push(double low, double high, int period) {
        const auto size = static_cast<std::size_t>(period);
        if (count >= size) {
            if (!lows.empty() && lows.front().first <= count - size) lows.pop_front();
            if (!highs.empty() && highs.front().first <= count - size) highs.pop_front();
        }
        while (!lows.empty() && lows.back().second >= low) lows.pop_back();
        while (!highs.empty() && highs.back().second <= high) highs.pop_back();
        lows.emplace_back(count, low);
        highs.emplace_back(count, high);
        return ++count >= size;
    }
};
struct State {
    MovingEma fast, slow, signal;
    RollingStats stats;
    Extremes extrema;
    Value previous;
    std::size_t changes = 0;
    double gain = 0, loss = 0;
    double k = 50, d = 50;
};
using Outputs = std::array<Value, 3>;
Outputs process(State& state, const Formula& formula, const Bar& bar) {
    Outputs out{};
    if (formula.kind == Kind::Vol) {
        if (bar.volume && bar.volume->units < 0) throw std::invalid_argument("negative bar volume");
        if (usable(bar) && bar.volume) out[0] = bar.volume->value();
        return out;
    }
    if (!usable(bar) || !bar.close || (formula.kind == Kind::Kdj && (!bar.high || !bar.low))) {
        state = {};
        return out;
    }
    const double close = bar.close->value();
    const int period = formula.periods[0];
    switch (formula.kind) {
    case Kind::Sma:
    case Kind::Boll:
        if (state.stats.push(close, period)) {
            out[0] = state.stats.mean;
            if (formula.kind == Kind::Boll) {
                const double radius = formula.periods[1] * std::sqrt(std::max(0.0, state.stats.m2) / period);
                out[1] = state.stats.mean + radius;
                out[2] = state.stats.mean - radius;
            }
        }
        break;
    case Kind::Ema:
        out[0] = state.fast.push(close, period);
        break;
    case Kind::Macd: {
        const auto fast = state.fast.push(close, period);
        const auto slow = state.slow.push(close, formula.periods[1]);
        if (fast && slow) {
            out[0] = *fast - *slow;
            out[1] = state.signal.push(*out[0], formula.periods[2]);
            if (out[1]) out[2] = 2.0 * (*out[0] - *out[1]);
        }
        break;
    }
    case Kind::Rsi: {
        if (state.previous) {
            const double change = close - *state.previous;
            const auto count = std::min(++state.changes, static_cast<std::size_t>(period));
            state.gain += (std::max(0.0, change) - state.gain) / static_cast<double>(count);
            state.loss += (std::max(0.0, -change) - state.loss) / static_cast<double>(count);
            if (count == static_cast<std::size_t>(period)) {
                const double total = state.gain + state.loss;
                out[0] = total == 0 ? 50.0 : 100.0 * state.gain / total;
            }
        }
        state.previous = close;
        break;
    }
    case Kind::Kdj:
        if (state.extrema.push(bar.low->value(), bar.high->value(), period)) {
            const double low = state.extrema.lows.front().second;
            const double range = state.extrema.highs.front().second - low;
            const double rsv = range == 0 ? 50.0 : 100.0 * (close - low) / range;
            state.k += (rsv - state.k) / formula.periods[1];
            state.d += (state.k - state.d) / formula.periods[2];
            out = {state.k, state.d, 3.0 * state.k - 2.0 * state.d};
        }
        break;
    case Kind::Vol: break;
    }
    return out;
}
} // namespace

struct IndicatorCalculator::Impl {
    explicit Impl(const IndicatorSpec& spec) : formula(describe(spec)) {
        for (const auto& label : formula.lines) output.push_back({label, {}});
        // Space occupied by window checkpoints stays linear, even for a large lookback.
        const auto max_param = formula.periods.empty() ? 1 : *std::max_element(formula.periods.begin(), formula.periods.end());
        stride = std::max<std::size_t>(512, static_cast<std::size_t>(max_param));
        checkpoints.emplace(0, State{});
    }
    Formula formula;
    std::vector<IndicatorLine> output;
    State tail;
    std::map<std::size_t, State> checkpoints;
    std::size_t stride;
};
IndicatorCalculator::IndicatorCalculator(IndicatorSpec spec) : impl_(std::make_unique<Impl>(spec)) {}
IndicatorCalculator::~IndicatorCalculator() = default;
IndicatorCalculator::IndicatorCalculator(IndicatorCalculator&&) noexcept = default;
IndicatorCalculator& IndicatorCalculator::operator=(IndicatorCalculator&&) noexcept = default;

const std::vector<IndicatorLine>& IndicatorCalculator::update(const std::vector<Bar>& bars, std::size_t first_changed) {
    auto& engine = *impl_;
    const auto old_size = engine.output.front().values.size();
    if (first_changed > std::min(old_size, bars.size())) throw std::invalid_argument("invalid unchanged prefix");
    ordered_from(bars, first_changed);
    std::size_t begin = first_changed;
    if (first_changed < old_size) {
        const auto checkpoint = std::prev(engine.checkpoints.upper_bound(first_changed));
        begin = checkpoint->first;
        engine.tail = checkpoint->second;
        engine.checkpoints.erase(std::next(checkpoint), engine.checkpoints.end());
    }
    for (auto& line : engine.output) line.values.resize(bars.size());
    for (std::size_t i = begin; i < bars.size(); ++i) {
        if (i && i % engine.stride == 0) engine.checkpoints.emplace(i, engine.tail);
        const auto values = process(engine.tail, engine.formula, bars[i]);
        for (std::size_t line = 0; line < engine.output.size(); ++line) engine.output[line].values[i] = values[line];
    }
    return engine.output;
}
std::vector<IndicatorLine> evaluate(const std::vector<Bar>& bars, const IndicatorSpec& spec) {
    IndicatorCalculator calculator(spec);
    calculator.update(bars);
    return std::move(calculator.impl_->output);
}

std::vector<Value> intraday_average(const std::vector<Bar>& minutes, AverageMethod method) {
    ordered_from(minutes, 0);
    std::vector<Value> result(minutes.size());
    double quantity = 0, total = 0;
    bool complete = true;
    for (std::size_t i = 0; i < minutes.size(); ++i) {
        const auto& bar = minutes[i];
        if (!i || minutes[i - 1].trading_day != bar.trading_day) {
            quantity = total = 0;
            complete = true;
        }
        if (bar.state == PointState::Halted) continue;
        if (method == AverageMethod::Source) {
            if (usable(bar) && bar.average) result[i] = bar.average->value();
            continue;
        }
        if (!usable(bar) || (method == AverageMethod::ArithmeticClose && !bar.close) ||
            (method == AverageMethod::VolumeWeighted && (!bar.amount || !bar.volume))) complete = false;
        if (!complete) continue;
        if (method == AverageMethod::ArithmeticClose) {
            total += bar.close->value();
            quantity += 1;
        } else {
            if (bar.volume->units < 0) throw std::invalid_argument("negative minute volume");
            total += bar.amount->value();
            quantity += bar.volume->value();
        }
        if (quantity > 0) result[i] = total / quantity;
    }
    return result;
}
bool TradingMinute::operator<(const TradingMinute& rhs) const {
    return std::tie(trading_day, session, ordinal) < std::tie(rhs.trading_day, rhs.session, rhs.ordinal);
}
TradingMinute trading_minute_at(const Calendar& calendar, Time time) {
    const auto* session = calendar.at(time);
    if (!session) throw std::invalid_argument("timestamp outside trading session");
    return {session->trading_day, session->name, *calendar.trading_minute(time)};
}
VolumeRatio minute_volume_ratio(const TradingMinute& current, std::optional<Decimal> current_cumulative,
    const std::array<int, 5>& days, const std::map<TradingMinute, Decimal>& history) {
    if (current.ordinal < 0 || days.back() >= current.trading_day ||
        std::adjacent_find(days.begin(), days.end(), std::greater_equal<int>()) != days.end())
        throw std::invalid_argument("expected five earlier increasing trading days and a valid minute");
    if (!current_cumulative) return {RatioStatus::MissingVolume, {}};
    if (current_cumulative->units < 0) throw std::invalid_argument("negative cumulative volume");
    double total = 0;
    for (auto day : days) {
        const auto historical = history.find({day, current.session, current.ordinal});
        if (historical == history.end()) return {RatioStatus::MissingHistory, {}};
        if (historical->second.units < 0) throw std::invalid_argument("negative baseline volume");
        total += historical->second.value();
    }
    if (total == 0) return {RatioStatus::ZeroBaseline, {}};
    return {RatioStatus::Ready, current_cumulative->value() * days.size() / total};
}

namespace {
// Decimal has at most 19 significant digits and scale 18. An exact affine expression
// needs at most 55 intermediate digits, including alignment with its additive term.
using Magnitude = std::array<int, 64>; // least significant digit first
struct Wide {
    Magnitude digits{};
    bool negative = false;
    unsigned scale = 0;
};
Wide wide(Decimal number) {
    if (number.scale > 18) throw std::invalid_argument("invalid decimal scale");
    Wide out;
    out.negative = number.units < 0;
    out.scale = number.scale;
    auto magnitude = out.negative ? std::uint64_t(0) - std::uint64_t(number.units) : std::uint64_t(number.units);
    for (std::size_t i = 0; magnitude; ++i, magnitude /= 10) out.digits[i] = static_cast<int>(magnitude % 10);
    return out;
}
void align(Wide& number, unsigned new_scale) {
    const unsigned delta = new_scale - number.scale;
    if (!delta) return;
    std::move_backward(number.digits.begin(), number.digits.end() - delta, number.digits.end());
    std::fill_n(number.digits.begin(), delta, 0);
    number.scale = new_scale;
}
void normalize_digits(Magnitude& digits) {
    int carry = 0;
    for (auto& digit : digits) {
        const int amount = digit + carry;
        digit = amount % 10;
        carry = amount / 10;
    }
    if (carry) throw std::overflow_error("decimal intermediate overflow");
}
Wide multiply(Decimal a, Decimal b) {
    const auto left = wide(a), right = wide(b);
    Wide result;
    result.scale = left.scale + right.scale;
    result.negative = left.negative != right.negative;
    for (std::size_t i = 0; i < 19; ++i)
        for (std::size_t j = 0; j < 19; ++j) result.digits[i + j] += left.digits[i] * right.digits[j];
    normalize_digits(result.digits);
    return result;
}
Wide add(Wide left, Wide right) {
    const auto scale = std::max(left.scale, right.scale);
    align(left, scale);
    align(right, scale);
    if (left.negative == right.negative) {
        for (std::size_t i = 0; i < left.digits.size(); ++i) left.digits[i] += right.digits[i];
        normalize_digits(left.digits);
    } else {
        if (std::lexicographical_compare(left.digits.rbegin(), left.digits.rend(), right.digits.rbegin(), right.digits.rend()))
            std::swap(left, right);
        int borrow = 0;
        for (std::size_t i = 0; i < left.digits.size(); ++i) {
            const int difference = left.digits[i] - right.digits[i] - borrow;
            borrow = difference < 0 ? 1 : 0;
            left.digits[i] = difference + 10 * borrow;
        }
    }
    return left;
}
Decimal quantize(Wide number, unsigned scale) {
    if (scale > 18) throw std::invalid_argument("invalid result scale");
    if (number.scale < scale) align(number, scale);
    const auto discard = number.scale - scale;
    if (discard && number.digits[discard - 1] >= 5) {
        ++number.digits[discard];
        normalize_digits(number.digits);
    }
    const auto limit = std::uint64_t(std::numeric_limits<std::int64_t>::max()) + number.negative;
    std::uint64_t units = 0;
    for (std::size_t i = number.digits.size(); i > discard;) {
        const auto digit = static_cast<unsigned>(number.digits[--i]);
        if (units > (limit - digit) / 10) throw std::overflow_error("calculation exceeds decimal storage");
        units = units * 10 + digit;
    }
    const auto signed_units = number.negative && units ? -std::int64_t(units - 1) - 1 : std::int64_t(units);
    return {signed_units, static_cast<std::uint8_t>(scale)};
}
void validate_factors(const std::vector<AdjustmentFactor>& factors, unsigned scale) {
    if (scale > 18) throw std::invalid_argument("invalid result scale");
    for (std::size_t i = 0; i < factors.size(); ++i) {
        const auto& f = factors[i];
        if ((i && factors[i - 1].effective >= f.effective) || f.forward_multiplier.units <= 0 ||
            f.backward_multiplier.units <= 0) throw std::invalid_argument("invalid adjustment events");
        for (const auto d : {f.forward_multiplier, f.backward_multiplier, f.forward_offset, f.backward_offset})
            if (d.scale > 18) throw std::invalid_argument("invalid adjustment precision");
    }
}
Bar apply_factors(const Bar& raw, const std::vector<AdjustmentFactor>& factors, PriceAdjustment direction,
                  unsigned scale, std::optional<Time> previous_time) {
    auto transform = [&](std::optional<Decimal>& value, Time time) {
        if (!value) return;
        auto next = std::upper_bound(factors.begin(), factors.end(), time,
            [](Time t, const AdjustmentFactor& f) { return t < f.effective; });
        Decimal multiplier{1, 0}, offset{};
        if (direction == PriceAdjustment::Forward && next != factors.end()) {
            multiplier = next->forward_multiplier;
            offset = next->forward_offset;
        } else if (direction == PriceAdjustment::Backward && next != factors.begin()) {
            --next;
            multiplier = next->backward_multiplier;
            offset = next->backward_offset;
        }
        *value = quantize(add(multiply(*value, multiplier), wide(offset)), scale);
    };
    Bar adjusted = raw;
    for (auto* field : {&adjusted.open, &adjusted.high, &adjusted.low, &adjusted.close, &adjusted.average})
        transform(*field, raw.time);
    if (previous_time && *previous_time >= raw.time) throw std::invalid_argument("reference close time must precede bar");
    if (previous_time || factors.empty()) transform(adjusted.previous_close, previous_time.value_or(raw.time));
    else adjusted.previous_close.reset();
    return adjusted;
}
using Field = std::optional<Decimal>;
void total_field(Field& target, const Field& value) {
    if (!target || !value) {
        target.reset();
        return;
    }
    if (target->scale == value->scale && target->scale <= 18) {
        const auto increment = value->units;
        if ((increment > 0 && target->units > std::numeric_limits<std::int64_t>::max() - increment) ||
            (increment < 0 && target->units < std::numeric_limits<std::int64_t>::min() - increment))
            throw std::overflow_error("aggregate exceeds decimal storage");
        target->units += increment;
    } else {
        *target = quantize(add(wide(*target), wide(*value)), std::max(target->scale, value->scale));
    }
}
void extreme_field(Field& target, const Field& value, bool maximum) {
    if (!target || !value) target.reset();
    else if (maximum ? compare(*target, *value) < 0 : compare(*target, *value) > 0) target = value;
}
// Proleptic Gregorian serial day. Offset puts Monday at the start of each seven-day group.
int calendar_group(int date, CalendarPeriod period) {
    const int year = date / 10000, month = date / 100 % 100;
    switch (period) {
    case CalendarPeriod::Day: return date;
    case CalendarPeriod::Month: return year * 12 + month - 1;
    case CalendarPeriod::Quarter: return year * 4 + (month - 1) / 3;
    case CalendarPeriod::Year: return year;
    case CalendarPeriod::Week: {
        const int y = year - (month <= 2);
        const int days = 365 * y + y / 4 - y / 100 + y / 400 +
            (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + date % 100 - 1;
        return (days + 2) / 7;
    }
    }
    throw std::invalid_argument("invalid calendar period");
}
} // namespace

QuoteChange quote_change(std::optional<Decimal> current, std::optional<Decimal> previous_close,
    std::optional<Decimal> reported_amount, std::optional<Decimal> reported_ratio) {
    QuoteChange change;
    if (reported_amount) {
        change.amount = reported_amount;
        change.amount_origin = ValueOrigin::Provider;
    }
    if (reported_ratio) {
        change.ratio = reported_ratio->value();
        change.ratio_origin = ValueOrigin::Provider;
    }
    if (current && previous_close && (!reported_amount || !reported_ratio)) {
        auto base = wide(*previous_close);
        base.negative = !base.negative;
        const auto difference = quantize(add(wide(*current), base), std::max(current->scale, previous_close->scale));
        if (!reported_amount) {
            change.amount = difference;
            change.amount_origin = ValueOrigin::Derived;
        }
        if (!reported_ratio && previous_close->units != 0) {
            change.ratio = difference.value() / previous_close->value();
            change.ratio_origin = ValueOrigin::Derived;
        }
    }
    return change;
}

Bar adjust_raw_bar(const Bar& raw, const std::vector<AdjustmentFactor>& factors, PriceAdjustment direction,
                   unsigned output_scale, std::optional<Time> previous_close_time) {
    validate_factors(factors, output_scale);
    return apply_factors(raw, factors, direction, output_scale, previous_close_time);
}
std::vector<Bar> adjust_raw_series(const SeriesKey& key, const std::vector<Bar>& raw,
    const std::vector<AdjustmentFactor>& factors, PriceAdjustment direction, unsigned output_scale,
    const std::map<Time, Time>& previous_close_times) {
    if (key.adjustment != "raw") throw std::invalid_argument("adjustment requires raw source series");
    validate_factors(factors, output_scale);
    ordered_from(raw, 0);
    std::vector<Bar> output;
    output.reserve(raw.size());
    for (const auto& bar : raw) {
        const auto found = previous_close_times.find(bar.time);
        std::optional<Time> previous;
        if (found != previous_close_times.end()) previous = found->second;
        output.push_back(apply_factors(bar, factors, direction, output_scale, previous));
    }
    return output;
}
std::vector<Bar> aggregate_bars(const std::vector<Bar>& ordered, const std::function<BarBucket(const Bar&)>& bucket_for) {
    ordered_from(ordered, 0);
    std::vector<Bar> output;
    bool active = false;
    for (const auto& bar : ordered) {
        const auto bucket = bucket_for(bar);
        if (!output.empty() && bucket.start < output.back().time) throw std::invalid_argument("unordered buckets");
        if (output.empty() || bucket.start != output.back().time) {
            Bar sample;
            sample.time = bucket.start;
            sample.trading_day = bucket.trading_day;
            sample.session = bucket.session;
            sample.state = PointState::Halted;
            sample.volume = Decimal{};
            sample.amount = Decimal{};
            output.push_back(std::move(sample));
            active = false;
        }
        auto& group = output.back();
        if (group.trading_day != bucket.trading_day || group.session != bucket.session)
            throw std::invalid_argument("inconsistent bucket identity");
        if (group.state == PointState::Placeholder) continue;
        if (bar.state == PointState::Placeholder) {
            group.state = PointState::Placeholder;
            group.open.reset(); group.high.reset(); group.low.reset(); group.close.reset();
            group.previous_close.reset(); group.volume.reset(); group.amount.reset();
            continue;
        }
        if (bar.state == PointState::Halted) continue;
        if (!active) {
            group.open = bar.open;
            group.high = bar.high;
            group.low = bar.low;
            group.previous_close = bar.previous_close;
            group.state = bar.state;
            active = true;
        } else {
            extreme_field(group.high, bar.high, true);
            extreme_field(group.low, bar.low, false);
            if (bar.state == PointState::Forming) group.state = PointState::Forming;
        }
        group.close = bar.close;
        total_field(group.volume, bar.volume);
        total_field(group.amount, bar.amount);
    }
    return output;
}
std::vector<Bar> aggregate_minutes(const std::vector<Bar>& minutes, const Calendar& calendar, int period_minutes) {
    if (period_minutes < 1) throw std::invalid_argument("nonpositive minute period");
    return aggregate_bars(minutes, [&](const Bar& bar) {
        const auto* session = calendar.at(bar.time);
        if (!session || bar.trading_day != session->trading_day || (!bar.session.empty() && bar.session != session->name))
            throw std::invalid_argument("minute disagrees with calendar");
        const auto period = std::uint64_t(period_minutes) * 60000000;
        const auto since_open = std::uint64_t(bar.time) - std::uint64_t(session->begin);
        return BarBucket{bar.time - static_cast<Time>(since_open % period), session->trading_day, session->name};
    });
}
std::vector<Bar> aggregate_calendar_bars(const std::vector<Bar>& bars, const Calendar& calendar, CalendarPeriod period) {
    std::map<int, BarBucket> buckets;
    std::set<int> trading_days;
    for (const auto& session : calendar.sessions()) {
        trading_days.insert(session.trading_day);
        buckets.emplace(calendar_group(session.trading_day, period), BarBucket{session.begin, session.trading_day, "combined"});
    }
    return aggregate_bars(bars, [&](const Bar& bar) {
        if (!trading_days.count(bar.trading_day)) throw std::invalid_argument("trading day absent from calendar");
        return buckets.at(calendar_group(bar.trading_day, period));
    });
}

namespace {
void valid_composition(const BasketComposition& basket) {
    if (basket.currency.empty() || basket.members.empty()) throw std::invalid_argument("empty basket");
    std::set<std::string> symbols;
    for (const auto& member : basket.members) {
        if (member.instrument.empty() || member.shares.units <= 0 || !symbols.insert(member.instrument).second)
            throw std::invalid_argument("invalid basket member");
    }
}
BasketPoint basket_value(const BasketComposition& composition, const BasketPrices& prices) {
    if (composition.currency != prices.currency) throw std::invalid_argument("basket currency mismatch");
    BasketPoint result;
    double sum = 0;
    for (const auto& member : composition.members) {
        const auto it = prices.prices.find(member.instrument);
        if (it == prices.prices.end()) result.missing.push_back(member.instrument);
        else {
            if (it->second.units < 0) throw std::invalid_argument("negative constituent price");
            sum += it->second.value() * member.shares.value();
        }
    }
    if (result.missing.empty()) result.value = sum;
    return result;
}
double positive(double value) {
    if (!(value > 0) || !std::isfinite(value)) throw std::invalid_argument("invalid basket base or divisor");
    return value;
}
double complete_value(const BasketComposition& composition, const BasketPrices& prices) {
    auto value = basket_value(composition, prices);
    if (!value.value) throw std::invalid_argument("missing constituent price for basket change");
    return positive(*value.value);
}
} // namespace
BasketIndex::BasketIndex(BasketComposition base, const BasketPrices& prices, double base_points) {
    valid_composition(base);
    if (base.effective_day != prices.trading_day) throw std::invalid_argument("base dates differ");
    const double divisor = positive(complete_value(base, prices) / positive(base_points));
    versions_.push_back({std::move(base), divisor});
}
const BasketIndex::Version& BasketIndex::version(int trading_day) const {
    auto next = std::upper_bound(versions_.begin(), versions_.end(), trading_day,
        [](int day, const Version& row){ return day < row.composition.effective_day; });
    if (next == versions_.begin()) throw std::out_of_range("basket had no composition on that date");
    return *std::prev(next);
}
double BasketIndex::divisor(int trading_day) const { return version(trading_day).divisor; }
BasketPoint BasketIndex::at(const BasketPrices& prices) const {
    const auto& active = version(prices.trading_day);
    auto point = basket_value(active.composition, prices);
    if (point.value) {
        *point.value /= active.divisor;
        if (!std::isfinite(*point.value)) throw std::overflow_error("basket level overflow");
    }
    return point;
}
void BasketIndex::rebalance(BasketComposition next, const BasketPrices& before, const BasketPrices& after) {
    valid_composition(next);
    const auto& previous = versions_.back();
    if (next.effective_day <= previous.composition.effective_day || next.effective_day != after.trading_day ||
        after.trading_day != before.trading_day || before.as_of != after.as_of || next.currency != previous.composition.currency)
        throw std::invalid_argument("invalid rebalance effective time or currency");
    const double old_value = complete_value(previous.composition, before);
    const double next_value = complete_value(next, after);
    const double adjusted = positive(previous.divisor * (next_value / old_value));
    versions_.push_back({std::move(next), adjusted});
}
} // namespace stock
