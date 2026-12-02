#include "stock/core.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace stock {
namespace {
void require(bool ok, const char *why) {
    if (!ok)
        throw std::invalid_argument(why);
}
bool valid_day(int day) {
    int y = day / 10000, m = day / 100 % 100, d = day % 100;
    constexpr int lengths[]{0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return y > 0 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 &&
           d <= lengths[m] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}
std::uint64_t magnitude(std::int64_t value) {
    return value < 0 ? std::uint64_t(-(value + 1)) + 1 : std::uint64_t(value);
}
void valid_decimal(Decimal value) {
    require(value.scale <= 18, "decimal scale exceeds 18");
}
} // namespace

Decimal Decimal::parse(std::string_view text) {
    require(!text.empty(), "empty decimal");
    bool negative = text.front() == '-';
    if (negative || text.front() == '+')
        text.remove_prefix(1);
    require(!text.empty() && text.front() != '.' && text.back() != '.', "invalid decimal digits");
    const auto limit = std::uint64_t((std::numeric_limits<std::int64_t>::max)()) + negative;
    std::uint64_t mantissa = 0;
    bool fraction = false;
    std::uint8_t precision = 0;
    for (char c : text) {
        if (c == '.' && !fraction) {
            fraction = true;
            continue;
        }
        require(c >= '0' && c <= '9', "invalid decimal character");
        if (fraction && ++precision > 18)
            throw std::out_of_range("decimal scale");
        unsigned digit = unsigned(c - '0');
        if (mantissa > (limit - digit) / 10)
            throw std::out_of_range("decimal magnitude");
        mantissa = mantissa * 10 + digit;
    }
    auto result = negative && mantissa ? -std::int64_t(mantissa - 1) - 1 : std::int64_t(mantissa);
    return {result, precision};
}
std::string Decimal::str() const {
    valid_decimal(*this);
    std::string digits = std::to_string(magnitude(units));
    if (scale) {
        if (digits.size() <= scale)
            digits.insert(0, scale + 1 - digits.size(), '0');
        digits.insert(digits.size() - scale, 1, '.');
    }
    if (units < 0)
        digits.insert(digits.begin(), '-');
    return digits;
}
double Decimal::value() const {
    valid_decimal(*this);
    return static_cast<double>(units) / std::pow(10., scale);
}
int compare(Decimal a, Decimal b) {
    valid_decimal(a);
    valid_decimal(b);
    if (a.scale == b.scale)
        return (a.units > b.units) - (a.units < b.units);
    if (a.units == 0 || b.units == 0 || (a.units < 0) != (b.units < 0))
        return (a.units > b.units) - (a.units < b.units);
    auto x = std::to_string(magnitude(a.units)), y = std::to_string(magnitude(b.units));
    auto common_scale = (std::max)(a.scale, b.scale);
    x.append(common_scale - a.scale, '0');
    y.append(common_scale - b.scale, '0');
    int order = x.size() == y.size() ? x.compare(y) : (x.size() < y.size() ? -1 : 1);
    return ((order > 0) - (order < 0)) * (a.units < 0 ? -1 : 1);
}
bool operator==(Decimal a, Decimal b) {
    return compare(a, b) == 0;
}
bool operator!=(Decimal a, Decimal b) {
    return !(a == b);
}

void validate(const Event &e) {
    require(!e.key.source.empty() && !e.key.instrument.empty(), "missing source or instrument");
    require(!e.key.period.empty() && !e.key.session.empty() && !e.key.adjustment.empty(),
            "incomplete series key");
    for (const auto &c : e.coverage)
        require(c.begin < c.end, "invalid half-open coverage");
    if (e.kind == EventKind::Gap) {
        require(!e.coverage.empty(), "gap requires bounds");
        return;
    }
    switch (e.key.dataset) {
    case Dataset::Bars:
    case Dataset::Minutes:
        require(e.kind == EventKind::History || e.kind == EventKind::Snapshot || e.kind == EventKind::Upsert,
                "event is not bar data");
        for (const auto &b : e.bars) {
            require(valid_day(b.trading_day), "invalid bar trading day");
            for (const auto *field : {&b.open, &b.high, &b.low, &b.close, &b.previous_close, &b.volume,
                                      &b.amount, &b.turnover_rate, &b.average})
                if (*field)
                    valid_decimal(**field);
            require(!b.volume || b.volume->units >= 0, "negative bar volume");
            for (const auto *price : {&b.open, &b.close}) {
                require(!*price || !b.low || compare(**price, *b.low) >= 0, "bar price below low");
                require(!*price || !b.high || compare(**price, *b.high) <= 0, "bar price above high");
            }
            require(!b.low || !b.high || compare(*b.low, *b.high) <= 0, "inverted bar bounds");
        }
        break;
    case Dataset::Quote:
        require(e.kind == EventKind::QuotePatch || e.kind == EventKind::Snapshot, "event is not a quote");
        require(!e.quote.trading_day || valid_day(e.quote.trading_day), "invalid quote trading day");
        for (const auto &p : e.quote.fields) {
            require(!p.first.empty(), "empty quote field");
            if (p.second)
                valid_decimal(*p.second);
        }
        break;
    case Dataset::Trades:
        require(e.kind == EventKind::Trades || e.kind == EventKind::History || e.kind == EventKind::Snapshot,
                "event is not trades");
        for (const auto &t : e.trades) {
            require(!t.id.empty() && valid_day(t.trading_day) && t.volume.units >= 0, "invalid trade");
            valid_decimal(t.price);
            valid_decimal(t.volume);
        }
        break;
    case Dataset::Book:
        require(e.kind == EventKind::BookSnapshot || e.kind == EventKind::BookDelta, "event is not a book");
        for (const auto *levels : {&e.book.bids, &e.book.asks})
            for (const auto &level : *levels) {
                valid_decimal(level.price);
                valid_decimal(level.volume);
                require(level.volume.units >= 0, "negative book volume");
            }
        break;
    }
}

Calendar::Calendar(std::string id, std::string version, std::vector<TradingSession> sessions)
    : id_(std::move(id)), version_(std::move(version)), sessions_(std::move(sessions)) {
    require(!id_.empty() && !version_.empty(), "calendar requires identity and version");
    std::sort(sessions_.begin(), sessions_.end(),
              [](const auto &a, const auto &b) { return a.begin < b.begin; });
    for (std::size_t i = 0; i < sessions_.size(); ++i) {
        const auto &s = sessions_[i];
        require(valid_day(s.trading_day) && !s.name.empty() && s.begin < s.end &&
                    s.utc_offset_minutes >= -1440 && s.utc_offset_minutes <= 1440 &&
                    (!i || sessions_[i - 1].end <= s.begin),
                "invalid trading session");
    }
}
const TradingSession *Calendar::at(Time time) const {
    auto it = std::upper_bound(sessions_.begin(), sessions_.end(), time,
                               [](Time t, const TradingSession &s) { return t < s.begin; });
    if (it == sessions_.begin())
        return nullptr;
    --it;
    return time < it->end ? &*it : nullptr;
}
std::optional<int> Calendar::trading_minute(Time time) const {
    const auto *cur = at(time);
    if (!cur)
        return {};
    constexpr std::uint64_t minute = 60000000;
    std::uint64_t count = 0;
    for (const auto &s : sessions_) {
        if (s.begin > cur->begin)
            break;
        if (s.trading_day != cur->trading_day)
            continue;
        Time to = &s == cur ? time : s.end;
        count += (std::uint64_t(to) - std::uint64_t(s.begin)) / minute;
        if (count > (std::numeric_limits<int>::max)())
            throw std::overflow_error("trading minute overflow");
    }
    return static_cast<int>(count);
}
void Catalog::add(Instrument i) {
    require(!i.id.empty() && !i.market.empty() && !i.symbol.empty(), "incomplete instrument");
    auto key = i.id;
    instruments_[key] = std::move(i);
}
void Catalog::bind(Alias alias) {
    require(alias.begin < alias.end && !alias.source.empty() && !alias.external_id.empty() &&
                find(alias.instrument),
            "invalid instrument alias");
    for (const auto &a : aliases_)
        require(a.source != alias.source || a.external_id != alias.external_id || a.end <= alias.begin ||
                    alias.end <= a.begin,
                "overlapping alias");
    aliases_.push_back(std::move(alias));
}
const Instrument *Catalog::find(std::string_view id) const {
    auto it = instruments_.find(id);
    return it == instruments_.end() ? nullptr : &it->second;
}
const Instrument *Catalog::resolve(std::string_view source, std::string_view external, Time as_of) const {
    for (const auto &a : aliases_)
        if (a.source == source && a.external_id == external && a.begin <= as_of && as_of < a.end)
            return find(a.instrument);
    return nullptr;
}
std::vector<Instrument> Catalog::search(std::string_view query) const {
    std::vector<Instrument> result;
    for (const auto &entry : instruments_) {
        const auto &i = entry.second;
        if (i.symbol.find(query) != std::string::npos || i.name.find(query) != std::string::npos)
            result.push_back(i);
    }
    return result;
}
} // namespace stock
