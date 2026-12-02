#include "stock/ui_duilib.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace stock::dui {
struct ChartInbox::State {
    std::mutex mutex;
    SeriesKey key;
    uint64_t generation = 0;
    std::function<bool()> wake;
    std::optional<ChartFrame> pending;
    bool posted = false;
};
ChartInbox::ChartInbox(SeriesKey key, uint64_t generation, std::function<bool()> wake)
    : state_(std::make_shared<State>()) {
    state_->key = std::move(key);
    state_->generation = generation;
    state_->wake = std::move(wake);
}
ChartInbox::~ChartInbox() {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->wake = {};
    state_->pending.reset();
}
std::function<void(ChartFrame)> ChartInbox::Sink() const {
    return [weak = std::weak_ptr<State>(state_)](ChartFrame frame) {
        if (auto s = weak.lock()) {
            std::lock_guard<std::mutex> lock(s->mutex);
            if (!s->wake || frame.key != s->key || frame.generation != s->generation ||
                (s->pending && s->pending->version > frame.version))
                return;
            s->pending = std::move(frame);
            if (!s->posted)
                s->posted = s->wake();
        }
    };
}
std::optional<ChartFrame> ChartInbox::Take() {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->posted = false;
    return std::exchange(state_->pending, {});
}
namespace {
constexpr Time sec = 1000000;
std::uint64_t quantity(const std::optional<Decimal> &input, unsigned digits) {
    if (!input)
        return 0; // No bar is painted. The detail formatter retains the missing state.
    Decimal d = *input;
    if (d.units < 0)
        throw std::invalid_argument("negative chart volume");
    while (d.scale > digits && d.units % 10 == 0) {
        d.units /= 10;
        --d.scale;
    }
    if (d.scale > digits)
        throw std::invalid_argument("chart volume scale loses precision");
    auto n = static_cast<std::uint64_t>(d.units);
    for (unsigned i = d.scale; i < digits; ++i) {
        if (n > UINT64_MAX / 10)
            throw std::overflow_error("chart volume too large");
        n *= 10;
    }
    return n;
}
std::wstring amount(std::uint64_t n, unsigned digits, const std::wstring &unit) {
    auto s = std::to_wstring(n);
    if (digits) {
        if (s.size() <= digits)
            s.insert(0, digits + 1 - s.size(), L'0');
        s.insert(s.size() - digits, 1, L'.');
    }
    return unit.empty() ? s : s + L" " + unit;
}
std::wstring exact(const std::optional<Decimal> &value) { return value ? Wide(value->str()) : L"—"; }
bool same_bar(const ui::StockBar &a, const ui::StockBar &b) {
    return a.time == b.time && a.open == b.open && a.high == b.high && a.low == b.low && a.close == b.close &&
           a.volume == b.volume;
}
bool same_minute(const ui::StockMinute &a, const ui::StockMinute &b) {
    return a.time == b.time && a.price == b.price && a.volume == b.volume && a.breakBefore == b.breakBefore &&
           (a.average == b.average || (std::isnan(a.average) && std::isnan(b.average)));
}
std::wstring local_time(int64_t at, bool date, int offsetMinutes) {
    const auto local = at + int64_t(offsetMinutes) * 60;
    constexpr int64_t epoch = 11644473600LL, ticks = 10000000;
    if (local < -epoch || local > INT64_MAX / ticks - epoch)
        return std::to_wstring(at);
    ULARGE_INTEGER stamp;
    stamp.QuadPart = static_cast<uint64_t>(local + epoch) * ticks;
    FILETIME ft{stamp.LowPart, stamp.HighPart};
    SYSTEMTIME st{};
    if (!FileTimeToSystemTime(&ft, &st))
        return std::to_wstring(at);
    wchar_t out[32];
    if (date)
        swprintf_s(out, L"%04u-%02u-%02u %02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    else
        swprintf_s(out, L"%02u:%02u", st.wHour, st.wMinute);
    return out;
}
} // namespace

std::wstring Wide(std::string_view text) {
    if (text.empty())
        return {};
    if (text.size() > INT_MAX)
        throw std::length_error("UTF-8 label");
    const int n =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0);
    if (!n)
        throw std::invalid_argument("invalid UTF-8 label");
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), out.data(), n);
    return out;
}
MarketChart::MarketChart() {
    SetSampleDetailFormatter([this](int64_t t) {
        const Bar *b = At(t * sec);
        if (!b)
            return std::wstring();
        const auto quote = key_.dataset == Dataset::Minutes
            ? L"现价 " + exact(b->close) + L"    均价 " + exact(b->average)
            : L"开 " + exact(b->open) + L"    高 " + exact(b->high) +
              L"    低 " + exact(b->low) + L"    收 " + exact(b->close);
        const auto unit = b->volume && !volume_unit_.empty() ? L" " + volume_unit_ : L"";
        return quote + L"    昨收 " + exact(b->previous_close) +
               L"    成交量 " + exact(b->volume) + unit;
    });
    SetPriceFormatter([this](double v) {
        std::wostringstream out;
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(price_digits_) << v;
        return out.str();
    });
    SetVolumeFormatter([this](uint64_t n) { return amount(n, volume_digits_, volume_unit_); });
    SetTimeFormatter([this](int64_t at, bool date) {
        const bool minute = key_.dataset == Dataset::Minutes;
        if (!minute) {
            if (const auto *b = At(at * sec)) {
                const auto d = std::to_wstring(b->trading_day);
                if (d.size() == 8)
                    return d.substr(0, 4) + L"-" + d.substr(4, 2) + L"-" + d.substr(6, 2);
            }
        }
        auto it = std::lower_bound(sessions_.begin(), sessions_.end(), at,
                                   [](const TradingSession &s, int64_t t) { return s.end / sec <= t; });
        const int offset = it != sessions_.end() && it->begin / sec <= at ? it->utc_offset_minutes : 0;
        return local_time(at, date || !minute, offset);
    });
}
const Bar *MarketChart::At(Time time) const {
    auto it = std::lower_bound(records_.begin(), records_.end(), time,
                               [](const Bar &b, Time t) { return b.time < t; });
    return it != records_.end() && it->time == time ? &*it : nullptr;
}
void MarketChart::PaintStatusImage(ui::IRenderContext *render) {
    const auto frames = GetDiagnostics().paintedFrames;
    StockChart::PaintStatusImage(render);
    if (GetDiagnostics().paintedFrames != frames)
        painted_version_ = version_;
}
void MarketChart::BeginView(SeriesKey key, std::uint64_t generation) {
    key_ = std::move(key);
    generation_ = generation;
    version_ = 0;
    painted_version_ = 0;
    presented_ = false;
    records_.clear();
    omitted_ = 0;
    SetBars({});
}
bool MarketChart::Present(ChartFrame frame) {
    if (frame.key != key_ || frame.generation != generation_ || (presented_ && frame.version < version_))
        return false;
    const bool minute = frame.key.dataset == Dataset::Minutes;
    if ((!minute && frame.key.dataset != Dataset::Bars) || frame.price_digits > 18 ||
        frame.volume_digits > 18)
        throw std::invalid_argument("unsupported chart dataset or decimal scale");
    std::vector<ui::StockIndicatorSeries> lines;
    for (const auto &l : frame.lines) {
        if (l.line.values.size() != frame.bars.size())
            throw std::invalid_argument("indicator length differs from series");
        lines.push_back({Wide(l.line.name), l.color, l.secondary, l.histogram, {}});
    }
    std::vector<ui::StockBar> bars;
    std::vector<ui::StockMinute> minutes;
    std::vector<ui::StockSession> sessions;
    for (const auto &s : frame.sessions) {
        if (s.begin >= s.end || s.begin % sec || s.end % sec ||
            (!sessions.empty() && s.begin / sec <= sessions.back().end))
            throw std::invalid_argument("invalid chart trading session");
        sessions.push_back({s.begin / sec, s.end / sec - 1});
    }
    bool gap = true;
    size_t omitted = 0;
    std::vector<Coverage> gaps;
    for (const auto &interval : frame.coverage)
        if (interval.kind == CoverageKind::Gap) {
            if (interval.begin >= interval.end || (!gaps.empty() && gaps.back().end > interval.begin))
                throw std::invalid_argument("chart gaps must be ordered and disjoint");
            gaps.push_back(interval);
        }
    size_t nextGap = 0;
    for (size_t i = 0; i < frame.bars.size(); ++i) {
        const auto &b = frame.bars[i];
        if (b.time % sec || (i && frame.bars[i - 1].time >= b.time))
            throw std::invalid_argument("bar times must be unique, increasing seconds");
        while (nextGap < gaps.size() && gaps[nextGap].end <= b.time) {
            gap = true;
            ++nextGap;
        }
        if ((nextGap < gaps.size() && gaps[nextGap].begin <= b.time) ||
            (b.state != PointState::Final && b.state != PointState::Forming) || !b.close ||
            (!minute && (!b.low || !b.high || !b.open))) {
            gap = true;
            ++omitted;
            continue;
        }
        const int64_t t = b.time / sec;
        const auto volume = quantity(b.volume, frame.volume_digits);
        const bool interrupted =
            gap ||
            (minute && i &&
             (b.session != frame.bars[i - 1].session || b.trading_day != frame.bars[i - 1].trading_day));
        if (minute)
            minutes.emplace_back(t, b.close->value(), b.average ? b.average->value() : NAN, volume,
                                 interrupted);
        else
            bars.push_back({t, b.open->value(), b.high->value(), b.low->value(), b.close->value(), volume});
        for (size_t j = 0; j < lines.size(); ++j) {
            const auto v = frame.lines[j].line.values[i];
            if (v && !std::isfinite(*v))
                throw std::invalid_argument("non-finite indicator value");
            lines[j].points.push_back({t, v.value_or(NAN), interrupted});
        }
        gap = false;
    }
    const auto old = GetVisibleRange();
    const auto &oldData = GetData();
    const auto oldTime = [&](size_t i) {
        return oldData.IsMinute() ? oldData.Minute(i).time : oldData.Bar(i).time;
    };
    const bool preserve = presented_ && old.first < old.second;
    const bool tail = preserve && old.second == oldData.Size();
    const int64_t first = preserve ? oldTime(old.first) : 0, last = preserve ? oldTime(old.second - 1) : 0;
    int64_t cursorTime = 0;
    const bool keepCursor = preserve && GetCursorTime(cursorTime);
    const size_t oldCount = oldData.Size(), count = minute ? minutes.size() : bars.size();
    const bool sameSessions =
        !minute ||
        std::equal(sessions.begin(), sessions.end(), oldData.Sessions().begin(), oldData.Sessions().end(),
                   [](const auto &a, const auto &b) { return a.begin == b.begin && a.end == b.end; });
    bool suffix = presented_ && sameSessions && minute == oldData.IsMinute() && oldCount &&
                  (count == oldCount || count == oldCount + 1);
    if (suffix) {
        const size_t prefix = count - 1;
        for (size_t i = 0; i < prefix && suffix; ++i)
            suffix = minute ? same_minute(minutes[i], oldData.Minute(i)) : same_bar(bars[i], oldData.Bar(i));
        const auto at = minute ? minutes.back().time : bars.back().time;
        suffix = suffix && (count == oldCount ? oldTime(oldCount - 1) == at : oldTime(oldCount - 1) < at);
    }
    bool overlayChanged = false;
    if (suffix) {
        const bool unchanged =
            count == oldCount && (minute ? same_minute(minutes.back(), oldData.Minute(count - 1))
                                         : same_bar(bars.back(), oldData.Bar(count - 1)));
        overlayChanged = unchanged && frame.version != version_;
        if (!unchanged) {
            if (!(minute ? UpsertMinute(minutes.back()) : UpsertBar(bars.back())))
                throw std::invalid_argument("invalid final chart sample");
            ++tail_updates_;
        }
    } else {
        if (!(minute ? SetIntradaySessionData(std::move(sessions), std::move(minutes))
                     : SetBars(std::move(bars))))
            throw std::invalid_argument("invalid OHLC bounds or sample outside session");
    }
    const bool formatChanged = price_digits_ != frame.price_digits || volume_digits_ != frame.volume_digits ||
                               volume_unit_ != frame.volume_unit ||
                               !std::equal(sessions_.begin(), sessions_.end(), frame.sessions.begin(),
                                           frame.sessions.end(), [](const auto &a, const auto &b) {
                                               return a.begin == b.begin && a.end == b.end &&
                                                      a.utc_offset_minutes == b.utc_offset_minutes;
                                           });
    price_digits_ = frame.price_digits;
    volume_digits_ = frame.volume_digits;
    volume_unit_ = std::move(frame.volume_unit);
    sessions_ = std::move(frame.sessions);
    records_ = std::move(frame.bars);
    presented_ = true;
    omitted_ = omitted;
    version_ = frame.version;
    SetPreviousClose(
        records_.empty() || !records_.back().previous_close ? 0 : records_.back().previous_close->value());
    if (!SetIndicatorSeries(std::move(lines)))
        throw std::logic_error("indicator projection lost a sample");
    if (preserve && !suffix) {
        const size_t n = GetData().Size();
        if (tail && old.first)
            SetVisibleRange(n > old.second - old.first ? n - (old.second - old.first) : 0, n);
        else if (tail)
            SetVisibleRange(0, n);
        else
            SetTimeRange(first, last);
        if (keepCursor) {
            const auto range = GetData().TimeRange(cursorTime, cursorTime);
            if (range.end > range.begin)
                SetCursorTime(true, cursorTime);
        }
    }
    if (formatChanged || overlayChanged)
        Invalidate();
    return true;
}
} // namespace stock::dui
