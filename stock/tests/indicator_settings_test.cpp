#include "../examples/indicator_settings.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using stock_example::IndicatorPane;
using stock_example::IndicatorSettings;
constexpr auto main_chart = IndicatorPane::Main;
constexpr auto sub_chart = IndicatorPane::Secondary;

void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

void compare_with_calculator() {
    std::vector<stock::Bar> bars;
    for (int i = 0; i < 64; ++i) {
        stock::Bar b;
        const stock::Decimal price{1000 + i * 2 + (i % 4) * 9, 2};
        b.time = i;
        b.close = price;
        b.high = stock::Decimal{price.units + 5, 2};
        b.low = stock::Decimal{price.units - 6, 2};
        b.volume = stock::Decimal{100 + i, 0};
        bars.push_back(b);
    }
    IndicatorSettings settings;
    for (const auto &main : settings.choices(main_chart)) {
        for (const auto &secondary : settings.choices(sub_chart)) {
            settings.select(main_chart, main);
            settings.select(sub_chart, secondary);
            const auto legend = settings.legend();
            std::size_t index = 0;
            for (const auto &spec : settings.specs()) {
                const auto lines = stock::evaluate(bars, spec);
                const auto defaults = stock::evaluate(bars, {spec.name, {}});
                check(lines.size() == defaults.size(), "formula output count differs");
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    const auto &field = legend.at(index++);
                    check(lines[i].values == defaults[i].values, "editor and calculator defaults differ");
                    check(lines[i].name == field.field && field.formula == spec.name, "wrong output mapping");
                    check(field.pane == (spec.name == main ? main_chart : sub_chart), "wrong legend pane");
                    check(field.histogram == (field.field == "MACD" || field.field == "VOL"), "wrong glyph");
                    check((field.color >> 24) == 255, "invisible legend color");
                }
            }
            check(index == legend.size(), "legend has extra fields");
        }
    }
}

void edit_and_switch() {
    IndicatorSettings s;
    check(s.selected(main_chart) == "SMA" && s.selected(sub_chart) == "VOL", "initial chart choices");
    check(!s.select(main_chart, "SMA") && s.fields(sub_chart).empty(), "initial parameters or no-op");
    check(s.apply_text(main_chart, L"8").empty(), "SMA valid edit rejected");
    s.select(main_chart, "BOLL");
    check(s.fields(main_chart).at(1).label == L"标准差倍数", "BOLL width label");
    check(s.apply_text(main_chart, L" \t13， 3　").empty(), "Chinese separator or whitespace");
    for (const auto *text : {L"0,2", L"3,-1", L"4,1.5", L"13,", L"13", L",", L"3,2,5", L"1,10001",
                             L"1234567890123456789,1", L"∞,2"}) {
        check(!s.apply_text(main_chart, text).empty(), "invalid parameters accepted");
        check(s.parameter_text(main_chart) == L"13, 3", "rejected edit changed values");
    }
    s.select(sub_chart, "MACD");
    check(!s.apply_text(sub_chart, L"12,12,9").empty() && !s.apply_text(sub_chart, L"20,12,9").empty(),
          "MACD period order accepted");
    check(s.apply_text(sub_chart, L"1,10000,10000").empty(), "inclusive editor bounds");
    auto macd = s.specs().back();
    check(macd.periods == std::vector<int>({1, 10000, 10000}), "runtime did not get applied periods");
    s.select(sub_chart, "KDJ");
    check(s.apply_text(sub_chart, L"7,4,3").empty(), "KDJ edit failed");
    s.select(sub_chart, "VOL");
    check(s.apply_text(sub_chart, L" ").empty() && !s.apply_text(sub_chart, L"1").empty(),
          "parameterless VOL");
    s.select(sub_chart, "MACD");
    check(s.specs().back().periods == macd.periods, "MACD settings lost on switch");
    s.select(main_chart, "NONE");
    check(s.specs().size() == 1 && s.legend().size() == 3 && s.parameter_text(main_chart).empty(),
          "hidden main still calculated");
    s.select(main_chart, "SMA");
    check(s.parameter_text(main_chart) == L"8", "SMA settings leaked across formulas");
    s.select(main_chart, "BOLL");
    check(s.parameter_text(main_chart) == L"13, 3", "BOLL changes not remembered");
    try {
        s.select(sub_chart, "NONE");
        throw std::runtime_error("secondary accepted NONE");
    } catch (const std::invalid_argument &) {
    }
    check(s.selected(sub_chart) == "MACD", "invalid selection changed state");
}
} // namespace
int main() {
    try {
        edit_and_switch();
        compare_with_calculator();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
