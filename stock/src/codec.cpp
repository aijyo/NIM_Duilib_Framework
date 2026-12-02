#include "stock/core.hpp"
#include <nlohmann/json.hpp>
#include <charconv>
#include <stdexcept>

namespace stock {
namespace {
using Json = nlohmann::json;
template <typename Integer> Integer integer(const Json &j) {
    const auto &s = j.get_ref<const std::string &>();
    Integer n{};
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    if (result.ec != std::errc{} || result.ptr != s.data() + s.size())
        throw std::invalid_argument("invalid string integer");
    return n;
}
template <class Enum, size_t N> const char *label(Enum e, const char *const (&names)[N]) {
    auto i = static_cast<size_t>(e);
    if (i >= N)
        throw std::invalid_argument("invalid enum");
    return names[i];
}
template <class Enum, size_t N> Enum choice(const Json &j, const char *const (&names)[N]) {
    const auto &s = j.get_ref<const std::string &>();
    for (size_t i = 0; i < N; ++i)
        if (s == names[i])
            return static_cast<Enum>(i);
    throw std::invalid_argument("unknown enum: " + s);
}
constexpr const char *datasets[]{"bars", "minutes", "quote", "trades", "book"};
constexpr const char *states[]{"final", "forming", "halted", "placeholder"};
constexpr const char *kinds[]{"snapshot", "history",       "upsert",     "quote_patch",
                              "trades",   "book_snapshot", "book_delta", "gap"};
constexpr const char *coverages[]{"data", "empty", "gap", "history_start"};
Json key(const SeriesKey &k) {
    return {{"source", k.source}, {"instrument", k.instrument}, {"dataset", label(k.dataset, datasets)},
            {"period", k.period}, {"session", k.session},       {"adjustment", k.adjustment},
            {"anchor", k.anchor}};
}
SeriesKey read_key(const Json &j) {
    return {j.at("source"),
            j.at("instrument"),
            choice<Dataset>(j.at("dataset"), datasets),
            j.at("period"),
            j.at("session"),
            j.at("adjustment"),
            j.value("anchor", std::string{})};
}
Json number(const std::optional<Decimal> &v) {
    return v ? Json(v->str()) : Json(nullptr);
}
std::optional<Decimal> decimal(const Json &j) {
    return j.is_null() ? std::nullopt
                       : std::optional<Decimal>{Decimal::parse(j.get_ref<const std::string &>())};
}
using Field = std::optional<Decimal> Bar::*;
const std::pair<const char *, Field> fields[] = {{"open", &Bar::open},
                                                 {"high", &Bar::high},
                                                 {"low", &Bar::low},
                                                 {"close", &Bar::close},
                                                 {"previous_close", &Bar::previous_close},
                                                 {"volume", &Bar::volume},
                                                 {"amount", &Bar::amount},
                                                 {"turnover_rate", &Bar::turnover_rate},
                                                 {"average", &Bar::average}};
Json bar(const Bar &b) {
    Json j = {{"time", std::to_string(b.time)},
              {"day", b.trading_day},
              {"state", label(b.state, states)},
              {"session", b.session}};
    for (const auto &f : fields)
        if (b.*f.second)
            j[f.first] = number(b.*f.second);
    return j;
}
Bar read_bar(const Json &j) {
    Bar b;
    b.time = integer<Time>(j.at("time"));
    b.trading_day = j.at("day");
    b.state = choice<PointState>(j.at("state"), states);
    b.session = j.value("session", std::string{});
    for (const auto &f : fields)
        if (j.contains(f.first))
            b.*f.second = decimal(j.at(f.first));
    return b;
}
Json levels(const std::vector<Level> &source) {
    Json a = Json::array();
    for (const auto &l : source) {
        Json item = {{"price", l.price.str()}, {"volume", l.volume.str()}};
        if (l.orders)
            item["orders"] = std::to_string(*l.orders);
        a.push_back(std::move(item));
    }
    return a;
}
std::vector<Level> read_levels(const Json &a) {
    std::vector<Level> result;
    for (const auto &item : a.get_ref<const Json::array_t &>()) {
        Level l{Decimal::parse(item.at("price").get<std::string>()),
                Decimal::parse(item.at("volume").get<std::string>()),
                {}};
        if (item.contains("orders"))
            l.orders = integer<std::uint64_t>(item.at("orders"));
        result.push_back(l);
    }
    return result;
}
Json parse(std::string_view s) {
    return Json::parse(s.begin(), s.end());
}
} // namespace
std::string encode_key(const SeriesKey &k) {
    return key(k).dump();
}
SeriesKey decode_key(std::string_view text) {
    return read_key(parse(text));
}
std::string encode_event(const Event &e) {
    validate(e);
    Json j = {{"v", 1},
              {"kind", label(e.kind, kinds)},
              {"key", key(e.key)},
              {"id", e.id},
              {"received_at", std::to_string(e.received_at)}};
    if (e.sequence)
        j["sequence"] = std::to_string(*e.sequence);
    if (e.revision)
        j["revision"] = std::to_string(*e.revision);
    for (const auto &c : e.coverage)
        j["coverage"].push_back({{"begin", std::to_string(c.begin)},
                                 {"end", std::to_string(c.end)},
                                 {"kind", label(c.kind, coverages)}});
    if (e.kind != EventKind::Gap)
        switch (e.key.dataset) {
        case Dataset::Bars:
        case Dataset::Minutes:
            j["bars"] = Json::array();
            for (const auto &b : e.bars)
                j["bars"].push_back(bar(b));
            break;
        case Dataset::Quote: {
            Json values = Json::object();
            for (const auto &field : e.quote.fields)
                values[field.first] = number(field.second);
            j["quote"] = {{"time", std::to_string(e.quote.time)}, {"fields", std::move(values)}};
            if (e.quote.trading_day)
                j["quote"]["day"] = e.quote.trading_day;
            break;
        }
        case Dataset::Trades:
            j["trades"] = Json::array();
            for (const auto &t : e.trades)
                j["trades"].push_back({{"id", t.id},
                                       {"time", std::to_string(t.time)},
                                       {"day", t.trading_day},
                                       {"price", t.price.str()},
                                       {"volume", t.volume.str()},
                                       {"side", t.side}});
            break;
        case Dataset::Book:
            j["book"] = {{"time", std::to_string(e.book.time)},
                         {"bids", levels(e.book.bids)},
                         {"asks", levels(e.book.asks)}};
            break;
        }
    return j.dump();
}
Event decode_event(std::string_view text) {
    const Json j = parse(text);
    if (j.at("v") != 1)
        throw std::invalid_argument("unsupported event format version");
    Event e;
    e.key = read_key(j.at("key"));
    e.kind = choice<EventKind>(j.at("kind"), kinds);
    e.id = j.value("id", std::string{});
    if (j.contains("received_at"))
        e.received_at = integer<Time>(j.at("received_at"));
    if (j.contains("sequence"))
        e.sequence = integer<std::uint64_t>(j.at("sequence"));
    if (j.contains("revision"))
        e.revision = integer<std::uint64_t>(j.at("revision"));
    if (j.contains("coverage"))
        for (const auto &c : j.at("coverage").get_ref<const Json::array_t &>())
            e.coverage.push_back({integer<Time>(c.at("begin")), integer<Time>(c.at("end")),
                                  choice<CoverageKind>(c.at("kind"), coverages)});
    if (e.kind != EventKind::Gap)
        switch (e.key.dataset) {
        case Dataset::Bars:
        case Dataset::Minutes:
            for (const auto &b : j.at("bars").get_ref<const Json::array_t &>())
                e.bars.push_back(read_bar(b));
            break;
        case Dataset::Quote: {
            const auto &q = j.at("quote");
            e.quote.time = integer<Time>(q.at("time"));
            e.quote.trading_day = q.value("day", 0);
            for (const auto &field : q.at("fields").get_ref<const Json::object_t &>())
                e.quote.fields[field.first] = decimal(field.second);
            break;
        }
        case Dataset::Trades:
            for (const auto &t : j.at("trades").get_ref<const Json::array_t &>())
                e.trades.push_back({t.at("id"), integer<Time>(t.at("time")), t.at("day"),
                                    Decimal::parse(t.at("price").get<std::string>()),
                                    Decimal::parse(t.at("volume").get<std::string>()),
                                    t.value("side", std::string{})});
            break;
        case Dataset::Book: {
            const auto &b = j.at("book");
            e.book = {integer<Time>(b.at("time")), read_levels(b.at("bids")), read_levels(b.at("asks"))};
            break;
        }
        }
    validate(e);
    return e;
}
std::string encode_calendar(const Calendar &c) {
    Json j = {{"id", c.id()}, {"version", c.version()}, {"sessions", Json::array()}};
    for (const auto &s : c.sessions())
        j["sessions"].push_back({{"day", s.trading_day},
                                 {"name", s.name},
                                 {"begin", std::to_string(s.begin)},
                                 {"end", std::to_string(s.end)},
                                 {"offset", s.utc_offset_minutes}});
    return j.dump();
}
Calendar decode_calendar(std::string_view text) {
    auto j = parse(text);
    std::vector<TradingSession> sessions;
    for (const auto &s : j.at("sessions").get_ref<const Json::array_t &>())
        sessions.push_back({s.at("day"), s.at("name"), integer<Time>(s.at("begin")),
                            integer<Time>(s.at("end")), s.at("offset")});
    return Calendar(j.at("id"), j.at("version"), std::move(sessions));
}
std::string encode_instrument(const Instrument &i) {
    return Json{{"id", i.id},
                {"market", i.market},
                {"symbol", i.symbol},
                {"name", i.name},
                {"type", i.type},
                {"currency", i.currency},
                {"volume_unit", i.volume_unit},
                {"timezone", i.timezone},
                {"calendar", i.calendar},
                {"lot_size", i.lot_size.str()}}
        .dump();
}
Instrument decode_instrument(std::string_view text) {
    auto j = parse(text);
    return {j.at("id"),          j.at("market"),
            j.at("symbol"),      j.at("name"),
            j.at("type"),        j.at("currency"),
            j.at("volume_unit"), j.at("timezone"),
            j.at("calendar"),    Decimal::parse(j.at("lot_size").get<std::string>())};
}
} // namespace stock
