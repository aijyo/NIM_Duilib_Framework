#include "stock/feed.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <iterator>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace stock {
namespace {
using Json = nlohmann::json;
struct WireError : std::runtime_error {
    PageStatus status;
    WireError(PageStatus status, std::string message)
        : std::runtime_error(std::move(message)), status(status) {}
};
#ifdef _WIN32
[[noreturn]] void fail(const char *operation, DWORD error = GetLastError()) {
    throw WireError(error == ERROR_WINHTTP_TIMEOUT ? PageStatus::Timeout : PageStatus::Disconnected,
                    std::string(operation) + ": " + std::system_category().message(error));
}
class Handle {
  public:
    HINTERNET value = nullptr;
    Handle() = default;
    Handle(const Handle &) = delete;
    ~Handle() {
        if (value)
            WinHttpCloseHandle(value);
    }
    void take(HINTERNET h, const char *name) {
        if (!h)
            fail(name);
        value = h;
    }
};
std::wstring widen(const std::string &s) {
    auto n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, nullptr, 0);
    if (!n)
        throw std::invalid_argument("invalid UTF-8 WebSocket URL");
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, result.data(), n);
    result.pop_back();
    return result;
}
class Socket {
    Handle client_, connection_, websocket_;

  public:
    Socket(std::string url, unsigned timeout) {
        if (url.compare(0, 5, "ws://") == 0)
            url.replace(0, 2, "http");
        else if (url.compare(0, 6, "wss://") == 0)
            url.replace(0, 3, "https");
        else
            throw std::invalid_argument("expected ws:// or wss:// URL");
        auto wide = widen(url);
        URL_COMPONENTS parts{};
        parts.dwStructSize = sizeof(parts);
        parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
        if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts))
            fail("WebSocket URL");
        std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
        std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
        if (path.empty())
            path = L"/";
        if (parts.dwExtraInfoLength)
            path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
        client_.take(WinHttpOpen(L"StockSDK/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0),
                     "WinHttpOpen");
        if (!timeout || timeout > unsigned(INT_MAX))
            throw std::invalid_argument("invalid socket timeout");
        if (!WinHttpSetTimeouts(client_.value, timeout, timeout, timeout, timeout))
            fail("socket timeouts");
        connection_.take(WinHttpConnect(client_.value, host.c_str(), parts.nPort, 0), "WinHttpConnect");
        Handle request;
        request.take(WinHttpOpenRequest(connection_.value, L"GET", path.c_str(), nullptr, nullptr, nullptr,
                                        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0),
                     "upgrade request");
        if (!WinHttpSetOption(request.value, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
            !WinHttpSendRequest(request.value, nullptr, 0, nullptr, 0, 0, 0) ||
            !WinHttpReceiveResponse(request.value, nullptr))
            fail("WebSocket handshake");
        DWORD status = 0, size = sizeof(status);
        if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 nullptr, &status, &size, nullptr))
            fail("WebSocket handshake status");
        if (status != 101)
            throw WireError(status == 401 || status == 403 ? PageStatus::Denied : PageStatus::Disconnected,
                            "WebSocket handshake HTTP " + std::to_string(status));
        websocket_.take(WinHttpWebSocketCompleteUpgrade(request.value, 0), "WebSocket upgrade");
    }
    void send(const Json &j) {
        auto bytes = j.dump();
        auto error = WinHttpWebSocketSend(websocket_.value, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                          bytes.data(), static_cast<DWORD>(bytes.size()));
        if (error)
            fail("WebSocket send", error);
    }
    std::optional<Json> receive() {
        std::string bytes;
        for (;;) {
            char chunk[8192];
            DWORD n = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
            auto error = WinHttpWebSocketReceive(websocket_.value, chunk, sizeof(chunk), &n, &type);
            if (error)
                fail("WebSocket receive", error);
            if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
                return {};
            if (type != WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE &&
                type != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                throw std::invalid_argument("expected UTF-8 WebSocket frame");
            if (bytes.size() + n > 16 * 1024 * 1024)
                throw std::length_error("WebSocket message exceeds 16 MiB");
            bytes.append(chunk, n);
            if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE)
                return Json::parse(bytes);
        }
    }
};
#else
class Socket {
  public:
    Socket(const std::string &, unsigned) {
        throw WireError(PageStatus::Unsupported, "WinHTTP WebSocket adapter requires Windows");
    }
    void send(const Json &) {}
    std::optional<Json> receive() {
        return {};
    }
};
#endif
PageStatus status_for(std::string_view s) {
    if (s == "ok")
        return PageStatus::Ok;
    if (s == "empty")
        return PageStatus::Empty;
    if (s == "unsupported")
        return PageStatus::Unsupported;
    if (s == "denied")
        return PageStatus::Denied;
    if (s == "timeout")
        return PageStatus::Timeout;
    if (s == "disconnected")
        return PageStatus::Disconnected;
    if (s == "gap")
        return PageStatus::Gap;
    throw std::invalid_argument("unknown server status");
}
Page page_from(const Json &j, const SeriesKey &key) {
    Page page;
    page.status = status_for(j.at("status").get<std::string>());
    page.next_cursor = j.value("next_cursor", std::string{});
    page.at_start = j.value("at_start", false);
    if (j.contains("events"))
        for (const auto &item : j.at("events")) {
            auto e = decode_event(item.dump());
            if (e.key != key)
                throw std::invalid_argument("server returned different series");
            page.coverage.insert(page.coverage.end(), e.coverage.begin(), e.coverage.end());
            page.events.push_back(std::move(e));
        }
    return page;
}
Time event_time(const Event &e) {
    if (!e.trades.empty())
        return e.trades.back().time;
    if (!e.bars.empty())
        return e.bars.back().time;
    if (e.key.dataset == Dataset::Book)
        return e.book.time;
    if (e.key.dataset == Dataset::Quote)
        return e.quote.time;
    return e.received_at;
}
} // namespace

struct WebSocketFeed::State {
    struct Stream {
        std::map<std::size_t, EventSink> sinks;
        std::optional<std::uint64_t> sequence;
        std::optional<Time> time;
        bool reconnecting = false;
        bool needs_book_snapshot = false;
        std::uint64_t generation = 0;
    };
    std::string url;
    unsigned timeout;
    std::unique_ptr<Socket> live;
    Capabilities caps;
    std::map<SeriesKey, Stream> streams;
    std::atomic<std::uint64_t> next{0};
    // The socket I/O owner drives pump/history; destruction of a view can unsubscribe concurrently.
    std::mutex mutex;
    Json request(Json j) {
        Socket socket(url, timeout);
        j["v"] = 1;
        const auto id = std::to_string(++next);
        j["id"] = id;
        socket.send(j);
        auto reply = socket.receive();
        if (!reply)
            throw WireError(PageStatus::Disconnected, "request closed without response");
        if (reply->at("v") != 1 || reply->at("id") != id)
            throw std::invalid_argument("unmatched response");
        return *reply;
    }
    void command(const char *op, const SeriesKey &key, const Stream &stream) {
        Json j = {
            {"v", 1}, {"op", op}, {"id", std::to_string(++next)}, {"key", Json::parse(encode_key(key))}};
        if (stream.sequence)
            j["after_sequence"] = std::to_string(*stream.sequence);
        live->send(j);
    }
    Page recover(const SeriesKey &key, std::optional<std::uint64_t> previous, const Event &current) {
        Json req = {{"op", "recover"}, {"key", Json::parse(encode_key(key))}};
        if (previous)
            req["after_sequence"] = std::to_string(*previous);
        if (current.sequence)
            req["through_sequence"] = std::to_string(*current.sequence);
        auto failed = [](PageStatus status) {
            Page result;
            result.status = status;
            return result;
        };
        Page result;
        std::set<std::string> cursors;
        std::optional<std::uint64_t> last;
        try {
            for (;;) {
                auto page = page_from(request(req), key);
                if (page.status != PageStatus::Ok && page.status != PageStatus::Empty)
                    return failed(page.status);
                for (const auto &event : page.events) {
                    if (event.kind == EventKind::Gap)
                        return failed(PageStatus::Gap);
                    if (caps.sequenced) {
                        if (!event.sequence)
                            return failed(PageStatus::Gap);
                        const bool baseline = event.kind == EventKind::BookSnapshot || event.kind == EventKind::Snapshot;
                        const auto expected_after = last ? last : (baseline ? std::nullopt : previous);
                        if (expected_after && (*event.sequence <= *expected_after || *event.sequence - *expected_after != 1))
                            return failed(PageStatus::Gap);
                        last = event.sequence;
                    }
                }
                result.events.insert(result.events.end(), std::make_move_iterator(page.events.begin()),
                                     std::make_move_iterator(page.events.end()));
                result.coverage.insert(result.coverage.end(), page.coverage.begin(), page.coverage.end());
                if (page.next_cursor.empty()) {
                    if (caps.sequenced && last && current.sequence && *last < *current.sequence &&
                        *current.sequence - *last > 1)
                        return failed(PageStatus::Gap);
                    return result;
                }
                if (!cursors.insert(page.next_cursor).second)
                    return failed(PageStatus::Gap);
                // Every page belongs to the original recovery range; only its cursor changes.
                req["cursor"] = std::move(page.next_cursor);
            }
        } catch (const WireError &e) {
            return failed(e.status);
        }
    }
};
WebSocketFeed::WebSocketFeed(std::string url, unsigned timeout_ms) : state_(std::make_shared<State>()) {
    auto &s = *state_;
    s.url = std::move(url);
    s.timeout = timeout_ms;
    const auto reply = s.request({{"op", "capabilities"}});
    if (status_for(reply.at("status").get<std::string>()) != PageStatus::Ok)
        throw std::runtime_error("capabilities denied");
    const auto &j = reply.at("capabilities");
    auto &c = s.caps;
    c.periods = j.at("periods").get<std::vector<std::string>>();
    c.sessions = j.at("sessions").get<std::vector<std::string>>();
    c.markets = j.at("markets").get<std::vector<std::string>>();
    c.adjustments = j.at("adjustments").get<std::vector<std::string>>();
    c.max_page_size = j.at("max_page_size");
    c.realtime = j.at("realtime");
    c.sequenced = j.at("sequenced");
    c.revisions = j.at("revisions");
    for (const auto &item : j.at("datasets")) {
        SeriesKey k;
        auto encoded = Json::parse(encode_key(k));
        encoded["dataset"] = item;
        c.datasets.push_back(decode_key(encoded.dump()).dataset);
    }
}
WebSocketFeed::~WebSocketFeed() = default;
Capabilities WebSocketFeed::capabilities() const {
    return state_->caps;
}
Page WebSocketFeed::history(const HistoryRequest &r) {
    if (r.begin >= r.end || !r.limit || r.limit > state_->caps.max_page_size)
        throw std::invalid_argument("invalid history range/page size");
    try {
        return page_from(state_->request({{"op", "history"},
                                          {"key", Json::parse(encode_key(r.key))},
                                          {"begin", std::to_string(r.begin)},
                                          {"end", std::to_string(r.end)},
                                          {"cursor", r.cursor},
                                          {"limit", r.limit}}),
                         r.key);
    } catch (const WireError &e) {
        Page p;
        p.status = e.status;
        return p;
    }
}
Subscription WebSocketFeed::subscribe(const SeriesKey &k, EventSink sink) {
    if (!sink)
        throw std::invalid_argument("empty event sink");
    auto s = state_;
    std::lock_guard<std::mutex> lock(s->mutex);
    if (!s->live)
        s->live = std::make_unique<Socket>(s->url, s->timeout);
    auto &stream = s->streams[k];
    if (stream.sinks.empty()) {
        stream.generation = ++s->next;
        try {
            s->command("subscribe", k, stream);
        } catch (...) {
            s->streams.erase(k);
            throw;
        }
    }
    auto id = ++s->next;
    stream.sinks.emplace(id, std::move(sink));
    return Subscription([weak = std::weak_ptr<State>(s), k, id] {
        if (auto st = weak.lock()) {
            std::lock_guard<std::mutex> lock(st->mutex);
            auto it = st->streams.find(k);
            if (it == st->streams.end() || !it->second.sinks.erase(id) || !it->second.sinks.empty())
                return;
            auto old = std::move(it->second);
            st->streams.erase(it);
            if (st->live)
                st->command("unsubscribe", k, old);
        }
    });
}
void WebSocketFeed::reconnect() {
    std::lock_guard<std::mutex> lock(state_->mutex);
    auto socket = std::make_unique<Socket>(state_->url, state_->timeout);
    state_->live = std::move(socket);
    for (auto &item : state_->streams) {
        state_->command("subscribe", item.first, item.second);
        item.second.reconnecting = true;
    }
}
bool WebSocketFeed::pump() {
    if (!state_->live)
        throw std::logic_error("no live subscription");
    auto j = state_->live->receive();
    if (!j)
        return false;
    if (j->at("v") != 1 || j->at("op") != "event")
        throw std::invalid_argument("unexpected push message");
    Event current = decode_event(j->at("event").dump());
    std::vector<Event> deliver;
    std::vector<EventSink> sinks;
    std::uint64_t generation = 0;
    std::optional<std::uint64_t> accepted = current.sequence;
    bool need_book = false;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        auto it = state_->streams.find(current.key);
        if (it == state_->streams.end())
            return true;
        auto &stream = it->second;
        generation = stream.generation;
        if (state_->caps.sequenced && !current.sequence)
            throw std::invalid_argument("sequenced feed omitted push sequence");
        if (current.sequence && stream.sequence && *current.sequence <= *stream.sequence)
            return true;
        const bool missing = state_->caps.sequenced && current.sequence && stream.sequence &&
                             *current.sequence - *stream.sequence > 1;
        const bool book_delta = current.kind == EventKind::BookDelta;
        if ((missing && current.kind != EventKind::BookSnapshot) ||
            (book_delta && (stream.needs_book_snapshot || !stream.sequence)) ||
            (stream.reconnecting && (!current.sequence || !stream.sequence) &&
             current.kind != EventKind::BookSnapshot)) {
            auto recovered = state_->recover(current.key, stream.sequence, current);
            bool complete = recovered.status == PageStatus::Ok && recovered.next_cursor.empty() &&
                            !recovered.events.empty();
            if (complete && current.key.dataset == Dataset::Book) {
                const auto &first = recovered.events.front();
                complete = first.kind == EventKind::BookSnapshot && first.sequence.has_value();
                auto prior = first.sequence.value_or(0);
                for (size_t i = 1; complete && i < recovered.events.size(); ++i) {
                    const auto &e = recovered.events[i];
                    complete = e.kind == EventKind::BookDelta && e.sequence && *e.sequence > prior &&
                               *e.sequence - prior == 1;
                    prior = e.sequence.value_or(prior);
                }
                if (current.sequence && prior < *current.sequence && *current.sequence - prior > 1)
                    complete = false;
            }
            if (complete && current.key.dataset == Dataset::Trades && missing) {
                auto seq = *stream.sequence;
                for (const auto &e : recovered.events) {
                    if (!e.sequence || *e.sequence != seq + 1) {
                        complete = false;
                        break;
                    }
                    seq = *e.sequence;
                }
                complete = complete && seq >= *current.sequence - 1;
            }
            if (complete)
                deliver = std::move(recovered.events);
            else {
                need_book = book_delta;
                Time t = event_time(current), prior = stream.time.value_or(t);
                Time start = (std::min)(t, prior), end = (std::max)(t, prior);
                if (end < (std::numeric_limits<Time>::max)())
                    ++end;
                else if (start == end)
                    --start;
                Event gap;
                gap.key = current.key;
                gap.kind = EventKind::Gap;
                gap.coverage = {{start, end, CoverageKind::Gap}};
                deliver.push_back(std::move(gap));
            }
        }
        if (!need_book && (deliver.empty() || !current.sequence || !deliver.back().sequence ||
                           *deliver.back().sequence < *current.sequence))
            deliver.push_back(current);
        if (!deliver.empty() && deliver.back().sequence)
            accepted = deliver.back().sequence;
        for (const auto &item : stream.sinks)
            sinks.push_back(item.second);
    }
    // Advance the local resume cursor only after the consumer has accepted the batch.
    for (const auto &e : deliver)
        for (const auto &sink : sinks)
            sink(e);
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        auto it = state_->streams.find(current.key);
        if (it != state_->streams.end() && it->second.generation == generation) {
            if (accepted)
                it->second.sequence = accepted;
            it->second.needs_book_snapshot = need_book;
            it->second.reconnecting = false;
            it->second.time = event_time(current);
        }
    }
    return true;
}
} // namespace stock
