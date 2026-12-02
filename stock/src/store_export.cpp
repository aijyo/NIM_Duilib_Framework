#include "stock/store.hpp"
#include <stdexcept>

namespace stock {
namespace {
std::string csv(std::string_view text) {
    std::string out(1, '"');
    for (char c : text) {
        out += c;
        if (c == '"')
            out += c;
    }
    out += '"';
    return out;
}
void checked(const std::ostream &out) {
    if (!out)
        throw std::runtime_error("stock store: export stream write failed");
}
const char *state_name(PointState s) {
    switch (s) {
    case PointState::Final:
        return "final";
    case PointState::Forming:
        return "forming";
    case PointState::Halted:
        return "halted";
    case PointState::Placeholder:
        return "placeholder";
    }
    throw std::invalid_argument("invalid point state");
}
} // namespace
void write_bars_csv(std::ostream &out, const Snapshot &s) {
    if (s.key.dataset != Dataset::Bars && s.key.dataset != Dataset::Minutes)
        throw std::invalid_argument("bar CSV requires bars or minutes");
    out << "source,instrument,series,commit,data_version,utc_us,trading_day,session,state,open,high,low,"
           "close,previous_close,volume,amount,turnover_rate,average\r\n";
    const auto prefix = csv(s.key.source) + "," + csv(s.key.instrument) + "," + csv(encode_key(s.key)) + "," +
                        std::to_string(s.version) + "," + std::to_string(s.data_version) + ",";
    for (const auto &bar : s.bars) {
        out << prefix << std::to_string(bar.time) << ',' << std::to_string(bar.trading_day) << ','
            << csv(bar.session) << ',' << state_name(bar.state);
        for (const auto *field : {&bar.open, &bar.high, &bar.low, &bar.close, &bar.previous_close,
                                  &bar.volume, &bar.amount, &bar.turnover_rate, &bar.average}) {
            out << ',';
            if (*field)
                out << (*field)->str();
        }
        out << "\r\n";
    }
    checked(out);
}
void write_snapshot_jsonl(std::ostream &out, const Snapshot &s) {
    out << "{\"format\":\"stock.snapshot\",\"v\":1,\"key\":" << encode_key(s.key) << ",\"version\":\""
        << std::to_string(s.version) << "\",\"data_version\":\"" << std::to_string(s.data_version)
        << "\",\"time_unit\":\"utc_us\",\"needs_baseline\":" << (s.needs_baseline ? "true" : "false");
    if (s.watermark)
        out << ",\"watermark\":\"" << std::to_string(*s.watermark) << '"';
    out << "}\n";
    if (!s.coverage.empty()) {
        Event c;
        c.key = s.key;
        c.kind = EventKind::Gap;
        c.coverage = s.coverage;
        out << encode_event(c) << '\n';
    }
    // Use one canonical domain event per row. A consumer can process large output incrementally.
    Event e;
    e.key = s.key;
    e.kind = EventKind::Snapshot;
    for (const auto &b : s.bars) {
        e.bars = {b};
        out << encode_event(e) << '\n';
    }
    for (const auto &q : s.quotes) {
        e.quote = q;
        out << encode_event(e) << '\n';
    }
    for (const auto &t : s.trades) {
        e.trades = {t};
        out << encode_event(e) << '\n';
    }
    if (s.book) {
        e.kind = EventKind::BookSnapshot;
        e.book = *s.book;
        e.sequence = s.watermark;
        out << encode_event(e) << '\n';
    }
    checked(out);
}
} // namespace stock
