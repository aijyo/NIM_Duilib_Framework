#include "stock/market.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>

namespace stock {
namespace {
using Json = nlohmann::json;
using Factors = std::vector<AdjustmentFactor>;
constexpr const char *terms[] = {"forward_multiplier", "forward_offset", "backward_multiplier",
                                 "backward_offset"};
constexpr Time minute_us = 60000000;
const char *period_name(CalendarPeriod period) {
    switch (period) {
    case CalendarPeriod::Day:
        return "1d";
    case CalendarPeriod::Week:
        return "1w";
    case CalendarPeriod::Month:
        return "1mo";
    case CalendarPeriod::Quarter:
        return "1q";
    case CalendarPeriod::Year:
        return "1y";
    }
    throw std::invalid_argument("unsupported target period");
}
Time integer(std::string_view s) {
    Time value{};
    auto result = std::from_chars(s.data(), s.data() + s.size(), value);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size())
        throw std::invalid_argument("invalid integer timestamp or interval");
    return value;
}
std::string scope(const std::string &source, const std::string &anchor) {
    if (source.empty() || anchor.empty())
        throw std::invalid_argument("factor source and anchor are required");
    return Json::array({"stock.cumulative-affine/1", source, anchor}).dump();
}
Factors load_factors(const std::vector<CorporateActionRecord> &records) {
    bool manifest = false;
    Factors result;
    for (const auto &row : records) {
        if (row.type == "stock.factor-set.v1" && row.id == "@manifest") {
            manifest = true;
            continue;
        }
        if (row.type != "stock.cumulative-affine.v1" || row.terms.size() != 4)
            throw std::invalid_argument("unexpected record in factor set");
        result.push_back({row.effective, row.terms.at(terms[0]), row.terms.at(terms[1]),
                          row.terms.at(terms[2]), row.terms.at(terms[3])});
    }
    if (!manifest)
        throw std::invalid_argument("factor set unavailable for this source, instrument, anchor and commit");
    std::sort(result.begin(), result.end(),
              [](const auto &a, const auto &b) { return a.effective < b.effective; });
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto &f = result[i];
        if (f.forward_multiplier.units <= 0 || f.backward_multiplier.units <= 0 ||
            (i && f.effective == result[i - 1].effective))
            throw std::invalid_argument("nonpositive multiplier or duplicate factor effective time");
    }
    return result;
}
struct Span {
    Time begin, end;
    int first_day, last_day;
};
struct Days {
    std::map<int, Span> days;
    std::vector<Bar> opens;
    explicit Days(const Calendar &calendar) {
        for (const auto &session : calendar.sessions()) {
            auto inserted = days.emplace(session.trading_day, Span{session.begin, session.end,
                                                                   session.trading_day, session.trading_day});
            inserted.first->second.end = session.end;
            if (inserted.second) {
                Bar b;
                b.time = session.begin;
                b.trading_day = session.trading_day;
                opens.push_back(std::move(b));
            }
        }
    }
};
// Reuse the calculator's exchange-week/month grouping, including its holiday rules.
std::map<int, Span> period_spans(const Days &days, const Calendar &calendar, CalendarPeriod period) {
    const auto starts = aggregate_calendar_bars(days.opens, calendar, period);
    std::map<Time, Span> groups;
    for (const auto &opening : days.opens) {
        auto end = std::upper_bound(starts.begin(), starts.end(), opening.time,
                                    [](Time t, const Bar &row) { return t < row.time; });
        auto first = std::prev(end);
        const auto &day = days.days.at(opening.trading_day);
        auto it =
            groups.emplace(first->time, Span{first->time, day.end, first->trading_day, day.last_day}).first;
        it->second.end = day.end;
        it->second.last_day = day.last_day;
    }
    std::map<int, Span> result;
    for (const auto &day : days.opens)
        result.emplace(day.trading_day, std::prev(groups.upper_bound(day.time))->second);
    return result;
}
bool crosses(const Factors &factors, const Span &span) {
    auto next = std::upper_bound(factors.begin(), factors.end(), span.begin,
                                 [](Time t, const AdjustmentFactor &f) { return t < f.effective; });
    return next != factors.end() && next->effective < span.end;
}
Time minute_width(const SeriesKey &key) {
    if (key.period.size() < 2 || key.period.back() != 'm')
        return 0;
    auto count = integer(std::string_view(key.period).substr(0, key.period.size() - 1));
    if (count < 1 || count > 1440)
        throw std::invalid_argument("invalid input bar width");
    return count * minute_us;
}
Time interval_end(Time begin, Time width, Time limit) {
    if (begin > std::numeric_limits<Time>::max() - width)
        return limit;
    return (std::min)(begin + width, limit);
}
bool known_empty(const std::vector<Coverage> &coverage, Time begin, Time end) {
    auto next = std::find_if(coverage.begin(), coverage.end(), [&](const Coverage &c) {
        return c.kind == CoverageKind::Empty && c.begin <= begin && c.end >= end;
    });
    return next != coverage.end();
}
void mark_incomplete_periods(std::vector<Bar> &bars, const std::vector<Coverage> &coverage,
                             const Calendar &calendar, const std::map<int, Span> &targets) {
    auto gap = coverage.begin();
    std::map<Time, int> incomplete;
    for (const auto &session : calendar.sessions()) {
        while (gap != coverage.end() && (gap->kind != CoverageKind::Gap || gap->end <= session.begin))
            ++gap;
        if (gap == coverage.end())
            break;
        if (gap->begin < session.end) {
            const auto &target = targets.at(session.trading_day);
            incomplete.emplace(target.begin, target.first_day);
        }
    }
    if (incomplete.empty())
        return;
    // A missing trading interval invalidates that period's extrema and totals.
    // A fully absent period still supplies a blank time slot to recursive indicators.
    bars.erase(
        std::remove_if(bars.begin(), bars.end(), [&](const Bar &b) { return incomplete.count(b.time) != 0; }),
        bars.end());
    for (const auto &[time, day] : incomplete) {
        Bar blank;
        blank.time = time;
        blank.trading_day = day;
        blank.state = PointState::Placeholder;
        blank.session = "combined";
        bars.push_back(std::move(blank));
    }
    std::sort(bars.begin(), bars.end(), [](const Bar &a, const Bar &b) { return a.time < b.time; });
}
void insufficient() {
    throw std::domain_error("insufficient raw slices for corporate-action or calendar boundary");
}
} // namespace

std::uint64_t import_factors(Store &store, std::string_view text) {
    const auto j = Json::parse(text.begin(), text.end());
    if (j.at("format") != "stock.factors" || j.at("v") != 1)
        throw std::invalid_argument("unsupported factor format");
    const auto ns = scope(j.at("source"), j.at("anchor"));
    std::vector<CorporateActionRecord> records{{"@manifest", "stock.factor-set.v1", 0, {}}};
    for (const auto &row : j.at("factors").get_ref<const Json::array_t &>()) {
        CorporateActionRecord a;
        a.id = row.at("id").get<std::string>();
        a.type = "stock.cumulative-affine.v1";
        if (a.id.empty() || a.id == "@manifest")
            throw std::invalid_argument("invalid factor id");
        a.effective = integer(row.at("effective").get_ref<const std::string &>());
        for (const char *term : terms)
            a.terms.emplace(term, Decimal::parse(row.at(term).get_ref<const std::string &>()));
        records.push_back(std::move(a));
    }
    load_factors(records);
    return store.put_actions(ns, j.at("instrument"), std::move(records));
}

Frame derive_market_frame(const Store &store, const MarketQuery &q) {
    if (q.raw.adjustment != "raw" || (q.raw.dataset != Dataset::Bars && q.raw.dataset != Dataset::Minutes))
        throw std::invalid_argument("derive_market_frame requires raw price bars");
    if (q.adjustment != PriceAdjustment::Forward && q.adjustment != PriceAdjustment::Backward)
        throw std::invalid_argument("invalid price adjustment");
    const auto ns = scope(q.factor_source, q.anchor);
    auto raw = store.snapshot(q.raw, q.version);
    if (raw.needs_baseline)
        insufficient();
    auto security = store.instrument(q.raw.instrument, raw.version);
    if (!security)
        throw std::invalid_argument("instrument master unavailable at this commit");
    auto calendar = store.calendar(security->calendar, raw.version);
    if (!calendar)
        throw std::invalid_argument("instrument calendar unavailable at this commit");
    const auto factors = load_factors(store.actions(ns, q.raw.instrument, raw.version));
    Days days(*calendar);
    const auto targets = period_spans(days, *calendar, q.period);
    const auto width = minute_width(q.raw);
    const bool daily = q.raw.period == "1d";
    std::map<int, Span> source_periods;
    if (!width && !daily) {
        if ((q.raw.period == "1w" && q.period == CalendarPeriod::Day) ||
            (q.raw.period == "1mo" && (q.period == CalendarPeriod::Day || q.period == CalendarPeriod::Week)))
            throw std::domain_error("target period is finer than supplied input bars");
        if (q.raw.period == "1w")
            source_periods = period_spans(days, *calendar, CalendarPeriod::Week);
        else if (q.raw.period == "1mo")
            source_periods = period_spans(days, *calendar, CalendarPeriod::Month);
        else
            throw std::invalid_argument("unsupported source period; supply minute, day, week or month bars");
    }
    if (q.raw.dataset == Dataset::Minutes && !width)
        throw std::invalid_argument("minute series requires an intraday period");
    std::map<Time, Time> references;
    std::set<Time> available, affected;
    for (auto &b : raw.bars) {
        auto date = days.days.find(b.trading_day);
        if (date == days.days.end())
            throw std::invalid_argument("raw trading day absent from calendar");
        Span slice = date->second;
        if (width) {
            auto session = calendar->at(b.time);
            if (!session || session->trading_day != b.trading_day ||
                (!b.session.empty() && b.session != session->name) ||
                (static_cast<std::uint64_t>(b.time) - static_cast<std::uint64_t>(session->begin)) % width)
                throw std::invalid_argument("raw minute bar disagrees with session or alignment");
            slice.begin = b.time;
            slice.end = interval_end(b.time, width, session->end);
        } else if (!daily)
            slice = source_periods.at(b.trading_day);
        const auto &target = targets.at(b.trading_day);
        if (slice.begin < target.begin || slice.end > target.end || crosses(factors, slice))
            insufficient();
        if (crosses(factors, target))
            affected.insert(target.begin);
        if (b.state != PointState::Placeholder)
            available.insert(slice.begin);
        if (q.raw.dataset == Dataset::Minutes && b.state != PointState::Placeholder &&
            b.state != PointState::Halted && (!b.open || !b.high || !b.low || !b.close))
            throw std::domain_error("minute close without OHLC cannot reconstruct period extrema");
        b.time = slice.begin;
        b.trading_day = slice.first_day;
        auto prior = days.days.find(slice.first_day);
        if (prior != days.days.begin())
            references[b.time] = std::prev(prior)->second.end - 1;
    }
    // Periods containing a factor require an evidenced slice on both sides.
    // Empty coverage represents a verified no-trade interval; a missing page does not.
    for (const auto &session : calendar->sessions()) {
        if (!affected.count(targets.at(session.trading_day).begin))
            continue;
        if (std::any_of(raw.coverage.begin(), raw.coverage.end(), [&](const Coverage &c) {
                return c.kind == CoverageKind::Gap && c.begin < session.end && session.begin < c.end;
            }))
            insufficient();
        if (width) {
            for (Time start = session.begin; start < session.end;) {
                auto end = interval_end(start, width, session.end);
                if (!available.count(start) && !known_empty(raw.coverage, start, end))
                    insufficient();
                start = end;
            }
        } else {
            const auto &slice =
                daily ? days.days.at(session.trading_day) : source_periods.at(session.trading_day);
            if (!available.count(slice.begin) && !known_empty(raw.coverage, session.begin, session.end))
                insufficient();
        }
    }
    std::sort(raw.bars.begin(), raw.bars.end(), [](const Bar &a, const Bar &b) { return a.time < b.time; });
    const auto adjusted =
        adjust_raw_series(q.raw, raw.bars, factors, q.adjustment, q.output_scale, references);
    Frame frame;
    frame.key = q.raw;
    frame.key.dataset = Dataset::Bars;
    frame.key.period = period_name(q.period);
    frame.key.adjustment = q.adjustment == PriceAdjustment::Forward ? "forward" : "backward";
    frame.key.anchor = Json::array({q.anchor, q.factor_source, q.output_scale, q.raw.period,
                                    q.raw.dataset == Dataset::Bars ? "bars" : "minutes", q.raw.anchor})
                           .dump();
    frame.version = raw.version;
    frame.data_version = raw.version;
    frame.coverage = std::move(raw.coverage);
    frame.instrument = std::move(security);
    frame.bars = aggregate_calendar_bars(adjusted, *calendar, q.period);
    mark_incomplete_periods(frame.bars, frame.coverage, *calendar, targets);
    frame.formulas = q.formulas;
    for (const auto &formula : q.formulas) {
        auto lines = evaluate(frame.bars, formula);
        frame.indicators.insert(frame.indicators.end(), std::make_move_iterator(lines.begin()),
                                std::make_move_iterator(lines.end()));
    }
    frame.provenance = {{"raw_series", encode_key(q.raw)},
                        {"raw_data_version", std::to_string(raw.data_version)},
                        {"factor_source", q.factor_source},
                        {"factor_anchor", q.anchor},
                        {"calendar_id", calendar->id()},
                        {"calendar_version", calendar->version()},
                        {"output_scale", std::to_string(q.output_scale)},
                        {"volume_amount", "raw sums"},
                        {"derivation", "cumulative-affine/calendar/v1"}};
    return frame;
}
} // namespace stock
