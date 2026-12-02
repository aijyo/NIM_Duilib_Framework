#include "store_backend.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace stock::storage {
namespace {

struct Transaction {
    Backend &db;
    Transaction(Backend &db, bool write) : db(db) {
        if (write)
            db.begin();
        else
            db.begin_read();
    }
    ~Transaction() {
        if (!done)
            db.reject();
    }
    void finish(Version v) {
        db.finish(v);
        done = true;
    }
    bool done = false;
};

Version checked_version(const Backend &db, std::optional<Version> request) {
    auto head = db.latest(), v = request.value_or(head);
    if (v < db.floor() || v > head)
        throw std::out_of_range("stock store: version unavailable");
    return v;
}
Version next_version(const Backend &db) {
    auto v = db.latest();
    if (v >= static_cast<Version>(std::numeric_limits<std::int64_t>::max()))
        throw std::overflow_error("store version exhausted");
    return v + 1;
}
std::optional<Version> number(const Backend &db, const std::string &s, const char *id, Version v) {
    auto value = db.get(s, "system", id, v);
    return value ? std::optional<Version>{std::stoull(*value)} : std::nullopt;
}
Event part(const Event &source) {
    Event e;
    e.key = source.key;
    e.kind = source.kind;
    e.revision = source.revision;
    e.sequence = source.sequence;
    return e;
}
// Source revisions compare versions of the same business item. A sequence can
// disambiguate two deliveries when their revision numbers are unavailable.
std::optional<int> freshness(const Event &next, const Event &previous) {
    if (next.revision && previous.revision) {
        return (*next.revision > *previous.revision) - (*next.revision < *previous.revision);
    }
    if (next.sequence && previous.sequence) {
        return (*next.sequence > *previous.sequence) - (*next.sequence < *previous.sequence);
    }
    return {};
}
std::string content(Event e) {
    e.id.clear();
    e.received_at = 0;
    e.revision.reset();
    e.sequence.reset();
    if (e.key.dataset == Dataset::Bars || e.key.dataset == Dataset::Minutes ||
        e.key.dataset == Dataset::Trades)
        e.kind = EventKind::Snapshot;
    return encode_event(e);
}

// Overlay the covered region only; historical boundaries carry independent information.
void cover(std::vector<Coverage> &ranges, Coverage next) {
    std::vector<Coverage> merged;
    for (auto r : ranges) {
        if (next.kind == CoverageKind::HistoryStart || r.kind == CoverageKind::HistoryStart) {
            if (r.kind != next.kind || next.kind != CoverageKind::HistoryStart)
                merged.push_back(r);
        } else if (r.end <= next.begin || r.begin >= next.end) {
            merged.push_back(r);
        } else {
            if (r.begin < next.begin)
                merged.push_back({r.begin, next.begin, r.kind});
            if (r.end > next.end)
                merged.push_back({next.end, r.end, r.kind});
        }
    }
    merged.push_back(next);
    std::sort(merged.begin(), merged.end(), [](auto a, auto b) {
        return std::tie(a.kind, a.begin, a.end) < std::tie(b.kind, b.begin, b.end);
    });
    ranges.clear();
    for (auto r : merged) {
        if (!ranges.empty() && ranges.back().kind == r.kind && ranges.back().end == r.begin)
            ranges.back().end = r.end;
        else
            ranges.push_back(r);
    }
    std::sort(ranges.begin(), ranges.end(), [](auto a, auto b) {
        return std::tie(a.begin, a.end, a.kind) < std::tie(b.begin, b.end, b.kind);
    });
}

void apply_levels(std::vector<Level> &book, const std::vector<Level> &changes, bool bid) {
    for (const auto &level : changes) {
        auto pos = std::lower_bound(book.begin(), book.end(), level, [bid](const auto &a, const auto &b) {
            return bid ? compare(a.price, b.price) > 0 : compare(a.price, b.price) < 0;
        });
        if (pos != book.end() && pos->price == level.price) {
            if (level.volume.units == 0)
                book.erase(pos);
            else
                *pos = level;
        } else if (level.volume.units != 0)
            book.insert(pos, level);
    }
}

class Batch {
    Backend &db_;
    const Event &incoming_;
    const std::string series_;
    Version v_;
    bool touched_ = false, changed_ = false;
    std::vector<Coverage> changes_;

    bool write(const std::string &kind, Row row, bool visible) {
        if (db_.get(series_, kind, row.id, v_) == row.payload)
            return false;
        db_.set(series_, kind, row, v_);
        touched_ = true;
        changed_ |= visible;
        return true;
    }
    void baseline(bool value) { write("system", {"baseline", 0, value ? "1" : "0"}, true); }
    void conflict(Time t) {
        baseline(true);
        if (t != std::numeric_limits<Time>::max())
            changes_.push_back({t, t + 1, CoverageKind::Gap});
    }
    void mark_conflict(const std::string &id, Time time) {
        write("conflict", {id, time, "1"}, false);
        conflict(time);
    }
    void resolve_conflict(const std::string &id, Time time) {
        if (db_.get(series_, "conflict", id, v_) != "1")
            return;
        write("conflict", {id, time, "0"}, false);
        auto unresolved = db_.list(series_, "conflict", v_);
        const auto active = [](const Row &r) { return r.payload == "1"; };
        bool same_time = std::any_of(unresolved.begin(), unresolved.end(),
                                     [&](const Row &r) { return active(r) && r.time == time; });
        if (!same_time && time != std::numeric_limits<Time>::max())
            changes_.push_back({time, time + 1, CoverageKind::Data});
        baseline(std::any_of(unresolved.begin(), unresolved.end(), active));
    }
    void row(const char *kind, const std::string &id, Time time, Event next) {
        auto stored = db_.get(series_, kind, id, v_);
        if (!stored) {
            write(kind, {id, time, encode_event(next)}, true);
            return;
        }
        auto old = decode_event(*stored);
        const auto order = freshness(next, old);
        if (order && *order < 0)
            return;
        if (!order && next.kind == EventKind::History && old.kind != EventKind::History)
            return;
        bool material = content(old) != content(next);
        const bool authoritative = incoming_.kind == EventKind::Snapshot;
        const bool ambiguous = order ? *order == 0 : old.kind == next.kind;
        if (material && !authoritative && ambiguous) {
            mark_conflict(id, time);
            return;
        }
        if (!material) {
            if (!next.revision)
                next.revision = old.revision;
            if (!next.sequence)
                next.sequence = old.sequence;
        }
        write(kind, {id, time, encode_event(next)}, material);
        if (authoritative || (order && *order > 0))
            resolve_conflict(id, time);
    }
    void quote() {
        const auto time = incoming_.quote.time;
        const auto id = std::to_string(time);
        const bool full = incoming_.kind == EventKind::Snapshot;
        const auto current = db_.get(series_, "quote", id, v_);
        const auto reset = db_.get(series_, "quote_reset", id, v_);
        auto prior = current ? std::optional<Event>{decode_event(*current)} : std::nullopt;
        auto barrier = reset ? std::optional<Event>{decode_event(*reset)} : std::nullopt;
        if (!barrier && prior && prior->kind == EventKind::Snapshot)
            barrier = prior;
        if (barrier && freshness(incoming_, *barrier).value_or(0) < 0)
            return;
        auto merged = prior ? *prior : part(incoming_);
        merged.quote.time = time;
        if (incoming_.quote.trading_day) {
            if (merged.quote.trading_day && merged.quote.trading_day != incoming_.quote.trading_day &&
                !full) {
                mark_conflict(id, time);
                return;
            }
            merged.quote.trading_day = incoming_.quote.trading_day;
        }
        QuoteFields updates = incoming_.quote.fields;
        if (full) {
            merged.kind = EventKind::Snapshot;
            for (const auto &[key, value] : merged.quote.fields)
                updates.emplace(key, std::nullopt);
        }
        for (const auto &[field, value] : updates) {
            // Prefix by the delimited integer time. Quote field names may contain arbitrary text.
            const auto field_id = id + "/" + field;
            auto raw = db_.get(series_, "quote_field", field_id, v_);
            auto old = raw ? std::optional<Event>{decode_event(*raw)} : barrier;
            const auto order = old ? freshness(incoming_, *old) : std::nullopt;
            if (order && *order < 0)
                continue;
            const bool present = incoming_.quote.fields.count(field) != 0;
            auto previous = merged.quote.fields.find(field);
            const bool differs = present ? previous == merged.quote.fields.end() || previous->second != value
                                         : previous != merged.quote.fields.end();
            // Two unrelated fields at the same instant can have different revision numbers.
            // Explicit assignments to an unoccupied field do not conflict with other fields.
            if (!full && differs && raw &&
                ((order && *order == 0) || (!order && old->kind == EventKind::QuotePatch))) {
                mark_conflict(field_id, time);
                continue;
            }
            if (present)
                merged.quote.fields[field] = value;
            else
                merged.quote.fields.erase(field);
            auto stamp = part(incoming_);
            stamp.quote = {time, {{field, value}}, incoming_.quote.trading_day};
            if (!differs && old) {
                if (!stamp.revision)
                    stamp.revision = old->revision;
                if (!stamp.sequence)
                    stamp.sequence = old->sequence;
            }
            write("quote_field", {field_id, time, encode_event(stamp)}, false);
            if (full || (order && *order > 0))
                resolve_conflict(field_id, time);
        }
        if (full) {
            auto stamp = part(incoming_);
            stamp.quote.time = time;
            write("quote_reset", {id, time, encode_event(stamp)}, false);
            resolve_conflict(id, time);
        }
        write("quote", {id, time, encode_event(merged)}, !prior || content(*prior) != content(merged));
    }
    void book() {
        auto watermark = number(db_, series_, "watermark", v_);
        auto previous = db_.get(series_, "book", "latest", v_);
        bool delta = incoming_.kind == EventKind::BookDelta;
        if (watermark && incoming_.sequence && *incoming_.sequence < *watermark)
            return;
        if (delta && watermark && incoming_.sequence && *incoming_.sequence == *watermark)
            return;
        if (delta && (!previous || db_.get(series_, "system", "baseline", v_) == "1" || !watermark ||
                      !incoming_.sequence || *incoming_.sequence - *watermark != 1)) {
            conflict(incoming_.book.time);
            return;
        }
        Book result;
        if (delta)
            result = decode_event(*previous).book;
        result.time = incoming_.book.time;
        apply_levels(result.bids, incoming_.book.bids, true);
        apply_levels(result.asks, incoming_.book.asks, false);
        Event e = part(incoming_);
        e.kind = EventKind::BookSnapshot;
        e.book = std::move(result);
        write("book", {"latest", e.book.time, encode_event(e)},
              !previous || content(decode_event(*previous)) != content(e));
        baseline(false);
        if (incoming_.sequence)
            write("system", {"watermark", 0, std::to_string(*incoming_.sequence)}, false);
    }
    void coverage() {
        if (changes_.empty())
            return;
        Event e;
        e.key = incoming_.key;
        e.kind = EventKind::Gap;
        auto stored = db_.get(series_, "system", "coverage", v_);
        if (stored)
            e.coverage = decode_event(*stored).coverage;
        for (auto item : changes_)
            cover(e.coverage, item);
        write("system", {"coverage", 0, encode_event(e)}, true);
    }

  public:
    Batch(Backend &db, const Event &event, Version v)
        : db_(db), incoming_(event), series_(encode_key(event.key)), v_(v), changes_(event.coverage) {}

    bool run() {
        validate(incoming_);
        if (!incoming_.id.empty()) {
            auto previous = db_.get(series_, "receipt", incoming_.id, v_);
            auto signature = incoming_;
            signature.received_at = 0;
            const auto encoded = encode_event(signature);
            if (previous) {
                if (*previous != encoded)
                    throw std::invalid_argument("source reused an event ID with different content");
                return false;
            }
            write("receipt", {incoming_.id, 0, encoded}, false);
        }
        if (incoming_.kind == EventKind::Gap) {
            if (incoming_.key.dataset == Dataset::Book &&
                std::any_of(changes_.begin(), changes_.end(),
                            [](const Coverage &c) { return c.kind == CoverageKind::Gap; }))
                baseline(true);
        } else
            switch (incoming_.key.dataset) {
            case Dataset::Bars:
            case Dataset::Minutes:
                for (const auto &b : incoming_.bars) {
                    auto e = part(incoming_);
                    e.bars.push_back(b);
                    const auto id =
                        std::to_string(incoming_.key.period == "1d" && incoming_.key.dataset == Dataset::Bars
                                           ? static_cast<Time>(b.trading_day)
                                           : b.time);
                    row("bar", id, b.time, std::move(e));
                }
                break;
            case Dataset::Trades:
                for (const auto &t : incoming_.trades) {
                    auto e = part(incoming_);
                    e.trades.push_back(t);
                    row("trade", t.id, t.time, std::move(e));
                }
                break;
            case Dataset::Quote:
                quote();
                break;
            case Dataset::Book:
                book();
                break;
            }
        if (incoming_.sequence && incoming_.key.dataset != Dataset::Book) {
            auto old = number(db_, series_, "watermark", v_);
            if (!old || *incoming_.sequence > *old)
                write("system", {"watermark", 0, std::to_string(*incoming_.sequence)}, false);
        }
        coverage();
        if (changed_)
            write("system", {"data_version", 0, std::to_string(v_)}, false);
        return touched_;
    }
};

const char *category(MetadataKind kind) {
    switch (kind) {
    case MetadataKind::Instrument:
        return "instrument";
    case MetadataKind::Alias:
        return "alias";
    case MetadataKind::Calendar:
        return "calendar";
    case MetadataKind::CorporateAction:
        return "action";
    case MetadataKind::Watchlist:
        return "watchlist";
    }
    throw std::invalid_argument("invalid metadata kind");
}

// Raw metadata imports share the same validation as typed reads. All references
// are checked after staging the whole batch, so its record order is immaterial.
Time timestamp(const std::string &text) {
    Time value{};
    auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw std::invalid_argument("invalid metadata timestamp");
    return value;
}
void verify_metadata(const MetadataRecord &record, const Backend &db, Version v) {
    using Json = nlohmann::json;
    auto known = [&](const std::string &id) {
        if (!db.get("", "instrument", id, v))
            throw std::invalid_argument("unknown metadata instrument");
    };
    if (record.kind == MetadataKind::Instrument) {
        auto i = decode_instrument(record.payload);
        if (i.id != record.key)
            throw std::invalid_argument("instrument record key mismatch");
        Catalog c;
        c.add(std::move(i));
        return;
    }
    if (record.kind == MetadataKind::Calendar) {
        if (decode_calendar(record.payload).id() != record.key)
            throw std::invalid_argument("calendar record key mismatch");
        return;
    }
    auto rows = Json::parse(record.payload);
    if (!rows.is_array())
        throw std::invalid_argument("metadata collection must be an array");
    std::set<std::string> unique;
    if (record.kind == MetadataKind::Watchlist) {
        for (const auto &row : rows) {
            auto id = row.get<std::string>();
            known(id);
            if (!unique.insert(id).second)
                throw std::invalid_argument("duplicate watchlist entry");
        }
        return;
    }
    auto identity = Json::parse(record.key).get<std::vector<std::string>>();
    if (identity.size() != 2 || identity[0].empty() || identity[1].empty())
        throw std::invalid_argument("invalid metadata key");
    if (record.kind == MetadataKind::Alias) {
        std::optional<Time> last_end;
        for (const auto &row : rows) {
            auto begin = timestamp(row.at("begin").get<std::string>());
            auto end = timestamp(row.at("end").get<std::string>());
            known(row.at("instrument").get<std::string>());
            if (begin >= end || (last_end && begin < *last_end))
                throw std::invalid_argument("invalid alias interval");
            last_end = end;
        }
    } else {
        known(identity[1]);
        for (const auto &row : rows) {
            auto id = row.at("id").get<std::string>();
            if (id.empty() || row.at("type").get<std::string>().empty() || !unique.insert(id).second)
                throw std::invalid_argument("invalid corporate action identity");
            timestamp(row.at("effective").get<std::string>());
            for (const auto &[name, value] : row.at("terms").get_ref<const Json::object_t &>()) {
                if (name.empty())
                    throw std::invalid_argument("unnamed action term");
                Decimal::parse(value.get<std::string>());
            }
        }
    }
}

class Warehouse final : public Store {
    std::unique_ptr<Backend> db_;
    mutable std::mutex mutex_;

    Snapshot read(const SeriesKey &key, Limit begin, Limit end, std::optional<Version> requested) const {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, false);
        Snapshot result;
        const auto v = checked_version(*db_, requested);
        const auto s = encode_key(key);
        result.version = v;
        result.key = key;
        result.data_version = number(*db_, s, "data_version", v).value_or(0);
        result.watermark = number(*db_, s, "watermark", v);
        result.needs_baseline = db_->get(s, "system", "baseline", v) == "1";
        if (auto raw = db_->get(s, "system", "coverage", v)) {
            for (auto span : decode_event(*raw).coverage) {
                if (begin)
                    span.begin = (std::max)(span.begin, *begin);
                if (end)
                    span.end = (std::min)(span.end, *end);
                if (span.begin < span.end)
                    result.coverage.push_back(span);
            }
        }
        if (key.dataset == Dataset::Bars || key.dataset == Dataset::Minutes) {
            for (const auto &r : db_->list(s, "bar", v, begin, end))
                result.bars.push_back(decode_event(r.payload).bars.at(0));
            std::sort(result.bars.begin(), result.bars.end(),
                      [](const auto &a, const auto &b) { return a.time < b.time; });
        } else if (key.dataset == Dataset::Trades) {
            for (const auto &r : db_->list(s, "trade", v, begin, end))
                result.trades.push_back(decode_event(r.payload).trades.at(0));
            std::sort(result.trades.begin(), result.trades.end(), [](const auto &a, const auto &b) {
                return std::tie(a.time, a.id) < std::tie(b.time, b.id);
            });
        } else if (key.dataset == Dataset::Quote) {
            auto rows = db_->list(s, "quote", v, {}, end);
            std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.time < b.time; });
            std::optional<Calendar> calendar;
            if (auto security = db_->get("", "instrument", key.instrument, v)) {
                auto cal = db_->get("", "calendar", decode_instrument(*security).calendar, v);
                if (cal)
                    calendar = decode_calendar(*cal);
            }
            QuoteFields fields;
            std::optional<std::pair<bool, std::int64_t>> previous_day;
            for (const auto &r : rows) {
                auto e = decode_event(r.payload);
                auto day = e.quote.trading_day;
                if (!day && calendar) {
                    if (auto session = calendar->at(r.time))
                        day = session->trading_day;
                }
                // Unlabeled feeds have no proof of an exchange trading day. Limit
                // carry-forward to one UTC date unless the instrument calendar resolves it.
                constexpr Time day_us = 86400000000;
                const auto utc_date = r.time / day_us - (r.time % day_us < 0 ? 1 : 0);
                const auto bucket = std::make_pair(day != 0, day ? static_cast<std::int64_t>(day) : utc_date);
                if (e.kind == EventKind::Snapshot || previous_day != bucket)
                    fields.clear();
                previous_day = bucket;
                for (const auto &[name, value] : e.quote.fields)
                    fields[name] = value;
                if (!begin || r.time >= *begin)
                    result.quotes.push_back({r.time, fields, day});
            }
        } else if (!result.needs_baseline) {
            if (auto raw = db_->get(s, "book", "latest", v)) {
                auto b = decode_event(*raw).book;
                if ((!begin || b.time >= *begin) && (!end || b.time < *end))
                    result.book = std::move(b);
            }
        }
        return result;
    }

  public:
    explicit Warehouse(std::unique_ptr<Backend> db) : db_(std::move(db)) {}
    Version version() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return db_->latest();
    }
    Version commit(const std::vector<Event> &events) override {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, true);
        const auto v = next_version(*db_);
        std::size_t ordinal = 0;
        for (const auto &e : events) {
            if (Batch(*db_, e, v).run())
                db_->append(v, ordinal++, encode_event(e));
        }
        if (!ordinal)
            return v - 1;
        tx.finish(v);
        return v;
    }
    Snapshot snapshot(const SeriesKey &key, std::optional<Version> v) const override {
        return read(key, {}, {}, v);
    }
    Snapshot range(const SeriesKey &key, Time begin, Time end, std::optional<Version> v) const override {
        if (begin > end)
            throw std::invalid_argument("reversed half-open range");
        return read(key, begin, end, v);
    }
    std::vector<Event> journal(Version after, std::optional<Version> through) const override {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, false);
        auto v = checked_version(*db_, through);
        checked_version(*db_, after);
        if (after > v)
            throw std::invalid_argument("reversed journal range");
        std::vector<Event> events;
        for (const auto &data : db_->log(after, v))
            events.push_back(decode_event(data));
        return events;
    }
    Version put(const std::vector<MetadataRecord> &records) override {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, true);
        auto v = next_version(*db_);
        bool changed = false;
        for (const auto &record : records) {
            if (record.key.empty())
                throw std::invalid_argument("empty metadata identity");
            auto kind = category(record.kind);
            if (db_->get("", kind, record.key, v) == record.payload)
                continue;
            db_->set("", kind, {record.key, 0, record.payload}, v);
            changed = true;
        }
        if (!changed)
            return v - 1;
        for (const auto &record : records)
            verify_metadata(record, *db_, v);
        tx.finish(v);
        return v;
    }
    std::optional<std::string> metadata(MetadataKind kind, const std::string &key,
                                        std::optional<Version> requested) const override {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, false);
        return db_->get("", category(kind), key, checked_version(*db_, requested));
    }
    void retain_from(Version f) override {
        std::lock_guard<std::mutex> lock(mutex_);
        Transaction tx(*db_, true);
        checked_version(*db_, f);
        db_->prune(f);
        tx.finish(db_->latest());
    }
};
} // namespace
std::shared_ptr<Store> make_store(std::unique_ptr<Backend> db) {
    return std::make_shared<Warehouse>(std::move(db));
}
} // namespace stock::storage

namespace stock {
std::uint64_t Store::put_instrument(const Instrument &i) {
    return put({{MetadataKind::Instrument, i.id, encode_instrument(i)}});
}
std::optional<Instrument> Store::instrument(const std::string &id, std::optional<std::uint64_t> v) const {
    auto data = metadata(MetadataKind::Instrument, id, v);
    return data ? std::optional<Instrument>{decode_instrument(*data)} : std::nullopt;
}
std::uint64_t Store::put_calendar(const Calendar &c) {
    return put({{MetadataKind::Calendar, c.id(), encode_calendar(c)}});
}
std::optional<Calendar> Store::calendar(const std::string &id, std::optional<std::uint64_t> v) const {
    auto data = metadata(MetadataKind::Calendar, id, v);
    return data ? std::optional<Calendar>{decode_calendar(*data)} : std::nullopt;
}
namespace {
using Json = nlohmann::json;
std::string pair_key(const std::string &first, const std::string &second) {
    if (first.empty() || second.empty())
        throw std::invalid_argument("empty metadata identity");
    return Json::array({first, second}).dump();
}
} // namespace
std::uint64_t Store::put_aliases(const std::string &source, const std::string &external,
                                 std::vector<Alias> history) {
    auto key = pair_key(source, external);
    std::sort(history.begin(), history.end(),
              [](const Alias &a, const Alias &b) { return a.begin < b.begin; });
    Json rows = Json::array();
    for (const auto &a : history) {
        if (a.source != source || a.external_id != external)
            throw std::invalid_argument("alias identity mismatch");
        rows.push_back({{"begin", std::to_string(a.begin)},
                        {"end", std::to_string(a.end)},
                        {"instrument", a.instrument}});
    }
    return put({{MetadataKind::Alias, key, rows.dump()}});
}
std::optional<Instrument> Store::resolve(const std::string &source, const std::string &external, Time when,
                                         std::optional<std::uint64_t> requested) const {
    auto v = requested.value_or(version());
    auto raw = metadata(MetadataKind::Alias, pair_key(source, external), v);
    if (raw)
        for (const auto &a : Json::parse(*raw)) {
            if (storage::timestamp(a.at("begin").get<std::string>()) <= when &&
                when < storage::timestamp(a.at("end").get<std::string>()))
                return instrument(a.at("instrument").get<std::string>(), v);
        }
    return {};
}
std::uint64_t Store::put_watchlist(const std::string &name, const std::vector<std::string> &instruments) {
    return put({{MetadataKind::Watchlist, name, Json(instruments).dump()}});
}
std::optional<std::vector<std::string>> Store::watchlist(const std::string &name,
                                                         std::optional<std::uint64_t> v) const {
    auto raw = metadata(MetadataKind::Watchlist, name, v);
    if (!raw)
        return {};
    return Json::parse(*raw).get<std::vector<std::string>>();
}
std::uint64_t Store::put_actions(const std::string &source, const std::string &instrument_id,
                                 std::vector<CorporateActionRecord> actions) {
    auto key = pair_key(source, instrument_id);
    std::sort(actions.begin(), actions.end(), [](const auto &a, const auto &b) {
        return std::tie(a.effective, a.id) < std::tie(b.effective, b.id);
    });
    Json rows = Json::array();
    for (const auto &a : actions) {
        Json terms = Json::object();
        for (const auto &[name, value] : a.terms) {
            terms[name] = value.str();
        }
        rows.push_back({{"id", a.id},
                        {"type", a.type},
                        {"effective", std::to_string(a.effective)},
                        {"terms", std::move(terms)}});
    }
    return put({{MetadataKind::CorporateAction, key, rows.dump()}});
}
std::vector<CorporateActionRecord> Store::actions(const std::string &source, const std::string &instrument_id,
                                                  std::optional<std::uint64_t> v) const {
    std::vector<CorporateActionRecord> result;
    auto raw = metadata(MetadataKind::CorporateAction, pair_key(source, instrument_id), v);
    if (raw)
        for (const auto &row : Json::parse(*raw)) {
            CorporateActionRecord a{
                row.at("id"), row.at("type"), storage::timestamp(row.at("effective").get<std::string>()), {}};
            for (const auto &[name, value] : row.at("terms").get_ref<const Json::object_t &>())
                a.terms.emplace(name, Decimal::parse(value.get<std::string>()));
            result.push_back(std::move(a));
        }
    return result;
}
} // namespace stock
