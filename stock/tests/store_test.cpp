#include "stock/store.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>

#if defined(_WIN32)
#include <winsqlite/winsqlite3.h>
#define STOCK_TEST_NATIVE_SQLITE
#elif __has_include(<sqlite3.h>)
#include <sqlite3.h>
#define STOCK_TEST_NATIVE_SQLITE
#endif

using namespace stock;
namespace fs = std::filesystem;
namespace {
void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
template <class F> void must_fail(F fn) {
    try {
        fn();
    } catch (const std::exception &) {
        return;
    }
    throw std::runtime_error("expected rejection");
}
Event day(const SeriesKey &key, Time t, int date, int close) {
    Event e;
    e.key = key;
    Bar b;
    b.time = t;
    b.trading_day = date;
    b.close = Decimal{close, 0};
    e.bars.push_back(b);
    return e;
}
void exercise(Store &store) {
    SeriesKey key{"sample", "ABC"};
    auto first = day(key, 10, 20250102, 10);
    first.kind = EventKind::History;
    first.coverage = {{10, 30, CoverageKind::Data}};
    const auto v1 = store.commit({first});
    auto update = day(key, 10, 20250102, 12);
    update.revision = 2;
    update.id = "corrected";
    const auto v2 = store.commit({update});
    check(v1 < v2 && store.commit({update}) == v2, "idempotent receipt");
    check(store.snapshot(key, v1).bars.at(0).close->units == 10, "historical snapshot changed");
    check(store.snapshot(key).bars.at(0).close->units == 12, "correction missing");
    check(store.commit({first}) == v2, "late history replaced correction");
    auto conflict = update;
    conflict.id = "other";
    conflict.bars[0].close = Decimal{15, 0};
    store.commit({conflict});
    auto unresolved = store.snapshot(key);
    check(unresolved.needs_baseline && unresolved.bars.at(0).close->units == 12,
          "conflicting revision was silently applied");
    conflict.kind = EventKind::Snapshot;
    conflict.id = "official";
    store.commit({conflict});
    check(!store.snapshot(key).needs_baseline && store.snapshot(key).bars.at(0).close->units == 15,
          "baseline did not resolve conflict");
    auto daily = conflict;
    daily.bars[0].time = 14;
    daily.id = "different-clock";
    daily.revision = 5;
    store.commit({daily});
    check(store.snapshot(key).bars.size() == 1 && store.snapshot(key).bars[0].time == 14,
          "daily identity used UTC timestamp instead of trading day");
    auto ambiguous = day(key, 25, 20250104, 6);
    auto second = ambiguous;
    second.bars[0].close = Decimal{7, 0};
    auto other_key = key;
    other_key.instrument = "unversioned";
    ambiguous.key = second.key = other_key;
    store.commit({ambiguous, second});
    check(store.snapshot(other_key).needs_baseline && store.snapshot(other_key).bars[0].close->units == 6,
          "conflicting unversioned updates silently replaced data");
    second.kind = EventKind::Snapshot;
    store.commit({second});
    check(!store.snapshot(other_key).needs_baseline && store.snapshot(other_key).bars[0].close->units == 7,
          "authoritative unversioned baseline did not resolve conflict");
    auto gap = first;
    gap.kind = EventKind::Gap;
    gap.bars.clear();
    gap.coverage = {{16, 20, CoverageKind::Gap}};
    store.commit({gap});
    auto restricted = store.range(key, 15, 23);
    check(restricted.bars.empty() && restricted.coverage.size() == 3 &&
              restricted.coverage[1].kind == CoverageKind::Gap,
          "coverage not clipped/split");
    auto v_before = store.version();
    auto invalid = day(key, 12, 0, 40);
    must_fail([&] { store.commit({day(key, 20, 20250103, 20), invalid}); });
    check(store.version() == v_before && store.snapshot(key).bars.size() == 1,
          "partial transaction was published");
    auto changed_id = update;
    changed_id.bars[0].close = Decimal{18, 0};
    must_fail([&] { store.commit({changed_id}); });

    SeriesKey qkey = key;
    qkey.dataset = Dataset::Quote;
    Event q;
    q.key = qkey;
    q.kind = EventKind::Snapshot;
    q.quote = {100, {{"last", Decimal{19, 0}}, {"previous", Decimal{17, 0}}}};
    auto patch = q;
    patch.kind = EventKind::QuotePatch;
    patch.quote = {101, {{"previous", std::nullopt}}};
    auto zero = patch;
    zero.quote = {102, {{"previous", Decimal{0, 0}}}};
    store.commit({q, patch, zero});
    const auto quotes = store.range(qkey, 101, 103).quotes;
    check(quotes.size() == 2 && !quotes[0].fields.at("previous") &&
              quotes[0].fields.at("last")->units == 19 && quotes[1].fields.at("previous")->units == 0,
          "quote patch lost unset/withdraw/zero distinction");
    auto dated = q;
    dated.quote = {200, {{"last", Decimal{19, 0}}, {"previous", Decimal{17, 0}}}, 20250102};
    auto tomorrow = patch;
    tomorrow.quote = {300, {{"last", Decimal{20, 0}}}, 20250103};
    store.commit({dated, tomorrow});
    check(!store.snapshot(qkey).quotes.back().fields.count("previous"),
          "prior trading day close leaked into new day");
    auto late = patch;
    late.quote = {210, {{"previous", Decimal{12, 0}}}, 20250102};
    store.commit({late});
    check(!store.snapshot(qkey).quotes.back().fields.count("previous"),
          "late previous-day correction leaked across day boundary");
    auto c = patch;
    c.quote = {300, {{"volume", Decimal{33, 0}}}, 20250103};
    c.revision = 3;
    auto p = patch;
    p.quote = {300, {{"bid", Decimal{18, 0}}}, 20250103};
    p.revision = 2;
    auto stale = c;
    stale.revision = 2;
    stale.quote.fields["volume"] = Decimal{1, 0};
    store.commit({c, p, stale});
    const auto fields = store.snapshot(qkey).quotes.back().fields;
    check(fields.at("volume")->units == 33 && fields.at("bid")->units == 18,
          "quote revision lost independent field or applied stale patch");

    Event tr;
    tr.key = key;
    tr.key.dataset = Dataset::Trades;
    tr.kind = EventKind::Trades;
    tr.sequence = 100;
    tr.trades = {{"day-A", 50, 20250102, {11, 0}, {5, 0}, "buy"},
                 {"day-B", 50, 20250102, {11, 0}, {2, 0}, "sell"}};
    const auto tv = store.commit({tr});
    check(store.commit({tr}) == tv && store.snapshot(tr.key).trades.size() == 2,
          "same-second trades collapsed");
    auto trade_gap = gap;
    trade_gap.key = tr.key;
    trade_gap.coverage = {{51, 55, CoverageKind::Gap}};
    store.commit({trade_gap});
    check(store.snapshot(tr.key).coverage.front().kind == CoverageKind::Gap,
          "missing trades must retain gap");

    Event book;
    book.key = key;
    book.key.dataset = Dataset::Book;
    book.kind = EventKind::BookSnapshot;
    book.sequence = 90;
    book.book = {200, {{{10, 0}, {100, 0}, {}}}, {{{11, 0}, {50, 0}, {}}}};
    auto delta = book;
    delta.kind = EventKind::BookDelta;
    delta.sequence = 91;
    delta.book = {201, {{{10, 0}, {0, 0}, {}}, {{9, 0}, {75, 0}, {}}}, {}};
    store.commit({book, delta});
    check(store.snapshot(book.key).book->bids[0].price.units == 9, "book delta not applied");
    delta.sequence = 93;
    delta.book.time = 202;
    store.commit({delta});
    check(!store.snapshot(book.key).book && store.snapshot(book.key).needs_baseline &&
              store.snapshot(book.key).watermark == 91,
          "book gap not detected");
    book.sequence = 94;
    book.book.time = 203;
    store.commit({book});
    check(store.snapshot(book.key).book.has_value() && !store.snapshot(book.key).needs_baseline,
          "book recovery failed");

    Instrument master{"I", "X", "ABC", "A, \"test\"", "equity", "EUR", "share", "UTC", "market", {1, 0}};
    store.put_instrument(master);
    store.put_aliases("sample", "ABC", {{"sample", "ABC", "I", 100, 200}});
    check(store.resolve("sample", "ABC", 199)->id == "I" && !store.resolve("sample", "ABC", 200),
          "effective alias bounds");
    store.put_watchlist("test", {"I"});
    check(store.watchlist("test")->at(0) == "I", "watchlist missing");
    store.put_actions("sample", "I", {{"split", "split", 150, {{"ratio", Decimal{2, 0}}}}});
    check(store.actions("sample", "I").at(0).terms.at("ratio").units == 2, "corporate action missing");
    Calendar cal("market", "v1", {{20250102, "regular", 0, 100, 0}});
    store.put_calendar(cal);
    check(store.calendar("market")->at(50) != nullptr, "calendar missing");
    std::ostringstream csv, json;
    write_bars_csv(csv, store.snapshot(key));
    write_snapshot_jsonl(json, store.snapshot(key));
    check(csv.str().find("data_version") != std::string::npos &&
              json.str().find("stock.snapshot") != std::string::npos,
          "export missing version");
    check(!store.journal().empty(), "journal empty");
    store.retain_from(v2);
    must_fail([&] { store.snapshot(key, v1); });
    check(store.snapshot(key, v2).bars.at(0).close->units == 12, "retention dropped floor checkpoint");
    check(!store.journal(v2).empty(), "retention dropped later events");
}
#ifdef STOCK_TEST_NATIVE_SQLITE
void sql(const fs::path &path, const char *command) {
    sqlite3 *db = nullptr;
    const auto text = path.u8string();
    check(sqlite3_open_v2(text.c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK,
          "test database open failed");
    auto rc = sqlite3_exec(db, command, nullptr, nullptr, nullptr);
    sqlite3_close(db);
    check(rc == SQLITE_OK, "test SQL setup failed");
}
#endif
} // namespace
int main() {
    const auto nonce = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    auto path = fs::temp_directory_path() / ("stock-store-test-" + std::to_string(nonce) + ".sqlite");
    try {
        auto memory = Store::memory();
        exercise(*memory);
        auto disk = Store::sqlite(path);
        exercise(*disk);
        auto saved = disk->version();
        disk.reset();
        disk = Store::sqlite(path);
        SeriesKey key{"sample", "ABC"};
        check(disk->version() == saved && disk->snapshot(key, 2).bars.at(0).close->units == 12,
              "reopen lost history or watermark");
        auto other = Store::sqlite(path);
        other->commit({day(key, 22, 20250103, 8)});
        check(disk->version() == saved + 1 && disk->snapshot(key).bars.size() == 2,
              "independent reader stale");
#ifdef STOCK_TEST_NATIVE_SQLITE
        sql(path, "CREATE TRIGGER simulate_full BEFORE INSERT ON stock_events BEGIN SELECT "
                  "RAISE(ABORT,'write failure'); END");
        auto head = disk->version();
        auto e = day(key, 32, 20250106, 10);
        e.sequence = 517;
        must_fail([&] { disk->commit({e}); });
        check(other->version() == head && other->snapshot(key).bars.size() == 2 &&
                  !other->snapshot(key).watermark,
              "disk failure advanced committed data or watermark");
        sql(path, "DROP TRIGGER simulate_full");
        disk->commit({e});
        disk.reset();
        other.reset();
        disk = Store::sqlite(path);
        check(disk->snapshot(key).watermark == 517 && disk->snapshot(key).bars.size() == 3,
              "retry or crash recovery failed");
        disk.reset();
        sql(path, "DROP INDEX stock_by_revision; PRAGMA user_version=1");
        disk = Store::sqlite(path); // Upgrade v1 without losing any retained commit.
        check(disk->snapshot(key, 2).bars.at(0).close->units == 12 && disk->snapshot(key).watermark == 517,
              "format migration lost retained data");
        disk.reset();
        sql(path, "PRAGMA user_version=888");
        must_fail([&] { Store::sqlite(path); });
        sql(path, "PRAGMA user_version=2");
        disk = Store::sqlite(path);
        check(disk->snapshot(key).watermark == 517, "unsupported-version open modified database");
#endif
        other.reset();
        disk.reset();
        fs::remove(path);
        return 0;
    } catch (const std::exception &err) {
        std::cerr << err.what() << '\n';
        std::error_code ignored;
        fs::remove(path, ignored);
        return 1;
    }
}
