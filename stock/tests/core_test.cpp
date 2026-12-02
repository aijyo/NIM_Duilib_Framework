#include "stock/core.hpp"
#include <limits>
#include <stdexcept>

using namespace stock;
namespace {
void check(bool value) {
    if (!value)
        throw std::runtime_error("core contract failed");
}
template <class F> void rejected(F run) {
    try {
        run();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("expected rejection");
}
} // namespace
int main() {
    for (const char *s : {"0", "-0.0001", "12.345800", "9223372036854775807", "-9223372036854775808"})
        check(Decimal::parse(s).str() == s);
    for (const char *bad :
         {"", ".1", "1.", "1.0.0", "9223372036854775808", "-9223372036854775809", "0.0000000000000000001"})
        rejected([&] { Decimal::parse(bad); });
    check(compare(Decimal::parse("1.20"), Decimal::parse("1.2")) == 0);
    check(compare(Decimal::parse("-0.0000010"), Decimal::parse("-0.0000009")) < 0);
    check(compare(Decimal::parse("9223372036854775807"), Decimal::parse("9.223372036854775807")) > 0);
    constexpr Time m = 60000000;
    Calendar calendar("X", "2024",
                      {{20240308, "am", 0, 120 * m, -300},
                       {20240308, "pm", 180 * m, 300 * m, -300},
                       {20240311, "short", 400 * m, 460 * m, -240}});
    check(calendar.at(120 * m) == nullptr && calendar.at(460 * m) == nullptr);
    check(calendar.trading_minute(182 * m) == 122 && calendar.trading_minute(401 * m) == 1);
    check(decode_calendar(encode_calendar(calendar)).at(401 * m)->utc_offset_minutes == -240);
    rejected([&] { Calendar c("x", "1", {{20240230, "am", 0, m, 0}}); });
    rejected([&] { Calendar c("x", "1", {{20240229, "am", 0, 2 * m, 0}, {20240229, "b", m, 3 * m, 0}}); });
    Catalog master;
    Instrument a{"US.A", "US", "A", "Alpha", "equity", "USD", "shares", "America/New_York", "X"};
    auto b = a;
    b.id = "HK.A";
    b.market = "HK";
    master.add(a);
    master.add(b);
    master.bind({"vendor", "ONE", "US.A", 0, 100});
    master.bind({"vendor", "ONE", "HK.A", 100, 200});
    check(master.resolve("vendor", "ONE", 99)->id == "US.A" &&
          master.resolve("vendor", "ONE", 100)->id == "HK.A");
    check(master.search("Alpha").size() == 2 && !master.resolve("vendor", "ONE", 200));
    rejected([&] { master.bind({"vendor", "ONE", "HK.A", 90, 105}); });
    SeriesKey key{"demo", "HK.A", Dataset::Quote, "tick"};
    Event e;
    e.key = key;
    e.kind = EventKind::QuotePatch;
    e.sequence = std::numeric_limits<std::uint64_t>::max();
    e.quote = {
        42,
        {{"previous_close", std::nullopt}, {"price", Decimal::parse("2.35000")}, {"volume", Decimal{0, 0}}},
        20240229};
    auto r = decode_event(encode_event(e));
    check(r.quote.fields.size() == 3 && !r.quote.fields.at("previous_close") &&
          r.quote.fields.at("volume")->units == 0);
    check(r.quote.fields.at("price")->str() == "2.35000" && r.sequence == e.sequence &&
          r.quote.trading_day == 20240229);
    rejected([&] { decode_event("{\"v\":2}"); });
}
