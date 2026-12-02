#include "stock/feed.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace stock;
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void run() {
    SeriesKey bars{"sample", "A", Dataset::Bars};
    Event first; first.key = bars; first.kind = EventKind::History; first.id = "history-page";
    first.coverage = {{1, 100, CoverageKind::Data}}; first.received_at = 17;
    for (Time t : {1, 2, 3, 4}) {
        Bar b; b.time = t; b.trading_day = 20240102; b.close = Decimal::parse("10.004");
        first.bars.push_back(b);
    }
    auto correction = first;
    correction.kind = EventKind::Upsert; correction.id = "revision";
    correction.revision = 9007199254740993ULL; correction.coverage.clear();
    correction.bars = {first.bars[1]};
    correction.bars[0].close = Decimal::parse("10.005");
    Event gap; gap.key = bars; gap.kind = EventKind::Gap; gap.coverage = {{20, 30, CoverageKind::Gap}};
    Event other; other.key = {"sample", "B", Dataset::Quote}; other.kind = EventKind::QuotePatch;
    other.quote.time = 7; other.quote.fields = {{"previous_close", {}}, {"current", Decimal::parse("0.00")}};
    std::vector<Event> input{first, other, correction, gap};
    std::stringstream buffer; write_jsonl(buffer,input);
    auto decoded = read_jsonl(buffer);
    check(decoded.size() == 4, "JSONL row count");
    for (std::size_t i = 0; i < decoded.size(); ++i)
        check(encode_event(decoded[i]) == encode_event(input[i]), "roundtrip changed field or event order");
    std::istringstream bad("\n{\n");
    try { read_jsonl(bad); throw std::runtime_error("invalid event accepted"); }
    catch (const std::invalid_argument& e) {
        check(std::string(e.what()).find("line 2") != std::string::npos, "missing replay error location");
    }
    ReplayFeed feed(std::move(decoded));
    const auto caps = feed.capabilities();
    check(caps.datasets.size() == 2 && caps.revisions && !caps.realtime, "replay capabilities");
    HistoryRequest query{bars, 2, 4, "", 1};
    auto page = feed.history(query);
    check(page.events.size() == 1 && page.coverage.size() == 1 && page.coverage[0].begin == 2 &&
        page.coverage[0].end == 4 && page.events[0].bars.size() == 2 && page.events[0].bars[0].time == 2 &&
        page.events[0].bars[1].time == 3 && !page.at_start && !page.next_cursor.empty(), "range clipping/first page");
    query.cursor = page.next_cursor;
    page = feed.history(query);
    check(page.events.size() == 1 && page.events[0].revision == correction.revision &&
        page.next_cursor.empty() && !page.at_start, "window exhaustion incorrectly inferred source origin");
    page = feed.history({bars, 100, 110, "", 3});
    check(page.status == PageStatus::Empty && !page.at_start, "empty history range inferred source origin");
    check(!feed.history({bars, -10, 10, "", 10}).at_start, "partial recording inferred source origin");
    auto marked = input;
    marked.front().coverage.push_back({1, 2, CoverageKind::HistoryStart});
    ReplayFeed full(marked);
    auto first_page = full.history({bars, 0, 5, "", 1});
    check(!first_page.at_start && !first_page.next_cursor.empty(), "premature pagination termination");
    check(full.history({bars, 0, 5, first_page.next_cursor, 1}).at_start, "known origin lost on terminal page");
    check(full.history({bars, -10, 0, "", 1}).at_start, "known pre-origin empty interval");
    check(!full.history({bars, 2, 5, "", 10}).at_start, "earlier data exists");
    check(!full.history({other.key, 0, 10, "", 10}).at_start, "source origin leaked across series");
    marked.front().coverage.back() = {2, 3, CoverageKind::HistoryStart};
    ReplayFeed inconsistent(marked);
    auto corrected = inconsistent.history({bars, 0, 5, "", 10});
    check(!corrected.at_start && corrected.coverage.size() == 1 &&
        corrected.coverage[0].kind == CoverageKind::Data, "contradictory origin reported as fact");
    page = feed.history({bars, 23, 26, "", 10});
    check(page.coverage.size() == 2 && page.coverage[1].kind == CoverageKind::Gap &&
          page.coverage[1].begin == 23 && page.coverage[1].end == 26, "unreported clipped gap");
    try { feed.history({bars, 1, 4, "x", 1}); throw std::runtime_error("invalid cursor accepted"); }
    catch (const std::invalid_argument&) {}
    std::vector<std::string> notifications;
    auto sub = feed.subscribe(bars,[&](const Event& e){notifications.push_back(e.id);});
    int b_messages = 0;
    auto other_sub = feed.subscribe(other.key,[&](const Event&){++b_messages;});
    check(feed.step() && feed.step(), "premature replay end");
    auto moved = std::move(sub); sub.reset();
    check(feed.step() && notifications == std::vector<std::string>{"history-page","revision"} && b_messages == 1,
          "moved subscription lost messages");
    moved.reset();
    check(feed.step() && !feed.step() && notifications.size() == 2, "cancellation or replay termination");
    feed.rewind();
    while (feed.step()) {}
    check(b_messages == 2 && notifications.size() == 2, "rewind failed");
}
}
int main() {
    try { run(); std::cout << "stock_feed replay tests passed\n"; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
