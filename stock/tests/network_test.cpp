#include "stock/feed.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace stock;
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
SeriesKey key(std::string symbol, Dataset dataset) {
    return {"synthetic", std::move(symbol), dataset, dataset == Dataset::Bars ? "1d" : "tick"};
}
void run(const std::string& url) {
    WebSocketFeed feed(url, 3000);
    const auto caps = feed.capabilities();
    check(caps.markets == std::vector<std::string>{"SYN"} && caps.datasets.size() == 5 &&
        caps.max_page_size == 32 && caps.sequenced && caps.realtime && caps.revisions, "missing capabilities");
    auto bars = key("DEMO", Dataset::Bars);
    HistoryRequest query{bars, 1000000, 4000000, "", 2};
    auto page = feed.history(query);
    check(page.status == PageStatus::Ok && !page.next_cursor.empty() && !page.at_start &&
          page.events.size() == 2 && page.coverage.size() == 2, "first history page");
    check(page.events[0].bars.at(0).time == 1000000 && page.events[1].bars.at(0).time == 2000000, "history chronology");
    query.cursor = page.next_cursor;
    page = feed.history(query);
    check(page.status == PageStatus::Ok && page.next_cursor.empty() && page.at_start && page.events.size() == 1 &&
          page.events[0].bars.at(0).time == 3000000, "terminal history page");
    page = feed.history({bars, 3500000, 4000000, "", 2});
    check(page.status == PageStatus::Empty && page.events.empty() && !page.at_start, "empty recent range hid older history");
    page = feed.history({bars, 2000000, 4000000, "", 2});
    check(page.events.size() == 2 && page.next_cursor.empty() && !page.at_start, "nonempty terminal page hid older history");
    page = feed.history({bars, 1, 1000000, "", 2});
    check(page.status == PageStatus::Empty && page.next_cursor.empty() && page.at_start, "authoritative pre-origin range");
    auto denied = bars; denied.instrument = "DENIED";
    check(feed.history({denied,1,10,"",1}).status == PageStatus::Denied, "denied history");
    auto unavailable = bars; unavailable.period = "2years";
    check(feed.history({unavailable,1,10,"",1}).status == PageStatus::Unsupported, "unsupported history");

    auto tape = key("TAPE", Dataset::Trades);
    std::vector<Event> events;
    auto first = feed.subscribe(tape, [&](const Event& e) {events.push_back(e);});
    int second_count = 0;
    auto second = feed.subscribe(tape, [&](const Event&) {++second_count;});
    check(feed.pump() && events.size() == 1 && second_count == 1, "fanout");
    second.reset();
    check(feed.pump() && events.size() == 2 && second_count == 1, "cancelling one listener removed both");
    check(events[0].trades.at(0).time == events[1].trades.at(0).time &&
          events[0].trades[0].id != events[1].trades[0].id &&
          events[0].trades[0].price.str() == "12.345678901", "same-second trades or decimal precision lost");
    check(!feed.pump(), "expected orderly disconnect");
    feed.reconnect();
    check(feed.pump() && events.size() == 5, "reconnect failed to fill missing sequence range");
    for (std::size_t i = 0; i < 5; ++i)
        check(events[i].sequence && *events[i].sequence == i + 10, "out-of-order recovery");
    check(feed.pump() && events.size() == 5, "duplicate sequence dispatched");
    check(feed.pump() && events.size() == 7, "unavailable recovery not reported");
    check(events[5].kind == EventKind::Gap && events[5].coverage.at(0).kind == CoverageKind::Gap &&
          events[5].coverage[0].begin == 14000000 && events[5].coverage[0].end == 17000001 &&
          events[6].sequence == 17, "wrong gap interval");
    first.reset();

    events.clear();
    auto book = feed.subscribe(key("BOOK", Dataset::Book), [&](const Event& e) {events.push_back(e);});
    check(feed.pump() && feed.pump(), "book stream ended");
    check(events.size() == 4 && events[0].kind == EventKind::BookSnapshot &&
          events[1].kind == EventKind::BookSnapshot && events[1].sequence == 2 &&
          events[2].kind == EventKind::BookDelta && events[2].sequence == 3 &&
          events[3].kind == EventKind::BookDelta && events[3].sequence == 4, "paged book recovery lost baseline or delta");
    book.reset();

    events.clear();
    auto stale = feed.subscribe(key("STALE-BOOK", Dataset::Book), [&](const Event& e) {events.push_back(e);});
    check(feed.pump() && feed.pump() && events.size() == 2 && events[1].kind == EventKind::Gap, "stale book recovery published delta");
    check(feed.pump() && events.size() == 3 && events.back().kind == EventKind::Gap, "unbased book delta published");
    check(feed.pump() && events.size() == 4 && events.back().kind == EventKind::BookSnapshot &&
          feed.pump() && events.back().kind == EventKind::BookDelta && events.back().sequence == 7, "fresh book baseline failed to restore stream");
    stale.reset();

    for (const auto* symbol : {"CYCLE", "BROKEN-SEQ", "SECOND-DOWN"}) {
        events.clear();
        auto sub = feed.subscribe(key(symbol, Dataset::Trades), [&](const Event& e) {events.push_back(e);});
        check(feed.pump() && feed.pump(), "unexpected live stream close during recovery");
        check(events.size() == 3 && events[0].sequence == 10 && events[1].kind == EventKind::Gap &&
              events[2].sequence == 14, "partial recovery leaked to a subscriber");
    }
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try { run(argv[1]); std::cout << "stock WebSocket integration passed\n"; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
