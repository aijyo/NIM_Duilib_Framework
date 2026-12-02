#include "stock/feed.hpp"
#include <algorithm>
#include <charconv>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>

namespace stock {
Subscription::Subscription(Subscription&& other) noexcept { cancel_.swap(other.cancel_); }
Subscription& Subscription::operator=(Subscription&& other) noexcept {
    if (this != &other) { reset(); cancel_.swap(other.cancel_); }
    return *this;
}
Subscription::~Subscription() { reset(); }
void Subscription::reset() noexcept {
    std::function<void()> cancel;
    cancel.swap(cancel_);
    if (cancel) try { cancel(); } catch (...) { /* cancellation cannot escape a destructor */ }
}
void write_jsonl(std::ostream& out, const std::vector<Event>& events) {
    for (const auto& e:events) out << encode_event(e) << '\n';
    if (!out) throw std::runtime_error("cannot write replay");
}
std::vector<Event> read_jsonl(std::istream& in) {
    std::vector<Event> events;
    std::string line;
    std::size_t row=0;
    while (std::getline(in,line)) {
        ++row;
        if (line.find_first_not_of(" \t\r")==std::string::npos) continue;
        try { events.push_back(decode_event(line)); }
        catch (const std::exception& e) { throw std::invalid_argument("replay line "+std::to_string(row)+": "+e.what()); }
    }
    if (in.bad() || !in.eof()) throw std::runtime_error("cannot read replay");
    return events;
}
struct ReplayFeed::State {
    std::vector<Event> events;
    std::map<SeriesKey,Time> history_start;
    std::mutex mutex;
    std::size_t position=0, next_id=0;
    std::map<SeriesKey,std::map<std::size_t,EventSink>> sinks;
};
ReplayFeed::ReplayFeed(std::vector<Event> events) : state_(std::make_shared<State>()) {
    std::map<SeriesKey,Time> earliest_value;
    for (const auto& e:events) {
        validate(e);
        auto record_min=[&](std::map<SeriesKey,Time>& values,Time t) {
            auto entry=values.emplace(e.key,t).first;
            entry->second=(std::min)(entry->second,t);
        };
        for (const auto& range:e.coverage)
            if (range.kind==CoverageKind::HistoryStart) record_min(state_->history_start,range.begin);
        if (e.kind==EventKind::Gap) continue;
        std::optional<Time> earliest;
        auto observe=[&](Time time) {
            if (!earliest || time<*earliest) earliest=time;
        };
        switch(e.key.dataset) {
        case Dataset::Bars: case Dataset::Minutes:
            for (const auto& b:e.bars) observe(b.time);
            break;
        case Dataset::Trades:
            for (const auto& t:e.trades) observe(t.time);
            break;
        case Dataset::Quote: earliest=e.quote.time; break;
        case Dataset::Book: earliest=e.book.time; break;
        }
        if (earliest) record_min(earliest_value,*earliest);
    }
    for (const auto& observed:earliest_value) {
        auto marker=state_->history_start.find(observed.first);
        if (marker!=state_->history_start.end() && observed.second<marker->second)
            state_->history_start.erase(marker);
    }
    state_->events=std::move(events);
}
Capabilities ReplayFeed::capabilities() const {
    Capabilities c;
    std::set<Dataset> kinds;
    std::set<std::string> periods, sessions, adjustments;
    for (const auto& e:state_->events) {
        kinds.insert(e.key.dataset); periods.insert(e.key.period);
        sessions.insert(e.key.session); adjustments.insert(e.key.adjustment);
    }
    c.datasets.assign(kinds.begin(),kinds.end()); c.periods.assign(periods.begin(),periods.end());
    c.sessions.assign(sessions.begin(),sessions.end()); c.adjustments.assign(adjustments.begin(),adjustments.end());
    c.revisions=std::any_of(state_->events.begin(),state_->events.end(),[](const Event& e){return e.revision.has_value();});
    return c;
}
Page ReplayFeed::history(const HistoryRequest& req) {
    if (req.begin>=req.end || !req.limit || req.limit>1000) throw std::invalid_argument("invalid replay range/page size");
    Page page;
    std::size_t index=0;
    if (!req.cursor.empty()) {
        const auto& s=req.cursor;
        auto r=std::from_chars(s.data(),s.data()+s.size(),index);
        if (r.ec!=std::errc{} || r.ptr!=s.data()+s.size() || index>state_->events.size())
            throw std::invalid_argument("invalid replay cursor");
    }
    auto outside=[&](Time t){return t<req.begin || t>=req.end;};
    const auto origin=state_->history_start.find(req.key);
    for (;index<state_->events.size();++index) {
        auto e=state_->events[index];
        if (e.key!=req.key) continue;
        auto& ranges=e.coverage;
        ranges.erase(std::remove_if(ranges.begin(),ranges.end(),[&](const Coverage& c) {
            return c.kind==CoverageKind::HistoryStart &&
                (outside(c.begin) || origin==state_->history_start.end() || origin->second!=c.begin);
        }),ranges.end());
        for (auto& c:ranges) { c.begin=(std::max)(req.begin,c.begin); c.end=(std::min)(req.end,c.end); }
        ranges.erase(std::remove_if(ranges.begin(),ranges.end(),[](const Coverage& c){return c.begin>=c.end;}),ranges.end());
        bool useful=!ranges.empty();
        if (e.kind!=EventKind::Gap) switch(e.key.dataset) {
        case Dataset::Bars: case Dataset::Minutes:
            e.bars.erase(std::remove_if(e.bars.begin(),e.bars.end(),[&](const Bar& b){return outside(b.time);}),e.bars.end());
            useful=useful || !e.bars.empty(); break;
        case Dataset::Trades:
            e.trades.erase(std::remove_if(e.trades.begin(),e.trades.end(),[&](const Trade& t){return outside(t.time);}),e.trades.end());
            useful=useful || !e.trades.empty(); break;
        case Dataset::Quote: useful=!outside(e.quote.time); break;
        case Dataset::Book: useful=!outside(e.book.time); break;
        }
        if (!useful) continue;
        if (page.events.size()==req.limit) { page.next_cursor=std::to_string(index); break; }
        // Filtered pages have a different identity from the recorded full batch.
        if (!e.id.empty()) e.id += "/page/"+std::to_string(req.begin)+"/"+std::to_string(req.end);
        page.coverage.insert(page.coverage.end(),e.coverage.begin(),e.coverage.end());
        page.events.push_back(std::move(e));
    }
    page.at_start=page.next_cursor.empty() && origin!=state_->history_start.end() && req.begin<=origin->second;
    if (page.next_cursor.empty() && page.events.empty()) page.status=PageStatus::Empty;
    return page;
}
Subscription ReplayFeed::subscribe(const SeriesKey& key,EventSink sink) {
    if (!sink) throw std::invalid_argument("empty event sink");
    auto s=state_;
    std::lock_guard<std::mutex> guard(s->mutex);
    const auto id=++s->next_id;
    s->sinks[key].emplace(id,std::move(sink));
    return Subscription([weak=std::weak_ptr<State>(s),key,id]{
        if (auto s=weak.lock()) { std::lock_guard<std::mutex> guard(s->mutex);
            auto it=s->sinks.find(key);
            if (it!=s->sinks.end() && it->second.erase(id) && it->second.empty()) s->sinks.erase(it);
        }
    });
}
bool ReplayFeed::step() {
    std::vector<EventSink> sinks;
    const Event* event=nullptr;
    { std::lock_guard<std::mutex> guard(state_->mutex);
      if (state_->position==state_->events.size()) return false;
      event=&state_->events[state_->position++];
      auto it=state_->sinks.find(event->key);
      if (it!=state_->sinks.end()) for (const auto& item:it->second) sinks.push_back(item.second);
    }
    for (const auto& sink:sinks) sink(*event);
    return true;
}
void ReplayFeed::rewind() { std::lock_guard<std::mutex> guard(state_->mutex); state_->position=0; }
}
