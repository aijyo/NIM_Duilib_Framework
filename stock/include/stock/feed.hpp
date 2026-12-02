#pragma once
#include "stock/core.hpp"
#include <functional>
#include <istream>
#include <memory>
#include <ostream>

namespace stock {
struct Capabilities {
    std::vector<Dataset> datasets;
    std::vector<std::string> markets, periods, sessions, adjustments;
    std::size_t max_page_size = 1000;
    bool sequenced = false, revisions = false, realtime = false;
};
struct HistoryRequest {
    SeriesKey key;
    Time begin, end;
    std::string cursor;
    std::size_t limit = 256;
};
enum class PageStatus { Ok, Empty, Unsupported, Denied, Timeout, Disconnected, Gap };
struct Page {
    PageStatus status = PageStatus::Ok;
    std::vector<Event> events;
    std::string next_cursor; // Empty when [begin,end) is exhausted, even if older data exists.
    // On the last page, true means the source confirms no history strictly before
    // the requested begin. False includes "unknown". Exact boundaries belong in coverage.
    bool at_start = false;
    std::vector<Coverage> coverage;
};
class Subscription {
public:
    Subscription() = default;
    explicit Subscription(std::function<void()> cancel) : cancel_(std::move(cancel)) {}
    Subscription(Subscription&& other) noexcept;
    Subscription& operator=(Subscription&& other) noexcept;
    Subscription(const Subscription&) = delete;
    ~Subscription();
    void reset() noexcept;
private:
    std::function<void()> cancel_;
};
using EventSink = std::function<void(const Event&)>;
class Feed {
public:
    virtual ~Feed() = default;
    virtual Capabilities capabilities() const = 0;
    virtual Page history(const HistoryRequest&) = 0;
    virtual Subscription subscribe(const SeriesKey&, EventSink) = 0;
};

void write_jsonl(std::ostream&, const std::vector<Event>&);
std::vector<Event> read_jsonl(std::istream&);
// Replay in recorded arrival order. History returns recorded events clipped to [begin,end).
// A partial recording can prove its upstream origin only via an explicit HistoryStart marker.
class ReplayFeed : public Feed {
public:
    explicit ReplayFeed(std::vector<Event> events);
    Capabilities capabilities() const override;
    Page history(const HistoryRequest&) override;
    Subscription subscribe(const SeriesKey&, EventSink) override;
    bool step();
    void rewind();
private:
    struct State;
    std::shared_ptr<State> state_;
};
// Windows uses WinHTTP for ws:// and wss://. The caller owns the I/O thread:
// subscribe/history/pump/reconnect run there, event callbacks run on that thread.
class WebSocketFeed : public Feed {
public:
    explicit WebSocketFeed(std::string url, unsigned timeout_ms = 5000);
    ~WebSocketFeed() override;
    Capabilities capabilities() const override;
    Page history(const HistoryRequest&) override;
    Subscription subscribe(const SeriesKey&, EventSink) override;
    bool pump(); // Process one pushed event. False on orderly server close.
    void reconnect();
private:
    struct State;
    std::shared_ptr<State> state_;
};
}
