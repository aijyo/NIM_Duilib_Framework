#include "stock/runtime.hpp"
#include "stock/ui_duilib.hpp"
#include "base/win32/path_util.h"
#include "base/util/string_util.h"
#include "publish_file.hpp"
#include "indicator_settings.hpp"
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <random>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <set>
#include <stdexcept>

namespace {
using namespace stock;
using namespace stock::dui;
using stock_example::IndicatorPane;
using stock_example::IndicatorSettings;
using stock_example::LegendField;
constexpr UINT frame_ready = WM_APP + 117;
constexpr Time second = 1000000, day = 86400 * second, first_day = 1704067200LL * second;
constexpr std::array<IndicatorPane, 2> panes{IndicatorPane::Main, IndicatorPane::Secondary};
const wchar_t *prefix(IndicatorPane pane) {
    return pane == IndicatorPane::Main ? L"main_" : L"sub_";
}
std::wstring period_caption(const SeriesKey &key) {
    if (key.dataset == Dataset::Minutes)
        return L"分时";
    if (key.period == "1d")
        return L"日 K";
    if (key.period == "1w")
        return L"周 K";
    if (key.period == "1mo")
        return L"月 K";
    return Wide(key.period) + L" K";
}
std::vector<Event> example_events() {
    // Give slow indicators enough history to warm up, even before the last correction is replayed.
    std::vector<std::pair<Time, int>> dates;
    const Time last_date = first_day + 23 * day;
    for (Time date = last_date; dates.size() < 80; date -= day) {
        const __time64_t seconds = date / second;
        std::tm utc{};
        if (_gmtime64_s(&utc, &seconds) != 0)
            throw std::runtime_error("demo date out of range");
        if (utc.tm_wday != 0 && utc.tm_wday != 6)
            dates.emplace_back(date, (utc.tm_year + 1900) * 10000 + (utc.tm_mon + 1) * 100 + utc.tm_mday);
    }
    std::reverse(dates.begin(), dates.end());
    std::vector<Event> out;
    for (int asset = 0; asset < 2; ++asset) {
        Event daily;
        daily.kind = EventKind::Snapshot;
        daily.key = {"demo.v2", asset ? "DEMO.STOCK" : "DEMO.INDEX"};
        daily.id = daily.key.instrument + "-daily";
        daily.revision = 1;
        std::minstd_rand random(701 + asset);
        std::int64_t previous = 10000 + 3000 * asset;
        for (size_t i = 0; i < dates.size(); ++i) {
            const auto open = previous + int(random() % 63) - 31;
            const auto close = open + int(random() % 170) - 72 + std::lround(25 * std::sin(i * .17 + asset));
            const auto volume = 20000 + 140 * std::abs(close - open) + int(random() % 18000);
            Bar b;
            b.time = dates[i].first;
            b.trading_day = dates[i].second;
            b.session = "regular";
            b.open = Decimal{open, 2};
            b.close = Decimal{close, 2};
            b.high = Decimal{(std::max)(open, close) + 10 + int(random() % 62), 2};
            b.low = Decimal{(std::min)(open, close) - 10 - int(random() % 62), 2};
            b.previous_close = Decimal{previous, 2};
            b.volume = Decimal{volume, 0};
            b.amount = Decimal{volume * (open + close) / 2, 2};
            daily.bars.push_back(b);
            previous = close;
        }
        Event minutes;
        minutes.key = daily.key;
        minutes.key.dataset = Dataset::Minutes;
        minutes.key.period = "1m";
        minutes.kind = EventKind::Snapshot;
        minutes.id = daily.key.instrument + "-minutes";
        const auto &last = daily.bars.back();
        std::int64_t price = last.open->units, total_value = 0, total_volume = 0;
        for (int i = 0; i < 92; ++i) {
            Bar b;
            b.time = last.time + (9 * 3600 + (30 + i) * 60) * second;
            b.trading_day = last.trading_day;
            b.session = last.session;
            b.previous_close = last.previous_close;
            b.open = Decimal{price, 2};
            price = std::clamp(price + int(random() % 31) - 15, last.low->units, last.high->units);
            b.close = Decimal{price, 2};
            b.high = Decimal{(std::max)(b.open->units, price), 2};
            b.low = Decimal{(std::min)(b.open->units, price), 2};
            const auto volume = 50 + int(random() % 260);
            b.volume = Decimal{volume, 0};
            b.amount = Decimal{volume * price, 2};
            total_value += volume * price;
            total_volume += volume;
            b.average = Decimal{(total_value + total_volume / 2) / total_volume, 2};
            minutes.bars.push_back(b);
        }
        out.push_back(std::move(daily));
        out.push_back(std::move(minutes));
    }
    const auto &last_minute = out[1].bars.back();
    const auto midpoint = last_minute.close->units;
    Event book;
    book.key = out.front().key;
    book.key.dataset = Dataset::Book;
    book.id = "book";
    book.kind = EventKind::BookSnapshot;
    book.book.time = last_minute.time;
    for (int i = 0; i < 5; ++i) {
        book.book.bids.push_back({{midpoint - i, 2}, {350 + i * 20, 0}, {}});
        book.book.asks.push_back({{midpoint + 1 + i, 2}, {250 + i * 30, 0}, {}});
    }
    Event tape;
    tape.key = book.key;
    tape.key.dataset = Dataset::Trades;
    tape.id = "tape";
    tape.kind = EventKind::Trades;
    for (int i = 0; i < 8; ++i)
        tape.trades.push_back({std::to_string(i),
                               book.book.time + i * 931,
                               last_minute.trading_day,
                               {midpoint + i % 2, 2},
                               {80 + i, 0},
                               i % 2 ? "buy" : "sell"});
    out.push_back(std::move(book));
    out.push_back(std::move(tape));
    Event correction = out.front();
    correction.kind = EventKind::Upsert;
    correction.id = "corrected-close";
    correction.revision = 2;
    correction.bars = {out.front().bars.back()};
    correction.bars.front().close = correction.bars.front().high;
    out.push_back(std::move(correction));
    return out;
}
ChartFrame project(const Frame &frame, uint64_t gen, const Store &store,
                   const std::vector<LegendField> &fields) {
    ChartFrame next;
    next.key = frame.key;
    next.generation = gen;
    next.version = frame.version;
    next.bars = frame.bars;
    next.coverage = frame.coverage;
    next.volume_unit = frame.instrument ? Wide(frame.instrument->volume_unit) : L"";
    if (frame.key.dataset == Dataset::Minutes && frame.instrument && !frame.bars.empty()) {
        if (auto calendar = store.calendar(frame.instrument->calendar, frame.version)) {
            const int first = frame.bars.front().trading_day, last = frame.bars.back().trading_day;
            for (const auto &session : calendar->sessions())
                if (session.trading_day >= first && session.trading_day <= last)
                    next.sessions.push_back(session);
        }
    }
    for (const auto &b : frame.bars) {
        for (const auto *x : {&b.open, &b.high, &b.low, &b.close, &b.previous_close})
            if (*x)
                next.price_digits = (std::max)(next.price_digits, unsigned((*x)->scale));
        if (b.volume)
            next.volume_digits = (std::max)(next.volume_digits, unsigned(b.volume->scale));
    }
    if (fields.size() != frame.indicators.size())
        throw std::logic_error("selected formula output count mismatch");
    for (size_t i = 0; i < frame.indicators.size(); ++i) {
        const auto &line = frame.indicators[i];
        const auto &field = fields[i];
        if (field.field != line.name)
            throw std::logic_error("selected formula output name mismatch");
        if (field.formula != "VOL")
            next.lines.push_back(
                {line, field.color, field.pane == IndicatorPane::Secondary, field.histogram});
    }
    return next;
}
class Workspace final : public ui::WindowImplBase {
  public:
    Workspace(Runtime &runtime, std::shared_ptr<Store> store, std::vector<Event> events, size_t initial,
              std::filesystem::path database)
        : runtime_(runtime), store_(std::move(store)), database_(std::move(database)),
          events_(std::move(events)) {
        for (const auto &e : events_)
            keys_.insert(e.key);
        for (const auto &key : keys_)
            if (key.dataset == Dataset::Bars || key.dataset == Dataset::Minutes)
                charts_.push_back(key);
        if (charts_.empty())
            throw std::invalid_argument("replay requires a bar or minute series");
        for (; cursor_ < initial && cursor_ < events_.size(); ++cursor_)
            runtime_.ingest(events_[cursor_]);
    }
    std::wstring GetWindowClassName() const override { return L"IndependentStockWorkspace"; }
    std::wstring GetSkinFolder() override { return L"market"; }
    std::wstring GetSkinFile() override { return L"desktop.xml"; }
    void InitWindow() override {
        chart = Control<MarketChart>(L"chart");
        quotes = Control<QuoteGrid>(L"quotes");
        depth = Control<DepthGrid>(L"depth");
        trades = Control<TradesGrid>(L"trades");
        detail = Control<ui::Label>(L"detail");
        status = Control<ui::Label>(L"status");
        caption_ = Control<ui::Label>(L"instrument_caption");
        mode_ = Control<ui::Label>(L"readout_mode");
        error_ = Control<ui::Label>(L"param_error");
        for (auto pane : panes)
            BindEditor(pane);
        Control<ui::Button>(L"apply_params")->AttachClick([this](ui::EventArgs *) {
            try {
                ApplyParameters();
            } catch (const std::exception &e) {
                error_->SetText(Wide(e.what()));
            }
            return true;
        });
        quotes->AttachSelect([this](ui::EventArgs *) {
            const std::string selected = quotes->SelectedInstrument();
            const auto &current = charts_[index_];
            if (selected == current.instrument)
                return true;
            std::optional<size_t> candidate;
            for (size_t j = 0; j < charts_.size(); ++j) {
                const auto &key = charts_[j];
                if (key.source == current.source && key.instrument == selected) {
                    if (!candidate)
                        candidate = j;
                    if (key.dataset == current.dataset && key.period == current.period) {
                        candidate = j;
                        break;
                    }
                }
            }
            if (candidate)
                Select(*candidate);
            return true;
        });
        for (auto name : {L"step", L"period", L"latest", L"export", L"export_quotes"}) {
            static_cast<ui::Button *>(FindControl(name))
                ->AttachClick([this, command = std::wstring(name)](ui::EventArgs *) {
                    try {
                        if (command == L"step")
                            Step();
                        if (command == L"period") {
                            size_t j = index_;
                            do {
                                j = (j + 1) % charts_.size();
                            } while (j != index_ && (charts_[j].instrument != charts_[index_].instrument ||
                                                     charts_[j].source != charts_[index_].source));
                            if (j != index_)
                                Select(j);
                        }
                        if (command == L"latest") {
                            const size_t n = chart->GetData().Size();
                            chart->SetVisibleRange(n > 120 ? n - 120 : 0, n);
                        }
                        if (command == L"export" || command == L"export_quotes")
                            Export(command == L"export_quotes");
                    } catch (const std::exception &e) {
                        status->SetText(Wide(e.what()));
                    }
                    return true;
                });
        }
        chart->SetCursorListener([this](bool active, int64_t t) {
            Readout(active ? std::optional<Time>{t * second} : std::nullopt);
        });
        Select(0);
    }
    void Step() {
        if (cursor_ < events_.size()) {
            runtime_.ingest(events_[cursor_]);
            ++cursor_;
        }
        Apply(project(runtime_.frame(charts_[index_], settings_.specs()), generation_, *store_, fields_));
    }
    void Select(size_t i) {
        const auto key = charts_.at(i);
        const auto specs = settings_.specs();
        const auto fields = settings_.legend();
        auto next = project(runtime_.frame(key, specs), generation_ + 1, *store_, fields);
        const bool same = generation_ && charts_[index_] == key;
        const auto range = chart->GetVisibleRange();
        std::optional<std::pair<int64_t, int64_t>> visible_times;
        if (same && range.first < range.second) {
            const auto &data = chart->GetData();
            auto time_at = [&](size_t pos) {
                return data.IsMinute() ? data.Minute(pos).time : data.Bar(pos).time;
            };
            visible_times.emplace(time_at(range.first), time_at(range.second - 1));
        }
        int64_t cursor = 0;
        const bool keep_cursor = same && chart->GetCursorTime(cursor);
        token_.reset();
        inbox_.reset();
        index_ = i;
        ++generation_;
        fields_ = fields;
        LegendStyles();
        chart->SetCursorTime(false);
        chart->BeginView(key, generation_);
        chart->SetVolumeVisible(settings_.selected(IndicatorPane::Secondary) == "VOL");
        const HWND handle = GetHWND();
        inbox_ = std::make_unique<ChartInbox>(
            key, generation_, [handle] { return ::PostMessage(handle, frame_ready, 0, 0) != FALSE; });
        Apply(std::move(next));
        if (visible_times) {
            chart->SetTimeRange(visible_times->first, visible_times->second);
            if (keep_cursor && chart->At(cursor * second)) {
                chart->SetCursorTime(true, cursor);
                Readout(cursor * second);
            }
        }
        token_ = runtime_.watch(key, specs,
                                [sink = inbox_->Sink(), gen = generation_, store = store_,
                                 fields](const Frame &f) { sink(project(f, gen, *store, fields)); });
    }
    LRESULT HandleMessage(UINT msg, WPARAM w, LPARAM l) override {
        if (msg == frame_ready) {
            try {
                if (inbox_)
                    if (auto pending = inbox_->Take())
                        Apply(std::move(*pending));
            } catch (const std::exception &e) {
                if (status)
                    status->SetText(Wide(e.what()));
            }
            return 0;
        }
        return WindowImplBase::HandleMessage(msg, w, l);
    }
    void OnFinalMessage(HWND h) override {
        token_.reset();
        inbox_.reset();
        PostQuitMessage(0);
        WindowImplBase::OnFinalMessage(h);
    }
    MarketChart *chart = nullptr;
    QuoteGrid *quotes = nullptr;
    DepthGrid *depth = nullptr;
    TradesGrid *trades = nullptr;
    const std::vector<SeriesKey> &Series() const { return charts_; }
    const std::set<SeriesKey> &Keys() const { return keys_; }
    Frame DisplayedAnalysis() const {
        return runtime_.frame(charts_[index_], settings_.specs(), chart->Version());
    }

  private:
    struct PaneControls {
        ui::RichEdit *edit = nullptr;
        ui::Label *parameter_label = nullptr;
        std::array<ui::Label *, 3> legends{};
        std::map<std::string, ui::Option *> options;
    };
    IndicatorSettings settings_;
    std::array<PaneControls, 2> editors_{};
    std::vector<LegendField> fields_;
    std::optional<Time> latest_time_;
    unsigned price_digits_ = 2;
    Runtime &runtime_;
    std::shared_ptr<Store> store_;
    std::filesystem::path database_;
    std::vector<Event> events_;
    std::set<SeriesKey> keys_;
    std::vector<SeriesKey> charts_;
    size_t index_ = 0, cursor_ = 0;
    uint64_t generation_ = 0;
    Subscription token_;
    std::unique_ptr<ChartInbox> inbox_;
    ui::Label *detail = nullptr;
    ui::Label *status = nullptr;
    ui::Label *caption_ = nullptr;
    ui::Label *mode_ = nullptr;
    ui::Label *error_ = nullptr;
    template <class T> T *Control(const std::wstring &id) {
        auto *control = dynamic_cast<T *>(FindControl(id));
        if (!control)
            throw std::runtime_error("missing market skin control: " + nbase::UTF16ToUTF8(id));
        return control;
    }
    PaneControls &Editor(IndicatorPane pane) { return editors_[static_cast<size_t>(pane)]; }
    void BindEditor(IndicatorPane pane) {
        const std::wstring name = prefix(pane);
        auto &editor = Editor(pane);
        editor.edit = Control<ui::RichEdit>(name + L"params");
        editor.parameter_label = Control<ui::Label>(name + L"param_label");
        for (size_t i = 0; i < editor.legends.size(); ++i)
            editor.legends[i] =
                Control<ui::Label>(name + L"legend" + (i ? L"_" + std::to_wstring(i + 1) : L""));
        for (const auto &id : IndicatorSettings::choices(pane)) {
            auto xml_name = name;
            for (const char c : id)
                xml_name += wchar_t(c - 'A' + L'a');
            auto *option = Control<ui::Option>(xml_name);
            editor.options.emplace(id, option);
            option->AttachSelect([this, pane, id](ui::EventArgs *) {
                try {
                    if (settings_.select(pane, id)) {
                        RefreshEditor(pane);
                        error_->SetText(L"");
                        Select(index_);
                    }
                } catch (const std::exception &e) {
                    error_->SetText(Wide(e.what()));
                }
                return true;
            });
        }
        RefreshEditor(pane);
    }
    void RefreshEditor(IndicatorPane pane) {
        auto &editor = Editor(pane);
        auto *option = editor.options.at(settings_.selected(pane));
        option->Selected(true, false);
        Control<ui::Label>(std::wstring(prefix(pane)) + L"indicator_name")->SetText(option->GetToolTipText());
        const auto parameters = settings_.fields(pane);
        std::wstring names;
        for (const auto &p : parameters) {
            if (!names.empty())
                names += L" / ";
            names += p.label;
        }
        editor.parameter_label->SetText(names.empty() ? L"无需参数" : names);
        editor.edit->SetText(settings_.parameter_text(pane));
        editor.edit->SetEnabled(!parameters.empty());
        editor.edit->SetVisible(!parameters.empty());
        Control<ui::Button>(L"apply_params")
            ->SetEnabled(!settings_.fields(IndicatorPane::Main).empty() ||
                         !settings_.fields(IndicatorPane::Secondary).empty());
    }
    void ApplyParameters() {
        auto edited = settings_;
        bool changed = false;
        for (const auto pane : panes) {
            const auto error = edited.apply_text(pane, Editor(pane).edit->GetText());
            if (!error.empty()) {
                error_->SetText(std::wstring(pane == IndicatorPane::Main ? L"主图：" : L"副图：") + error);
                Editor(pane).edit->SetFocus();
                return;
            }
            changed |= edited.parameter_text(pane) != settings_.parameter_text(pane);
        }
        settings_ = std::move(edited);
        if (changed)
            Select(index_);
        error_->SetText(L"");
        for (const auto pane : panes)
            RefreshEditor(pane);
    }
    void LegendStyles() {
        for (auto pane : panes) {
            auto &labels = Editor(pane).legends;
            size_t i = 0;
            for (const auto &field : fields_) {
                if (field.pane != pane)
                    continue;
                auto *label = labels.at(i++);
                wchar_t color[10]{};
                swprintf_s(color, L"#%08X", unsigned(field.color));
                label->SetStateTextColor(ui::kControlStateNormal, color);
                label->SetVisible(true);
            }
            if (!i) {
                labels[0]->SetStateTextColor(ui::kControlStateNormal, L"muted");
                labels[0]->SetText(L"无叠加");
                labels[i++]->SetVisible(true);
            }
            while (i < labels.size())
                labels[i++]->SetVisible(false);
        }
    }
    void Readout(std::optional<Time> cursor) {
        mode_->SetText(cursor ? L"十字线" : L"最新");
        const auto selected = cursor ? cursor : latest_time_;
        const auto *bar = selected ? chart->At(*selected) : nullptr;
        if (bar) {
            std::wstring text = cursor ? L"游标  " : L"最新  ";
            const auto trading_day = std::to_wstring(bar->trading_day);
            text += trading_day.size() == 8 ? trading_day.substr(0, 4) + L"-" + trading_day.substr(4, 2) +
                                                  L"-" + trading_day.substr(6)
                                            : trading_day;
            text += L"    收盘 " + (bar->close ? Wide(bar->close->str()) : L"—");
            text += L"    成交额 " + (bar->amount ? Wide(bar->amount->str()) : L"—");
            detail->SetText(text);
        } else {
            detail->SetText(L"暂无行情");
        }
        std::array<size_t, 2> counts{};
        for (const auto &field : fields_) {
            std::wstring value = L"—";
            if (bar && field.formula == "VOL") {
                const auto visible = chart->GetData().TimeRange(*selected / second, *selected / second);
                if (bar->volume && visible.begin < visible.end)
                    value = Wide(bar->volume->str());
            } else if (bar) {
                double number = 0;
                if (chart->GetIndicatorValueAt(Wide(field.field), *selected / second, number)) {
                    std::wostringstream formatted;
                    formatted.imbue(std::locale::classic());
                    const auto digits = field.formula == "RSI" || field.formula == "KDJ" ? 2u : price_digits_;
                    formatted << std::fixed << std::setprecision(digits) << number;
                    value = formatted.str();
                }
            }
            Editor(field.pane)
                .legends.at(counts[static_cast<size_t>(field.pane)]++)
                ->SetText(Wide(field.field) + L"\n" + value);
        }
    }
    void Apply(ChartFrame frame) {
        const auto version = frame.version;
        const auto price_digits = frame.price_digits;
        const auto latest =
            frame.bars.empty() ? std::optional<Time>{} : std::optional<Time>{frame.bars.back().time};
        if (!chart->Present(std::move(frame)))
            return;
        latest_time_ = latest;
        price_digits_ = price_digits;
        const auto &current = charts_[index_];
        caption_->SetText(Wide(current.instrument));
        status->SetText(period_caption(current) + L"    修订 " + std::to_wstring(version) + L"    事件 " +
                        std::to_wstring(cursor_) + L" / " + std::to_wstring(events_.size()));
        Control<ui::Button>(L"step")->SetEnabled(cursor_ < events_.size());
        Control<ui::Button>(L"period")->SetEnabled(
            std::any_of(charts_.begin(), charts_.end(), [&](const auto &key) {
                return key.source == current.source && key.instrument == current.instrument && key != current;
            }));
        int64_t cursor = 0;
        Readout(chart->GetCursorTime(cursor) ? std::optional<Time>{cursor * second} : std::nullopt);
        std::map<std::string, QuoteRow> summaries;
        depth->Present({});
        trades->Present({});
        for (const auto &key : keys_) {
            if (key.source != current.source)
                continue;
            if (key.dataset == Dataset::Bars || key.dataset == Dataset::Minutes ||
                key.dataset == Dataset::Quote) {
                auto f = runtime_.frame(key, {}, version);
                auto name =
                    f.instrument && !f.instrument->name.empty() && f.instrument->name != key.instrument
                        ? Wide(f.instrument->name)
                        : L"—";
                if (name == L"—" && key.source == "demo.v2") {
                    if (key.instrument == "DEMO.INDEX")
                        name = L"示例指数";
                    else if (key.instrument == "DEMO.STOCK")
                        name = L"示例股票";
                }
                QuoteRow row{key.instrument, std::move(name), {}, {}, 0, L"回放"};
                std::optional<Decimal> previous;
                if (key.dataset == Dataset::Quote) {
                    if (f.quotes.empty())
                        continue;
                    const auto &quote = f.quotes.back();
                    const auto p = quote.fields.find("current"), prev = quote.fields.find("previous_close");
                    if (p == quote.fields.end())
                        continue;
                    row.time = quote.time;
                    row.price = p->second;
                    if (prev != quote.fields.end())
                        previous = prev->second;
                } else {
                    if (f.bars.empty() || summaries.count(key.instrument))
                        continue;
                    const auto &b = f.bars.back();
                    row.price = b.close;
                    row.time = b.time;
                    previous = b.previous_close;
                }
                if (row.price && previous && previous->units) {
                    const double bp = (row.price->value() / previous->value() - 1) * 10000;
                    if (bp > static_cast<double>(INT64_MIN) && bp < static_cast<double>(INT64_MAX))
                        row.change_percent = Decimal{int64_t(std::llround(bp)), 2};
                }
                summaries[key.instrument] = std::move(row);
            }
            if (key.source != current.source || key.instrument != current.instrument)
                continue;
            if (key.dataset == Dataset::Book) {
                auto f = runtime_.frame(key, {}, version);
                if (f.book && !f.needs_baseline)
                    depth->Present(*f.book);
            }
            if (key.dataset == Dataset::Trades)
                trades->Present(runtime_.frame(key, {}, version).trades);
        }
        std::vector<QuoteRow> rows;
        for (auto &entry : summaries)
            rows.push_back(std::move(entry.second));
        quotes->SetQuotes(std::move(rows));
    }
    void Export(bool quoteTable) {
        auto range = chart->GetVisibleRange();
        if (!quoteTable && range.first == range.second)
            return;
        const auto &data = chart->GetData();
        auto at = [&](size_t i) {
            return (data.IsMinute() ? data.Minute(i).time : data.Bar(i).time) * second;
        };
        std::vector<std::vector<std::string>> text;
        std::optional<Frame> frame;
        Time begin = 0, end = 0;
        if (quoteTable) {
            for (const auto &row : quotes->VisibleText()) {
                text.emplace_back();
                for (const auto &cell : row)
                    text.back().push_back(nbase::UTF16ToUTF8(cell));
            }
        } else {
            frame = DisplayedAnalysis();
            begin = at(range.first);
            end = at(range.second - 1) + 1;
        }
        wchar_t path[MAX_PATH] = L"market.csv";
        OPENFILENAMEW pick{};
        pick.lStructSize = sizeof(pick);
        pick.hwndOwner = GetHWND();
        pick.lpstrFilter = L"CSV (*.csv)\0*.csv\0\0";
        pick.lpstrDefExt = L"csv";
        pick.lpstrFile = path;
        pick.nMaxFile = MAX_PATH;
        pick.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&pick))
            return;
        stock_example::publish_file(path, database_, [&](std::ostream &out) {
            if (frame)
                write_analysis_csv(out, *frame, begin, end);
            else
                write_view_csv(out, text);
        });
        status->SetText(L"已导出 " + std::wstring(path));
    }
};
} // namespace

#include "../tests/ui_checks.hpp"

int wmain(int argc, wchar_t **argv) {
    try {
        bool check = false, bench = false, stepped = false;
        std::filesystem::path replay, db, instrument, calendar;
        for (int i = 1; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--check")
                check = true;
            else if (arg == L"--benchmark")
                bench = true;
            else if (arg == L"--replay" && i + 1 < argc)
                replay = argv[++i];
            else if (arg == L"--step")
                stepped = true;
            else if (arg == L"--instrument" && i + 1 < argc)
                instrument = argv[++i];
            else if (arg == L"--calendar" && i + 1 < argc)
                calendar = argv[++i];
            else if (arg == L"--db" && i + 1 < argc)
                db = argv[++i];
            else
                throw std::invalid_argument("stock_desktop [--replay events.jsonl] [--step] [--db file] "
                                            "[--instrument file] [--calendar file] [--check | --benchmark]");
        }
        auto events = example_events();
        size_t initial = events.size() - 1;
        if (!replay.empty()) {
            std::ifstream in(replay);
            if (!in)
                throw std::invalid_argument("cannot open replay");
            events = stock::read_jsonl(in);
            initial = stepped ? 1 : events.size();
        }
        if (FAILED(OleInitialize(nullptr)))
            return 2;
        ui::GlobalManager::Startup(nbase::win32::GetCurrentModuleDirectory() + L"resources\\",
                                   stock::dui::CreateControl, true, L"themes\\stock");
        int result = 0;
        {
            auto store = db.empty() ? stock::Store::memory() : stock::Store::sqlite(db);
            const auto contents = [](const std::filesystem::path &p) {
                std::ifstream in(p, std::ios::binary);
                if (!in)
                    throw std::runtime_error("cannot open metadata");
                return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            };
            if (!instrument.empty())
                store->put_instrument(stock::decode_instrument(contents(instrument)));
            if (!calendar.empty())
                store->put_calendar(stock::decode_calendar(contents(calendar)));
            stock::Runtime runtime(store);
            auto *win = new Workspace(runtime, store, std::move(events), initial, db);
            if (!win->Create(nullptr, L"股票行情回放", WS_OVERLAPPEDWINDOW, 0, false))
                throw std::runtime_error("Duilib window creation failed");
            if (!win->chart)
                throw std::runtime_error("stock UI skin or control factory unavailable");
            if (check || bench) {
                try {
                    if (!replay.empty())
                        check_replay(*win, runtime, !calendar.empty());
                    else
                        check_workspace(*win, runtime, bench);
                } catch (const std::exception &e) {
                    std::cerr << e.what() << "\n";
                    result = 1;
                }
                DestroyWindow(win->GetHWND());
            } else {
                win->CenterWindow();
                win->ShowWindow();
                MSG msg{};
                while (GetMessage(&msg, nullptr, 0, 0) > 0) {
                    TranslateMessage(&msg);
                    DispatchMessage(&msg);
                }
            }
        }
        ui::GlobalManager::Shutdown();
        OleUninitialize();
        return result;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
