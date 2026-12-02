#pragma once

#include "stock/runtime.hpp"

namespace stock {

struct MarketQuery {
    SeriesKey raw;
    PriceAdjustment adjustment = PriceAdjustment::Forward;
    CalendarPeriod period = CalendarPeriod::Day;
    std::string factor_source, anchor;
    unsigned output_scale = 4;
    std::vector<IndicatorSpec> formulas;
    std::optional<std::uint64_t> version;
};

// Install a complete cumulative affine factor set for one source, security and anchor.
// Importing a corrected set creates a new warehouse commit if its contents changed.
std::uint64_t import_factors(Store &store, std::string_view json);

// Read raw bars, exchange calendar and factors at one warehouse revision. Adjust
// the input slices first, then aggregate and evaluate all requested indicators.
Frame derive_market_frame(const Store &store, const MarketQuery &);

} // namespace stock
