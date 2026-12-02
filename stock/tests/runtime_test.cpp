#include "stock/runtime.hpp"
#include <atomic>
#include <sstream>
#include <stdexcept>

using namespace stock;
namespace {
void check(bool test, const char *what) {
    if (!test)
        throw std::runtime_error(what);
}
Bar row(int day, int close) {
    Bar b;
    b.time = day * 1000;
    b.trading_day = 20240100 + day;
    b.open = b.close = b.low = b.high = Decimal{close, 0};
    b.volume = Decimal{100, 0};
    return b;
}
struct CountingFeed : Feed {
    int subscriptions = 0, cancelled = 0;
    EventSink sink;
    Capabilities capabilities() const override {
        return {};
    }
    Page history(const HistoryRequest &r) override {
        Page p;
        p.status = PageStatus::Ok;
        p.next_cursor = "repeated";
        return p;
    }
    Subscription subscribe(const SeriesKey &, EventSink s) override {
        ++subscriptions;
        sink = std::move(s);
        return Subscription([this] { ++cancelled; });
    }
};
} // namespace
int main() {
    auto store = Store::memory();
    auto feed = std::make_shared<CountingFeed>();
    Runtime rt(store, feed);
    const SeriesKey a{"source", "A"}, b{"source", "B"};
    std::vector<IndicatorSpec> specs = {{"SMA", {2}}};
    std::atomic<unsigned> draws{0};
    std::uint64_t displayed = 0;
    auto view = rt.watch(a, specs, [&](const Frame &f) {
        ++draws;
        displayed = f.version;
    });
    auto other = rt.watch(a, {}, [](const Frame &) {});
    check(feed->subscriptions == 1, "shared upstream");
    rt.wait_idle();
    Event initial;
    initial.key = a;
    initial.kind = EventKind::Snapshot;
    initial.id = "initial";
    initial.revision = 1;
    initial.bars = {row(8, 10), row(9, 11), row(10, 12)};
    feed->sink(initial);
    rt.wait_idle();
    const auto base = displayed;
    auto original = rt.frame(a, specs, base);
    check(original.bars.size() == 3 && original.indicators[0].values[1] == 10.5, "initial indicator");
    Event correction;
    correction.key = a;
    correction.revision = 2;
    correction.id = "fix";
    correction.bars = {row(9, 12)};
    feed->sink(correction);
    auto changed = store->version();
    feed->sink(correction);
    check(store->version() == changed, "duplicate changed commit");
    Event older;
    older.key = a;
    older.kind = EventKind::History;
    older.bars = {row(5, 9), row(8, 10), row(9, 11)};
    feed->sink(older);
    rt.wait_idle();
    auto final = rt.frame(a, specs);
    check(displayed == final.version && final.bars.size() == 4 && final.bars[2].close->units == 12,
          "stable corrected bar");
    const std::vector<std::optional<double>> required = {std::nullopt, 9.5, 11., 12.};
    check(final.indicators[0].values == required && rt.frame(a, specs, base).indicators[0].values[1] == 10.5,
          "pinned or final values");
    std::ostringstream csv, json;
    write_analysis_csv(csv, final, 9000, 10000);
    write_analysis_jsonl(json, final, 9000, 10000);
    check(csv.str().find(",11\r\n") != std::string::npos &&
              json.str().find("\"indicators\":[11.0]") != std::string::npos,
          "export lost warmup");
    std::ostringstream visible;
    write_view_csv(visible, {{"a,b", "x\"y", "two\nlines"}});
    check(visible.str() == "\"a,b\",\"x\"\"y\",\"two\nlines\"\r\n", "visible CSV escaping");
    auto late = feed->sink;
    view.reset();
    check(feed->cancelled == 0, "early unsubscribe");
    other.reset();
    check(feed->cancelled == 1, "no upstream release");
    unsigned calls = 0;
    auto fresh = rt.watch(b, specs, [&](const Frame &f) {
        ++calls;
        check(f.key == b && f.bars.empty(), "stale request");
    });
    rt.wait_idle();
    const auto prior = calls;
    late(initial);
    rt.wait_idle();
    check(calls == prior, "old callback replaced new view");
    check(rt.load_history({b, 0, 10000, "", 2}) == PageStatus::Gap, "nonadvancing cursor");
    rt.wait_idle();
    check(!store->snapshot(b).coverage.empty(), "missing pagination gap");
    fresh.reset();
    Event missing;
    missing.key = a;
    missing.kind = EventKind::Gap;
    missing.coverage = {{8100, 8900, CoverageKind::Gap}};
    rt.ingest(missing);
    auto incomplete = rt.frame(a, specs);
    check(incomplete.bars.size() == 4 && !incomplete.indicators[0].values[2] &&
              incomplete.indicators[0].values[3] == 12.0,
          "SMA crossed missing source interval");
    Event covered;
    covered.key = a;
    covered.kind = EventKind::History;
    covered.coverage = {{8100, 8900, CoverageKind::Empty}};
    rt.ingest(covered);
    check(rt.frame(a, specs).indicators[0].values == required, "verified empty coverage did not restore SMA");
}
