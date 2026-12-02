#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace stock {

using Time = std::int64_t; // UTC microseconds since Unix epoch.

struct Decimal {
    std::int64_t units = 0;
    std::uint8_t scale = 0;
    static Decimal parse(std::string_view text);
    std::string str() const;
    double value() const;
};
int compare(Decimal left, Decimal right);
bool operator==(Decimal left, Decimal right);
bool operator!=(Decimal left, Decimal right);

enum class Dataset { Bars, Minutes, Quote, Trades, Book };
enum class PointState { Final, Forming, Halted, Placeholder };
struct SeriesKey {
    std::string source, instrument;
    Dataset dataset = Dataset::Bars;
    std::string period = "1d", session = "regular", adjustment = "raw", anchor;
    auto tie() const {
        return std::tie(source, instrument, dataset, period, session, adjustment, anchor);
    }
};
inline bool operator<(const SeriesKey &a, const SeriesKey &b) {
    return a.tie() < b.tie();
}
inline bool operator==(const SeriesKey &a, const SeriesKey &b) {
    return a.tie() == b.tie();
}
inline bool operator!=(const SeriesKey &a, const SeriesKey &b) {
    return !(a == b);
}

struct Bar {
    Time time = 0;
    int trading_day = 0;
    std::optional<Decimal> open, high, low, close, previous_close, volume, amount, turnover_rate, average;
    PointState state = PointState::Final;
    std::string session;
};
// A missing key leaves the field unchanged, null withdraws it, a value assigns it.
using QuoteFields = std::map<std::string, std::optional<Decimal>>;
struct Quote {
    Time time = 0;
    QuoteFields fields;
    int trading_day = 0;
};
struct Trade {
    std::string id; // Source-scoped ID, prefixed with day/venue if the source recycles IDs.
    Time time = 0;
    int trading_day = 0;
    Decimal price, volume;
    std::string side;
};
struct Level {
    Decimal price, volume;
    std::optional<std::uint64_t> orders;
};
struct Book {
    Time time = 0;
    std::vector<Level> bids, asks; // Zero volume in a delta removes the price level.
};
enum class CoverageKind { Data, Empty, Gap, HistoryStart };
struct Coverage {
    Time begin = 0, end = 0;
    CoverageKind kind = CoverageKind::Data;
};
enum class EventKind { Snapshot, History, Upsert, QuotePatch, Trades, BookSnapshot, BookDelta, Gap };
struct Event {
    SeriesKey key;
    EventKind kind = EventKind::Upsert;
    std::string id;
    std::optional<std::uint64_t> sequence, revision;
    Time received_at = 0;
    std::vector<Bar> bars;
    Quote quote;
    std::vector<Trade> trades;
    Book book;
    std::vector<Coverage> coverage;
};
void validate(const Event &event);
std::string encode_key(const SeriesKey &);
SeriesKey decode_key(std::string_view);
std::string encode_event(const Event &);
Event decode_event(std::string_view);

struct Instrument {
    std::string id, market, symbol, name, type, currency, volume_unit, timezone, calendar;
    Decimal lot_size{1, 0};
};
struct Alias {
    std::string source, external_id, instrument;
    Time begin, end;
};
struct TradingSession {
    int trading_day = 0;
    std::string name;
    Time begin = 0, end = 0; // [begin,end)
    int utc_offset_minutes = 0;
};
class Calendar {
  public:
    Calendar(std::string id, std::string version, std::vector<TradingSession> sessions);
    const TradingSession *at(Time time) const;
    std::optional<int> trading_minute(Time time) const;
    const std::vector<TradingSession> &sessions() const {
        return sessions_;
    }
    const std::string &id() const {
        return id_;
    }
    const std::string &version() const {
        return version_;
    }

  private:
    std::string id_, version_;
    std::vector<TradingSession> sessions_;
};
class Catalog {
  public:
    void add(Instrument instrument);
    void bind(Alias alias);
    const Instrument *find(std::string_view id) const;
    const Instrument *resolve(std::string_view source, std::string_view external, Time as_of) const;
    std::vector<Instrument> search(std::string_view query) const;

  private:
    std::map<std::string, Instrument, std::less<>> instruments_;
    std::vector<Alias> aliases_;
};
std::string encode_calendar(const Calendar &);
Calendar decode_calendar(std::string_view);
std::string encode_instrument(const Instrument &);
Instrument decode_instrument(std::string_view);
} // namespace stock
