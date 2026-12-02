#include "stock/runtime.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <condition_variable>
#include <iomanip>
#include <limits>
#include <locale>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace stock {
namespace {
struct CalculationCache {
    std::vector<Bar> bars;
    std::vector<IndicatorCalculator> calculators;
};
bool same_input(const Bar &a, const Bar &b) {
    return std::tie(a.time, a.trading_day, a.state, a.session, a.open, a.high, a.low, a.close, a.volume,
                    a.amount, a.previous_close, a.turnover_rate, a.average) ==
           std::tie(b.time, b.trading_day, b.state, b.session, b.open, b.high, b.low, b.close, b.volume,
                    b.amount, b.previous_close, b.turnover_rate, b.average);
}
// Calculators consume a continuous vector. Break their state at a declared transport
// gap, even when neither endpoint of the missing interval has a stored bar.
void mask_gaps(const Frame &f, std::vector<Bar> &adjusted, std::vector<std::size_t> &positions) {
    std::vector<Coverage> gaps;
    for (const auto &c : f.coverage)
        if (c.kind == CoverageKind::Gap)
            gaps.push_back(c);
    if (gaps.empty() || f.formulas.empty())
        return;
    adjusted.reserve(f.bars.size() + gaps.size());
    auto it = gaps.begin();
    for (const auto &b : f.bars) {
        while (it != gaps.end() && it->end <= b.time) {
            if (!adjusted.empty() && adjusted.back().time < it->begin) {
                Bar missing;
                missing.time = it->begin;
                missing.trading_day = b.trading_day;
                missing.state = PointState::Placeholder;
                adjusted.push_back(std::move(missing));
            }
            ++it;
        }
        positions.push_back(adjusted.size());
        adjusted.push_back(b);
        if (it != gaps.end() && it->begin <= b.time)
            adjusted.back().state = PointState::Placeholder;
    }
}
Frame assemble(const Store &store, const SeriesKey &key, const std::vector<IndicatorSpec> &formulas,
               std::optional<std::uint64_t> version, CalculationCache *cache = nullptr) {
    auto s = store.snapshot(key, version);
    Frame f;
    f.key = key;
    f.version = s.version;
    f.data_version = s.data_version;
    f.bars = std::move(s.bars);
    f.coverage = std::move(s.coverage);
    f.quotes = std::move(s.quotes);
    f.trades = std::move(s.trades);
    f.book = std::move(s.book);
    f.needs_baseline = s.needs_baseline;
    f.instrument = store.instrument(key.instrument, s.version);
    f.formulas = formulas;
    f.provenance = {{"series", encode_key(key)}, {"input_data_version", std::to_string(s.data_version)}};
    std::vector<Bar> masked;
    std::vector<std::size_t> positions;
    mask_gaps(f, masked, positions);
    const auto &input = positions.empty() ? f.bars : masked;
    if (cache && !formulas.empty()) {
        if (cache->calculators.empty())
            for (const auto &spec : formulas)
                cache->calculators.emplace_back(spec);
        const auto first =
            std::mismatch(input.begin(), input.end(), cache->bars.begin(), cache->bars.end(), same_input)
                .first;
        for (auto &calculator : cache->calculators) {
            const auto &lines = calculator.update(input, static_cast<std::size_t>(first - input.begin()));
            f.indicators.insert(f.indicators.end(), lines.begin(), lines.end());
        }
        cache->bars = input;
    } else {
        for (const auto &spec : formulas) {
            auto lines = evaluate(input, spec);
            for (auto &line : lines)
                f.indicators.push_back(std::move(line));
        }
    }
    if (!positions.empty())
        for (auto &line : f.indicators) {
            for (size_t i = 0; i < positions.size(); ++i)
                line.values[i] = line.values[positions[i]];
            line.values.resize(positions.size());
        }
    return f;
}
struct Observer {
    std::uint64_t id = 0;
    std::vector<IndicatorSpec> specs;
    FrameSink sink;
    ErrorSink error;
    CalculationCache cache;
    std::recursive_mutex delivery;
    bool active = true;
};
} // namespace
struct Runtime::State : std::enable_shared_from_this<State> {
    std::shared_ptr<Store> store;
    std::shared_ptr<Feed> feed;
    std::mutex mutex, writer, subscriptions;
    std::condition_variable ready;
    std::map<SeriesKey, std::map<std::uint64_t, std::shared_ptr<Observer>>> views;
    std::map<SeriesKey, Subscription> upstream;
    std::map<SeriesKey, std::uint64_t> pending;
    std::uint64_t next = 0;
    bool stopping = false, busy = false;
    std::exception_ptr failure;

    std::uint64_t commit(const std::vector<Event> &events) {
        std::lock_guard<std::mutex> ordered(writer);
        auto before = store->version();
        auto v = store->commit(events);
        if (v != before) {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto &e : events)
                if (views.count(e.key))
                    pending[e.key] = v;
            ready.notify_all();
        }
        return v;
    }
    void remove(const SeriesKey &key, const std::shared_ptr<Observer> &view) {
        {
            std::lock_guard<std::recursive_mutex> guard(view->delivery);
            view->active = false;
        }
        std::lock_guard<std::mutex> serial(subscriptions);
        bool last = false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto it = views.find(key);
            if (it != views.end()) {
                it->second.erase(view->id);
                last = it->second.empty();
                if (last) {
                    views.erase(it);
                    pending.erase(key);
                }
            }
        }
        if (last)
            upstream.erase(key);
    }
    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        while (true) {
            ready.wait(lock, [&] { return stopping || !pending.empty(); });
            if (stopping)
                return;
            auto item = *pending.begin();
            pending.erase(pending.begin());
            auto list = views.at(item.first);
            busy = true;
            lock.unlock();
            for (auto &entry : list) {
                auto view = entry.second;
                try {
                    auto frame = assemble(*store, item.first, view->specs, item.second, &view->cache);
                    std::lock_guard<std::recursive_mutex> del(view->delivery);
                    if (!view->active)
                        continue;
                    {
                        std::lock_guard<std::mutex> check(mutex);
                        auto later = pending.find(item.first);
                        if (stopping || (later != pending.end() && later->second > frame.version))
                            continue;
                    }
                    view->sink(frame);
                } catch (...) {
                    auto exception = std::current_exception();
                    std::lock_guard<std::recursive_mutex> del(view->delivery);
                    if (!view->active)
                        continue;
                    try {
                        if (view->error)
                            view->error(exception);
                        else {
                            std::lock_guard<std::mutex> guard(mutex);
                            failure = exception;
                        }
                    } catch (...) {
                        std::lock_guard<std::mutex> guard(mutex);
                        failure = std::current_exception();
                    }
                }
            }
            lock.lock();
            busy = false;
            ready.notify_all();
        }
    }
};
Runtime::Runtime(std::shared_ptr<Store> store, std::shared_ptr<Feed> feed)
    : state_(std::make_shared<State>()) {
    if (!store)
        throw std::invalid_argument("runtime requires a store");
    state_->store = std::move(store);
    state_->feed = std::move(feed);
    worker_ = std::thread([s = state_] { s->run(); });
}
Runtime::~Runtime() {
    {
        std::lock_guard<std::mutex> guard(state_->mutex);
        state_->stopping = true;
        state_->ready.notify_all();
    }
    if (worker_.get_id() == std::this_thread::get_id())
        worker_.detach();
    else
        worker_.join();
}
std::uint64_t Runtime::ingest(const Event &e) {
    return state_->commit({e});
}
std::uint64_t Runtime::ingest(const std::vector<Event> &events) {
    return state_->commit(events);
}
std::uint64_t Runtime::update_metadata(const std::vector<MetadataRecord> &records) {
    std::lock_guard<std::mutex> serial(state_->writer);
    auto v = state_->store->put(records);
    std::lock_guard<std::mutex> lock(state_->mutex);
    for (const auto &entry : state_->views)
        state_->pending[entry.first] = v;
    state_->ready.notify_all();
    return v;
}
Frame Runtime::frame(const SeriesKey &k, const std::vector<IndicatorSpec> &specs,
                     std::optional<std::uint64_t> version) const {
    return assemble(*state_->store, k, specs, version);
}
std::vector<Bar> Runtime::bars(const SeriesKey &k) const {
    return state_->store->snapshot(k).bars;
}
std::vector<Frame> Runtime::frames(const std::vector<SeriesKey> &keys,
                                   const std::vector<IndicatorSpec> &specs) const {
    const auto pinned = state_->store->version();
    std::vector<Frame> result;
    result.reserve(keys.size());
    for (const auto &key : keys)
        result.push_back(frame(key, specs, pinned));
    return result;
}
Subscription Runtime::watch(const SeriesKey &key, std::vector<IndicatorSpec> specs, FrameSink sink,
                            ErrorSink error) {
    if (!sink)
        throw std::invalid_argument("empty frame observer");
    auto s = state_;
    auto view = std::make_shared<Observer>();
    view->specs = std::move(specs);
    view->sink = std::move(sink);
    view->error = std::move(error);
    std::lock_guard<std::mutex> serial(s->subscriptions);
    if (s->feed && !s->upstream.count(key)) {
        auto token = s->feed->subscribe(key, [weak = std::weak_ptr<State>(s), key](const Event &e) {
            if (e.key == key)
                if (auto state = weak.lock())
                    state->commit({e});
        });
        s->upstream.emplace(key, std::move(token));
    }
    {
        std::lock_guard<std::mutex> guard(s->mutex);
        view->id = ++s->next;
        s->views[key][view->id] = view;
        s->pending[key] = s->store->version();
        s->ready.notify_all();
    }
    return Subscription([weak = std::weak_ptr<State>(s), key, view] {
        if (auto s = weak.lock())
            s->remove(key, view);
    });
}
PageStatus Runtime::load_history(HistoryRequest req) {
    if (!state_->feed)
        return PageStatus::Unsupported;
    if (req.begin >= req.end)
        throw std::invalid_argument("empty history range");
    std::set<std::string> visited;
    bool any = false;
    bool source_boundary = false;
    std::optional<Time> earliest;
    const auto observe = [&](Time t) {
        if (!earliest || t < *earliest) earliest = t;
    };
    const auto has_boundary = [](const Coverage& c) { return c.kind == CoverageKind::HistoryStart; };
    while (visited.insert(req.cursor).second) {
        auto p = state_->feed->history(req);
        if (p.status != PageStatus::Ok && p.status != PageStatus::Empty) {
            if (p.status != PageStatus::Gap)
                return p.status;
            break;
        }
        for (auto &e : p.events) {
            if (e.key != req.key)
                throw std::invalid_argument("history key mismatch");
            source_boundary |= std::any_of(e.coverage.begin(), e.coverage.end(), has_boundary);
            for (const auto& bar : e.bars) observe(bar.time);
            for (const auto& trade : e.trades) observe(trade.time);
            if (e.kind != EventKind::Gap && e.key.dataset == Dataset::Quote) observe(e.quote.time);
            if (e.kind != EventKind::Gap && e.key.dataset == Dataset::Book) observe(e.book.time);
            // A historical bar page must not supersede a more recent live correction.
            if ((e.key.dataset == Dataset::Bars || e.key.dataset == Dataset::Minutes) &&
                e.kind != EventKind::Gap && e.kind != EventKind::History) {
                e.kind = EventKind::History;
                if (!e.id.empty())
                    e.id = "history/" + e.id;
            }
        }
        any = any || !p.events.empty();
        source_boundary |= std::any_of(p.coverage.begin(),p.coverage.end(),has_boundary);
        if (p.next_cursor.empty() && p.at_start && !source_boundary && earliest && *earliest < std::numeric_limits<Time>::max())
            p.coverage.push_back({*earliest, *earliest + 1, CoverageKind::HistoryStart});
        if (!any && p.status == PageStatus::Empty && p.next_cursor.empty())
            p.coverage.push_back({req.begin, req.end, CoverageKind::Empty});
        if (!p.coverage.empty()) {
            Event e;
            e.key = req.key;
            e.kind = EventKind::History;
            e.coverage = std::move(p.coverage);
            if (e.key.dataset == Dataset::Quote || e.key.dataset == Dataset::Book)
                e.kind = EventKind::Gap;
            p.events.push_back(std::move(e));
        }
        if (!p.events.empty())
            ingest(p.events);
        if (p.next_cursor.empty())
            return any ? PageStatus::Ok : PageStatus::Empty;
        req.cursor = p.next_cursor;
    }
    Event gap;
    gap.kind = EventKind::Gap;
    gap.key = req.key;
    gap.coverage = {{req.begin, req.end, CoverageKind::Gap}};
    ingest(gap);
    return PageStatus::Gap;
}
void Runtime::wait_idle() const {
    if (worker_.get_id() == std::this_thread::get_id())
        throw std::logic_error("cannot wait from observer callback");
    std::unique_lock<std::mutex> lock(state_->mutex);
    state_->ready.wait(lock, [&] { return !state_->busy && state_->pending.empty(); });
    auto error = state_->failure;
    state_->failure = {};
    if (error)
        std::rethrow_exception(error);
}
namespace {
void csv_field(std::ostream &out, std::string_view value) {
    if (value.find_first_of(",\"\r\n") == std::string_view::npos) {
        out << value;
        return;
    }
    out.put('"');
    for (char c : value) {
        if (c == '"')
            out.put('"');
        out.put(c);
    }
    out.put('"');
}
std::string numeric(double x) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<double>::max_digits10) << x;
    return text.str();
}
void check_frame(const Frame &f, Time begin, Time end) {
    if (begin >= end)
        throw std::invalid_argument("invalid export range");
    for (const auto &l : f.indicators)
        if (l.values.size() != f.bars.size())
            throw std::invalid_argument("unaligned indicator");
}
nlohmann::json formulas_json(const Frame &f) {
    auto result = nlohmann::json::array();
    for (const auto &spec : f.formulas)
        result.push_back({{"name", spec.name}, {"periods", spec.periods}});
    return result;
}
nlohmann::json coverage_json(const Frame &f, Time begin, Time end) {
    auto result = nlohmann::json::array();
    const char *names[] = {"data", "empty", "gap", "history_start"};
    for (const auto &c : f.coverage)
        if (c.end > begin && c.begin < end)
            result.push_back({{"begin", std::to_string(std::max(c.begin, begin))},
                              {"end", std::to_string(std::min(c.end, end))},
                              {"kind", names[static_cast<int>(c.kind)]}});
    return result;
}
} // namespace
void write_view_csv(std::ostream &out, const std::vector<std::vector<std::string>> &rows) {
    for (const auto &r : rows) {
        for (size_t i = 0; i < r.size(); ++i) {
            if (i)
                out.put(',');
            csv_field(out, r[i]);
        }
        out << "\r\n";
    }
    if (!out)
        throw std::runtime_error("failed writing CSV");
}
void write_analysis_csv(std::ostream &out, const Frame &f, Time begin, Time end) {
    check_frame(f, begin, end);
    std::vector<std::string> header = {"source",     "instrument",  "period",        "session",
                                       "adjustment", "anchor",      "commit",        "data_version",
                                       "currency",   "volume_unit", "timezone",      "formula_version",
                                       "formulas",   "coverage",    "provenance",    "needs_baseline",
                                       "time_us",    "trading_day", "state",         "open",
                                       "high",       "low",         "close",         "previous_close",
                                       "volume",     "amount",      "turnover_rate", "average"};
    for (const auto &l : f.indicators)
        header.push_back(l.name);
    write_view_csv(out, {header});
    const char *states[] = {"final", "forming", "halted", "placeholder"};
    const auto formulas = formulas_json(f).dump(), coverage = coverage_json(f, begin, end).dump();
    const auto provenance = nlohmann::json(f.provenance).dump();
    for (size_t i = 0; i < f.bars.size(); ++i) {
        const auto &b = f.bars[i];
        if (b.time < begin || b.time >= end)
            continue;
        std::vector<std::string> row = {f.key.source,
                                        f.key.instrument,
                                        f.key.period,
                                        f.key.session,
                                        f.key.adjustment,
                                        f.key.anchor,
                                        std::to_string(f.version),
                                        std::to_string(f.data_version),
                                        f.instrument ? f.instrument->currency : "",
                                        f.instrument ? f.instrument->volume_unit : "",
                                        f.instrument ? f.instrument->timezone : "",
                                        std::to_string(indicator_formula_version),
                                        formulas,
                                        coverage,
                                        provenance,
                                        f.needs_baseline ? "true" : "false",
                                        std::to_string(b.time),
                                        std::to_string(b.trading_day),
                                        states[static_cast<int>(b.state)]};
        for (const auto *v : {&b.open, &b.high, &b.low, &b.close, &b.previous_close, &b.volume, &b.amount,
                              &b.turnover_rate, &b.average})
            row.push_back(*v ? (*v)->str() : "");
        for (const auto &l : f.indicators)
            row.push_back(l.values[i] ? numeric(*l.values[i]) : "");
        write_view_csv(out, {row});
    }
}
void write_analysis_jsonl(std::ostream &out, const Frame &f, Time begin, Time end) {
    check_frame(f, begin, end);
    using Json = nlohmann::json;
    Json meta = {{"type", "metadata"},
                 {"schema", 1},
                 {"key", Json::parse(encode_key(f.key))},
                 {"version", std::to_string(f.version)},
                 {"data_version", std::to_string(f.data_version)},
                 {"time_unit", "UTC microseconds"},
                 {"begin", std::to_string(begin)},
                 {"end", std::to_string(end)},
                 {"formula_version", indicator_formula_version},
                 {"formulas", formulas_json(f)},
                 {"columns", Json::array()},
                 {"needs_baseline", f.needs_baseline},
                 {"coverage", coverage_json(f, begin, end)},
                 {"provenance", f.provenance}};
    if (f.instrument)
        meta["instrument"] = Json::parse(encode_instrument(*f.instrument));
    for (const auto &l : f.indicators)
        meta["columns"].push_back(l.name);
    out << meta.dump() << '\n';
    for (size_t i = 0; i < f.bars.size(); ++i) {
        const auto &b = f.bars[i];
        if (b.time < begin || b.time >= end)
            continue;
        Event e;
        e.key = f.key;
        e.bars = {b};
        Json j = {{"bar", Json::parse(encode_event(e)).at("bars").at(0)}, {"indicators", Json::array()}};
        for (const auto &l : f.indicators)
            j["indicators"].push_back(l.values[i] ? Json(*l.values[i]) : Json(nullptr));
        out << j.dump() << '\n';
    }
    if (!out)
        throw std::runtime_error("failed writing JSONL");
}
} // namespace stock
