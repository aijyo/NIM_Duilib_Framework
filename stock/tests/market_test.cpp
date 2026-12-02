#include "stock/market.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace stock;
constexpr Time minute = 60000000;
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
template <class F> void reject(F test) {
    try {
        test();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("expected rejection");
}
std::string factors(Time effective, const std::string &multiplier = "0.5", const std::string &offset = "0") {
    return R"({"format":"stock.factors","v":1,"source":"events","instrument":"I","anchor":"fixed-1","factors":[{"id":"split","effective":")" +
           std::to_string(effective) + R"(","forward_multiplier":")" + multiplier +
           R"(","forward_offset":")" + offset + R"(","backward_multiplier":"2","backward_offset":"1"}]})";
}
Bar bar(Time label, int day, int open, int high, int low, int close) {
    Bar b;
    b.time = label;
    b.trading_day = day;
    b.open = Decimal{open, 0};
    b.high = Decimal{high, 0};
    b.low = Decimal{low, 0};
    b.close = Decimal{close, 0};
    b.volume = Decimal{100, 0};
    b.amount = Decimal{2000, 0};
    return b;
}
void tests() {
    auto store = Store::memory();
    store->put_instrument({"I", "M", "I", "Synthetic", "equity", "USD", "shares", "UTC", "cal", {1, 0}});
    store->put_calendar(Calendar("cal", "test-a",
                                 {{20250106, "am", 10 * minute, 11 * minute, 0},
                                  {20250106, "pm", 12 * minute, 13 * minute, 0},
                                  {20250107, "am", 20 * minute, 21 * minute, 0},
                                  {20250107, "pm", 22 * minute, 23 * minute, 0}}));
    Event e;
    e.key = {"provider", "I"};
    e.kind = EventKind::Snapshot;
    auto first = bar(8 * minute, 20250106, 20, 26, 18, 24),
         second = bar(18 * minute, 20250107, 12, 14, 11, 13);
    second.previous_close = Decimal{24, 0};
    e.bars = {first, second};
    store->commit({e});
    MarketQuery q;
    q.raw = e.key;
    q.factor_source = "events";
    q.anchor = "fixed-1";
    q.output_scale = 2;
    q.formulas = {{"SMA", {2}}};
    reject([&] { derive_market_frame(*store, q); });
    auto v1 = import_factors(*store, factors(20 * minute));
    auto daily = derive_market_frame(*store, q);
    require(daily.version == v1 && daily.data_version == v1 && daily.bars.size() == 2,
            "unbound derived snapshot");
    require(daily.key.period == "1d" && daily.key.adjustment == "forward" &&
                daily.provenance.at("calendar_version") == "test-a",
            "derived identity");
    require(daily.bars[0].time == 10 * minute && daily.bars[0].close->str() == "12.00" &&
                daily.bars[1].close->str() == "13.00",
            "used bar label rather than its trading-day price interval");
    require(daily.bars[1].previous_close->str() == "12.00" && *daily.indicators.at(0).values[1] == 12.5,
            "previous-close factor or SMA");
    q.period = CalendarPeriod::Week;
    auto week = derive_market_frame(*store, q);
    auto w = week.bars.at(0);
    require(week.bars.size() == 1 && w.open->str() == "10.00" && w.close->str() == "13.00" &&
                w.high->str() == "14.00" && w.low->str() == "9.00" && w.volume->units == 200 &&
                w.amount->units == 4000,
            "adjust each daily slice before weekly extrema and volume");
    q.period = CalendarPeriod::Month;
    require(derive_market_frame(*store, q).bars[0].high == w.high, "monthly aggregation");
    q.adjustment = PriceAdjustment::Backward;
    q.period = CalendarPeriod::Day;
    auto backwards = derive_market_frame(*store, q);
    require(backwards.bars[0].close->str() == "24.00" && backwards.bars[1].close->str() == "27.00" &&
                backwards.bars[1].previous_close->str() == "24.00",
            "backward transform or previous close");
    auto v2 = import_factors(*store, factors(20 * minute, "0.25", "1"));
    require(v2 > v1, "factor revision failed to advance warehouse");
    q.adjustment = PriceAdjustment::Forward;
    require(derive_market_frame(*store, q).bars[0].close->str() == "7.00",
            "factor revision did not change output");
    q.version = v1;
    require(derive_market_frame(*store, q).bars[0].close->str() == "12.00",
            "earlier factor version overwritten");
    q.version.reset();
    auto unchanged = store->version();
    reject([&] { import_factors(*store, factors(20 * minute, "0")); });
    require(store->version() == unchanged, "invalid factors partially imported");
    auto twice = q;
    twice.raw = daily.key;
    reject([&] { derive_market_frame(*store, twice); });
    auto same_input = q;
    same_input.output_scale = 3;
    require(derive_market_frame(*store, same_input).key != derive_market_frame(*store, q).key,
            "derived scale identity collision");
    std::ostringstream export_stream;
    write_analysis_jsonl(export_stream, daily, 0, 30 * minute);
    require(export_stream.str().find("raw_series") != std::string::npos,
            "source lineage omitted from export");

    // A weekly aggregate straddles Tuesday's split and cannot be adjusted as one bar.
    auto coarse = e;
    coarse.key.period = "1w";
    coarse.bars = {first};
    store->commit({coarse});
    auto weekly_input = q;
    weekly_input.raw = coarse.key;
    weekly_input.period = CalendarPeriod::Week;
    reject([&] { derive_market_frame(*store, weekly_input); });
    auto sparse = e;
    sparse.key.source = "sparse";
    sparse.bars = {first};
    store->commit({sparse});
    auto sparse_query = q;
    sparse_query.raw = sparse.key;
    sparse_query.period = CalendarPeriod::Week;
    reject([&] { derive_market_frame(*store, sparse_query); });
    // When a factor takes effect during lunch, daily OHLC is insufficient; both sessions are needed.
    import_factors(*store, factors(12 * minute));
    reject([&] { derive_market_frame(*store, q); });
    auto minutes = e;
    minutes.key.period = "1m";
    minutes.bars = {bar(10 * minute, 20250106, 20, 26, 18, 24), bar(12 * minute, 20250106, 12, 14, 11, 13)};
    store->commit({minutes});
    auto minute_query = q;
    minute_query.raw = minutes.key;
    auto day_from_minutes = derive_market_frame(*store, minute_query);
    require(day_from_minutes.bars[0].open->str() == "10.00" &&
                day_from_minutes.bars[0].high->str() == "14.00",
            "intraday split not adjusted before daily composition");
    auto empty =
        R"({"format":"stock.factors","v":1,"source":"events","instrument":"I","anchor":"empty","factors":[]})";
    import_factors(*store, empty);
    q.anchor = "empty";
    require(derive_market_frame(*store, q).bars[0].close->str() == "24.00",
            "confirmed empty factor set not identity");
    Event hole;
    hole.key = q.raw;
    hole.kind = EventKind::Gap;
    hole.coverage = {{11 * minute - 1, 11 * minute, CoverageKind::Gap}};
    store->commit({hole});
    auto incomplete = derive_market_frame(*store, q);
    require(incomplete.bars[0].state == PointState::Placeholder && !incomplete.bars[0].close &&
                !incomplete.indicators[0].values[1],
            "derived SMA crossed an incomplete trading session");
}
} // namespace
int main() {
    try {
        tests();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
