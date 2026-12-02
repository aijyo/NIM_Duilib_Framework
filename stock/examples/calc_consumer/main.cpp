#include <stock/calc.hpp>
#include <iostream>

int main() {
    std::vector<stock::Bar> bars;
    for (int price : {10, 12, 12}) {
        stock::Bar bar;
        bar.time = static_cast<stock::Time>(bars.size()) * 86400000000LL;
        bar.trading_day = 19700101 + static_cast<int>(bars.size());
        bar.close = stock::Decimal{price, 0};
        bars.push_back(bar);
    }
    const auto result = stock::evaluate(bars, {"SMA", {2}});
    for (const auto& value : result.at(0).values) {
        if (value) std::cout << *value << '\n';
        else std::cout << "null\n";
    }
    return result.at(0).values.back() == 12.0 ? 0 : 1;
}
