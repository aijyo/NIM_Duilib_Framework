#include "stock/calc.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace stock;
void check(bool value, const char* detail) { if (!value) throw std::runtime_error(detail); }
template<class F> void must_fail(F f, const char* detail) {
    try { f(); } catch (const std::exception&) { return; }
    throw std::runtime_error(detail);
}
void near(std::optional<double> actual, double expected) {
    check(actual && std::abs(*actual - expected) < 1e-9, "wrong numeric result");
}
Decimal n(std::int64_t value) { return {value, 0}; }
Bar sample(Time t, int close, int day = 20240102) {
    Bar b;
    b.time = t; b.trading_day = day; b.open = b.close = n(close);
    b.low = n(close - 1); b.high = n(close + 1);
    b.volume = n(2); b.amount = n(close * 2); b.session = "AM";
    return b;
}
void indicators() {
    std::vector<Bar> bars{sample(1, 10), sample(2, 11), sample(3, 12)};
    auto ma = evaluate(bars, {"SMA", {2}});
    check(!ma[0].values[0], "SMA warmup"); near(ma[0].values[1], 10.5); near(ma[0].values[2], 11.5);
    bars[1] = sample(2, 12);
    ma = evaluate(bars, {"SMA", {2}});
    near(ma[0].values[1], 11); near(ma[0].values[2], 12);
    bars.insert(bars.begin(), sample(0, 9));
    ma = evaluate(bars, {"SMA", {2}});
    near(ma[0].values[1], 9.5); near(ma[0].values[2], 11); near(ma[0].values[3], 12);
    std::vector<Bar> ramp{sample(1, 1), sample(2, 2), sample(3, 3), sample(4, 4), sample(5, 5)};
    auto ema = evaluate(ramp, {"EMA", {3}})[0].values;
    check(!ema[1], "EMA seed"); near(ema[2], 2); near(ema[4], 4);
    const auto macd = evaluate(ramp, {"MACD", {2, 3, 2}});
    near(macd[0].values[2], 0.5); check(!macd[1].values[2], "MACD signal warmup");
    near(macd[1].values[3], 0.5); near(macd[2].values[3], 0);
    auto rsi = evaluate(ramp, {"RSI", {2}})[0].values;
    check(!rsi[1], "RSI changes warmup"); near(rsi[2], 100);
    ramp[3] = sample(4, 2);
    near(evaluate(ramp, {"RSI", {2}})[0].values[3], 50);
    auto boll = evaluate(ramp, {"BOLL", {3, 2}});
    near(boll[0].values[2], 2); near(boll[1].values[2], 2 + 2 * std::sqrt(2.0 / 3));
    near(boll[2].values[2], 2 - 2 * std::sqrt(2.0 / 3));
    auto kdj = evaluate(ramp, {"KDJ", {2, 2, 2}});
    near(kdj[0].values[1], (50 + 200.0 / 3) / 2);
    near(kdj[1].values[1], (50 + *kdj[0].values[1]) / 2);
    near(kdj[2].values[1], 3 * *kdj[0].values[1] - 2 * *kdj[1].values[1]);
    ramp[1].state = PointState::Halted;
    ema = evaluate(ramp, {"EMA", {2}})[0].values;
    check(!ema[1] && !ema[2], "halt resets EMA"); near(ema[3], 2.5);
    ramp[2].volume = n(0); ramp[2].close.reset();
    near(evaluate(ramp, {"VOL", {}})[0].values[2], 0);
    must_fail([&]{ evaluate(ramp, {"MACD", {12, 12, 1}}); }, "accepted invalid MACD");
    must_fail([&]{ evaluate(ramp, {"BOLL", {-1, 2}}); }, "accepted invalid BOLL");
    must_fail([&]{ evaluate(ramp, {"CUSTOM", {}}); }, "accepted unknown formula");
}
void incremental() {
    std::vector<Bar> original;
    for (int i = 0; i < 1700; ++i) {
        auto point = sample(i, 250 + (i % 61) - (i % 17));
        if (i == 150 || i == 1477) point.state = PointState::Placeholder;
        original.push_back(point);
    }
    for (const auto* name : {"SMA", "EMA", "MACD", "RSI", "KDJ", "BOLL", "VOL"}) {
        auto bars = original;
        IndicatorCalculator calc({name, {}});
        auto same = [&](std::size_t changed) {
            const auto reference = evaluate(bars, {name, {}});
            const auto& incremental = calc.update(bars, changed);
            for (std::size_t i = 0; i < reference.size(); ++i)
                check(reference[i].values == incremental[i].values, "incremental changed numerical result");
        };
        same(0);
        bars[1112] = sample(1112, 188); same(1112); same(1112);
        bars.push_back(sample(1700, 320)); same(1700);
        bars.resize(1024); same(1024);
        bars.push_back(sample(1024, 321)); same(1024);
        bars.insert(bars.begin(), sample(-1, 190)); same(0);
        bars.clear(); same(0);
    }
}
void daily_calculations() {
    auto q = quote_change(n(12), {}, n(1), Decimal::parse("0.07"));
    near(q.ratio, 0.07); check(q.amount_origin == ValueOrigin::Provider, "lost upstream value");
    q = quote_change(n(12), {});
    check(!q.ratio && !q.amount, "absent previous close");
    q = quote_change(n(12), n(0));
    check(!q.ratio && q.amount == n(12), "zero previous close");
    q = quote_change(Decimal::parse("9007199254740993"), Decimal::parse("9007199254740992"));
    check(q.amount == n(1), "lost fixed-point difference");
    std::vector<Bar> bars{sample(1,10), sample(2,13), sample(3,17), sample(4,6,20240103)};
    bars[1].volume = n(1); bars[1].amount = n(13);
    bars[2].volume = n(0); bars[2].amount = n(0); bars[2].average = n(33);
    auto average = intraday_average(bars, AverageMethod::VolumeWeighted);
    near(average[0], 10); near(average[1], 11); near(average[2], 11); near(average[3], 6);
    near(intraday_average(bars, AverageMethod::ArithmeticClose)[1], 11.5);
    near(intraday_average(bars, AverageMethod::Source)[2], 33);
    bars[1].state = PointState::Placeholder;
    average = intraday_average(bars, AverageMethod::VolumeWeighted);
    check(!average[1] && !average[2], "partial VWAP leaked through gap"); near(average[3], 6);
    const std::array<int,5> days{20240102,20240103,20240104,20240105,20240108};
    std::map<TradingMinute,Decimal> history;
    const TradingMinute current{20240109, "AM", 3};
    for (auto day : days) history[{day,"AM",3}] = n(1000);
    near(minute_volume_ratio(current, n(1020), days, history).value, 1.02);
    near(minute_volume_ratio(current, n(220000), days, history).value, 220);
    near(minute_volume_ratio(current, n(0), days, history).value, 0);
    check(minute_volume_ratio(current, {}, days, history).status == RatioStatus::MissingVolume, "missing numerator");
    history.erase({days.back(),"AM",3}); history[{days.back(),"PM",3}] = n(1000);
    check(minute_volume_ratio(current, n(10), days, history).status == RatioStatus::MissingHistory, "wrong session matched");
    for (auto day : days) history[{day,"AM",3}] = n(0);
    check(minute_volume_ratio(current, n(10), days, history).status == RatioStatus::ZeroBaseline, "zero denominator");
}
void adjustments_and_aggregation() {
    const std::vector<AdjustmentFactor> events{{2, Decimal::parse("0.5"), Decimal::parse("0.125"), n(2), Decimal::parse("-0.25")}};
    auto raw = sample(1, 12); raw.previous_close = n(10);
    auto forward = adjust_raw_bar(raw, events, PriceAdjustment::Forward, 3, 0);
    check(forward.close == Decimal::parse("6.125") && forward.previous_close == Decimal::parse("5.125"), "forward affine factors");
    raw.time = 2;
    forward = adjust_raw_bar(raw, events, PriceAdjustment::Forward, 3, 1);
    check(forward.close == n(12) && forward.previous_close == Decimal::parse("5.125"), "ex-date previous close");
    auto back = adjust_raw_bar(raw, events, PriceAdjustment::Backward, 1);
    check(back.close == Decimal::parse("23.8") && !back.previous_close, "backward boundary and rounding");
    auto signed_price = sample(1, 0); signed_price.close = Decimal::parse("-12.35");
    check(adjust_raw_bar(signed_price, {}, PriceAdjustment::Forward, 1).close == Decimal::parse("-12.4"), "negative rounding");
    signed_price.close = Decimal::parse("-9223372036854775808");
    check(adjust_raw_bar(signed_price, {}, PriceAdjustment::Forward, 0).close == signed_price.close, "lost INT64_MIN");
    must_fail([&]{ adjust_raw_bar(signed_price, {}, PriceAdjustment::Forward, 1); }, "unchecked overflow");
    SeriesKey key; key.adjustment = "forward";
    must_fail([&]{ adjust_raw_series(key, {raw}, events, PriceAdjustment::Forward, 2); }, "adjusted twice");
    key.adjustment = "raw";
    std::vector<Bar> bars{sample(1,12), sample(2,8)};
    auto adjusted = adjust_raw_series(key, bars, events, PriceAdjustment::Forward, 3);
    auto combine = [](const Bar&) { return BarBucket{0, 20240102,"regular"}; };
    auto joined = aggregate_bars(adjusted, combine).front();
    check(joined.open == Decimal::parse("6.125") && joined.close == n(8) &&
          joined.high == n(9) && joined.low == Decimal::parse("5.625") && joined.volume == n(4), "adjust then aggregate");
    bars[0].volume = Decimal::parse("90071992547409.93"); bars[1].volume = Decimal::parse("0.07");
    check(aggregate_bars(bars, combine)[0].volume == Decimal::parse("90071992547410.00"), "inexact volume sum");
    bars[1].amount.reset(); check(!aggregate_bars(bars, combine)[0].amount, "unknown amount concealed");
    bars[1].state = PointState::Placeholder;
    check(aggregate_bars(bars, combine)[0].state == PointState::Placeholder, "incomplete bucket");
    const Time m = 60000000;
    Calendar calendar("TEST","1",{{20240105,"AM",0,3*m,0},{20240105,"PM",10*m,12*m,0},
                                  {20240108,"AM",20*m,22*m,0}});
    auto t0=sample(0,3,20240105), t1=sample(m,5,20240105), t2=sample(10*m,8,20240105), t3=sample(20*m,2,20240108);
    t2.session="PM";
    auto intra=aggregate_minutes({t0,t1,t2,t3},calendar,5);
    check(intra.size()==3 && intra[1].time==10*m && intra[0].close==n(5), "crossed midday break");
    check(trading_minute_at(calendar,10*m).ordinal==3, "post-break ordinal includes lunch break");
    must_fail([&]{trading_minute_at(calendar,3*m);}, "accepted exclusive session end");
    auto weekly=aggregate_calendar_bars({t0,t1,t2,t3},calendar,CalendarPeriod::Week);
    check(weekly.size()==2 && weekly[0].close==n(8) && weekly[1].time==20*m, "Monday weekly boundary");
    auto monthly=aggregate_calendar_bars({t0,t1,t2,t3},calendar,CalendarPeriod::Month);
    check(monthly.size()==1 && monthly.front().volume==n(8), "monthly bucket");
}
void basket() {
    BasketComposition initial{20240102, "CNY", {{"A", n(100)}, {"B", n(50)}}};
    BasketPrices prices{1,20240102,"CNY",{{"A",n(10)},{"B",n(20)}}};
    BasketIndex basket(initial, prices, 1000);
    near(basket.at(prices).value,1000); near(basket.divisor(20240102),2);
    prices.prices["A"]=n(11); near(basket.at(prices).value,1050);
    auto split=initial; split.effective_day=20240103; split.members[0].shares=n(200);
    prices.as_of=2; prices.trading_day=20240103;
    auto after=prices; after.prices["A"]=Decimal::parse("5.5");
    basket.rebalance(split,prices,after); near(basket.at(after).value,1050);
    auto swap=split; swap.effective_day=20240104; swap.members[1]={"C",n(50)};
    after.trading_day=20240104; after.as_of=3;
    auto next=after; next.prices.erase("B"); next.prices["C"]=n(9);
    basket.rebalance(swap,after,next); near(basket.at(next).value,1050);
    next.prices.erase("A");
    const auto missing=basket.at(next);
    check(!missing.value && missing.missing==std::vector<std::string>{"A"}, "incomplete index");
    prices.trading_day=20240102; near(basket.at(prices).value,1050);
    next.currency="USD"; must_fail([&]{ basket.at(next); }, "mixed basket currency");
}
}
int main() {
    try {
        indicators(); incremental(); daily_calculations(); adjustments_and_aggregation(); basket();
        std::cout << "stock_calc tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
