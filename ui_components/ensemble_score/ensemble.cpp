#include "stdafx.h"
#include "ensemble.h"
#include "base/util/string_util.h"
#include <iomanip>
#include <sstream>

namespace ui { namespace music {
namespace {
constexpr int Quarter = ui::MusicScore::TicksPerQuarter;
constexpr int Measure = 4 * Quarter;
using Metrics = ui::MusicScore::SymbolMetrics;
struct MeasurePosition { size_t measure = 0; long long offset = 0; };
struct Part {
    std::vector<Metrics> symbols;
    std::vector<MeasurePosition> positions;
    MeasurePosition end;
};
// Assign bar ordinals first. Parts without explicit bars follow the 4/4 meter.
// Then trim each measure to the longest participating part, retaining pickups.
Part MeasurePart(const ui::MusicScore& editor, std::vector<long long>& lengths)
{
    Part part;
    part.symbols = editor.GetSymbolMetrics();
    auto lastBar = std::find_if(part.symbols.rbegin(), part.symbols.rend(), [](const Metrics& s) { return s.bar; });
    const size_t marked = lastBar == part.symbols.rend() ? 0 : lastBar.base() - part.symbols.begin();
    bool pastStart = false;
    auto& pos = part.end;
    auto recordLength = [&] {
        if (lengths.size() <= pos.measure) lengths.resize(pos.measure + 1);
        lengths[pos.measure] = (std::max)(lengths[pos.measure], pos.offset);
    };
    for (size_t i = 0; i < part.symbols.size(); ++i) {
        const auto& symbol = part.symbols[i];
        if (symbol.bar) {
            if (pastStart) { recordLength(); ++pos.measure; pos.offset = 0; }
            pastStart = true;
        }
        part.positions.push_back(pos);
        if (!symbol.ticks) continue;
        pastStart = true;
        if (i < marked) {
            // An extra note in a marked measure widens it in every part.
            pos.offset += symbol.ticks;
            recordLength();
            continue;
        }
        int remaining = symbol.ticks;
        while (remaining > 0) {
            const int length = (std::min)(remaining, Measure - static_cast<int>(pos.offset));
            remaining -= length;
            pos.offset += length;
            recordLength();
            if (pos.offset == Measure) { ++pos.measure; pos.offset = 0; }
        }
    }
    return part;
}
struct Spacing {
    int before = 0;
    bool bar = false;
    std::vector<std::pair<long long, int>> predecessors;
};
}

int FullScore::PlayheadX(long long tick) const
{
    if (anchors.empty()) return 0;
    auto next = anchors.upper_bound(tick);
    if (next == anchors.begin()) return next->second;
    auto prev = std::prev(next);
    if (next == anchors.end()) return prev->second;
    return prev->second + static_cast<int>((tick - prev->first) * (next->second - prev->second) / (next->first - prev->first));
}

size_t FullScore::SystemForSymbol(size_t voice, size_t symbol) const
{
    const auto& times = symbolTimes[voice];
    if (symbol >= times.size()) {
        // A short voice can already have ended before later systems.
        return SystemAtTick(times.empty() ? 0 : times.back().end);
    }
    auto it = std::upper_bound(systems.begin(), systems.end(), symbol,
        [voice](size_t i, const System& system) { return i < system.voices[voice].first; });
    return it == systems.begin() ? 0 : static_cast<size_t>(it - systems.begin() - 1);
}

size_t FullScore::SystemAtTick(long long tick) const
{
    auto it = std::upper_bound(systems.begin(), systems.end(), tick,
        [](long long t, const System& system) { return t < system.tick; });
    return it == systems.begin() ? 0 : static_cast<size_t>(it - systems.begin() - 1);
}

ui::MusicScore::Cursor FullScore::DragRange(size_t voice, size_t fromSystem, int fromX, size_t toSystem, int toX) const
{
    if (fromSystem > toSystem || (fromSystem == toSystem && fromX > toX)) {
        std::swap(fromSystem, toSystem);
        std::swap(fromX, toX);
    }
    const auto& first = systems[fromSystem].voices[voice];
    const auto& last = systems[toSystem].voices[voice];
    const auto& columns = rows[voice].symbols;
    // Same six-unit notehead tolerance as dragging in a standalone editor.
    size_t begin = first.first, end = last.end;
    while (begin < first.end && columns[begin].anchor + 6 < fromX + first.offset) ++begin;
    while (end > last.first && columns[end - 1].anchor - 6 > toX + last.offset) --end;
    if (begin >= end) return {columns.size(), 0, 0};
    return {begin, end, 0};
}

size_t FullScore::BreaksToInsert(size_t voice, size_t symbol) const
{
    const auto& times = symbolTimes[voice];
    const auto tick = symbol ? times[symbol - 1].end : 0;
    size_t count = 1;
    // A system can have been induced by another part. Materialize such
    // breaks locally so Enter always opens one additional visible system.
    for (size_t s = SystemAtTick(tick); s && systems[s].tick == tick; --s)
        if (systems[s].voices[voice].first == systems[s - 1].voices[voice].end) ++count;
    return count;
}

PlaybackClip FullScore::SelectionClip(size_t voice, size_t first, size_t end, bool solo) const
{
    PlaybackClip clip;
    if (voice >= symbolTimes.size()) return clip;
    const auto& symbols = symbolTimes[voice];
    if (first >= end || end > symbols.size()) return clip;
    if (std::none_of(symbols.begin() + first, symbols.begin() + end,
        [](TickRange r) { return r.end > r.begin; })) return clip;
    clip.range = {symbols[first].begin, symbols[end - 1].end};

    // Consecutive cues in one voice delimit a note, chord, rest or silent gap.
    // Intersect each interval with the selection, including notes already held
    // by another voice when the selection starts.
    std::vector<const Cue*> previous(symbolTimes.size(), nullptr);
    for (const auto& cue : cues) {
        if (solo && cue.voice != voice) continue;
        const Cue* onset = previous[cue.voice];
        previous[cue.voice] = &cue;
        if (!onset || onset->symbol < 0) continue;
        const auto start = (std::max)(onset->tick, clip.range.begin);
        const auto stop = (std::min)(cue.tick, clip.range.end);
        if (start >= stop) continue;
        clip.cues.push_back({start, cue.voice, onset->symbol, {}, onset->attack});
        clip.cues.push_back({stop, cue.voice, -1, onset->attack, {}});
    }
    std::stable_sort(clip.cues.begin(), clip.cues.end(),
        [](const Cue& a, const Cue& b) { return a.tick < b.tick; });
    return clip;
}

FullScore ArrangeFullScore(const std::vector<ui::MusicScore*>& editors)
{
    FullScore grid;
    std::vector<Part> parts;
    std::vector<long long> lengths(1);
    for (auto* editor : editors) parts.push_back(MeasurePart(*editor, lengths));
    std::map<long long, Spacing> spacing;
    std::vector<long long> barStarts{0};
    for (long long used : lengths) {
        const long long length = used ? used : Measure;
        const long long start = barStarts.back();
        spacing[start].bar = true;
        for (long long beat = Quarter; beat < length; beat += Quarter) spacing[start + beat];
        barStarts.push_back(start + length);
    }
    spacing[barStarts.back()].bar = true;
    auto timeAt = [&](MeasurePosition pos) { return barStarts[pos.measure] + pos.offset; };
    for (const auto& part : parts) {
        int previousAfter = 0;
        long long previousOnset = -1;
        for (size_t i = 0; i < part.symbols.size(); ++i) {
            const auto tick = timeAt(part.positions[i]);
            const auto& symbol = part.symbols[i];
            if (!symbol.ticks) continue;
            auto& slot = spacing[tick];
            slot.before = (std::max)(slot.before, symbol.before);
            if (previousOnset >= 0 && !slot.bar)
                slot.predecessors.emplace_back(previousOnset, previousAfter + symbol.before);
            // Reserve the width of a sustained chord on its own staff. Other
            // staves can place shorter notes beneath that same chord.
            const auto boundary = barStarts[part.positions[i].measure + 1];
            spacing[boundary].predecessors.emplace_back(tick, symbol.after);
            previousOnset = tick;
            previousAfter = symbol.after;
        }
    }
    auto lines = std::make_shared<std::vector<int>>();
    int x = 90;
    long long previous = 0;
    for (const auto& entry : spacing) {
        const auto& slot = entry.second;
        x += static_cast<int>((entry.first - previous) * 44 / Quarter);
        const int barSpace = slot.bar ? slot.before + 10 : 0;
        if (entry.first == 0) x += barSpace;
        for (const auto& edge : slot.predecessors)
            x = (std::max)(x, grid.anchors.at(edge.first) + edge.second + barSpace);
        grid.anchors.emplace(entry.first, x);
        if (slot.bar) lines->push_back(x - slot.before - 5);
        previous = entry.first;
    }
    // Breaks at the same beat in different parts describe the same system.
    // Repeated Enters in one part retain distinct, editable empty systems.
    std::map<long long, size_t> breaks;
    for (size_t v = 0; v < parts.size(); ++v) {
        const auto& part = parts[v];
        ui::MusicScore::HorizontalLayout row;
        row.barlines = lines;
        row.width = x + 24;
        row.end = grid.PlayheadX(timeAt(part.end));
        row.measureNumbers = v == 0;
        grid.symbolTimes.emplace_back();
        auto& times = grid.symbolTimes.back();
        times.reserve(part.symbols.size());
        long long lastBreak = -1;
        size_t count = 0;
        for (size_t i = 0; i < part.symbols.size(); ++i) {
            const auto& symbol = part.symbols[i];
            const auto tick = timeAt(part.positions[i]);
            times.push_back({tick, tick + symbol.ticks});
            if (!symbol.ticks && !symbol.bar) {
                if (lastBreak != tick) count = 0;
                lastBreak = tick;
                ++count;
                breaks[tick] = (std::max)(breaks[tick], count);
            }
            int anchor = grid.PlayheadX(tick);
            if (symbol.bar) anchor -= spacing.at(tick).before + 5;
            row.symbols.push_back({anchor - symbol.before, anchor, anchor + symbol.after});
        }
        grid.rows.push_back(std::move(row));
        std::vector<int> sounding;
        long long end = 0;
        const auto notes = editors[v]->GetPlaybackNotes();
        for (const auto& note : notes) {
            const long long start = timeAt(part.positions[note.symbol]);
            if (start > end && end) {
                grid.cues.push_back({end, v, -1, std::move(sounding), {}});
                sounding.clear();
            }
            grid.cues.push_back({start, v, static_cast<int>(note.symbol), std::move(sounding), note.midiKeys});
            sounding = note.midiKeys;
            end = start + note.ticks;
        }
        if (!notes.empty()) grid.cues.push_back({end, v, -1, std::move(sounding), {}});
    }
    std::stable_sort(grid.cues.begin(), grid.cues.end(), [](const Cue& a, const Cue& b) { return a.tick < b.tick; });
    grid.systems.push_back({0, {}});
    for (const auto& point : breaks)
        for (size_t n = 0; n < point.second; ++n) grid.systems.push_back({point.first, {}});

    std::vector<size_t> first(parts.size(), 0);
    for (size_t s = 0; s < grid.systems.size(); ++s) {
        auto& system = grid.systems[s];
        const bool last = s + 1 == grid.systems.size();
        const auto stop = last ? barStarts.back() : grid.systems[s + 1].tick;
        const auto firstBar = std::lower_bound(barStarts.begin(), barStarts.end(), system.tick) - barStarts.begin();
        const auto endBar = std::upper_bound(barStarts.begin(), barStarts.end(), stop) - barStarts.begin();
        const auto numberedEnd = std::lower_bound(barStarts.begin(), barStarts.end(), stop) - barStarts.begin();
        // Reserve room for accidentals and the clef at an intra-measure break.
        int offset = s ? grid.PlayheadX(system.tick) - 100 - spacing[system.tick].before : 0;
        for (size_t v = 0; v < parts.size(); ++v) {
            const auto& times = grid.symbolTimes[v];
            size_t end = times.size(), next = end;
            if (!last) {
                auto it = std::lower_bound(times.begin() + first[v], times.end(), stop,
                    [](TickRange symbol, long long tick) { return symbol.begin < tick; });
                end = static_cast<size_t>(it - times.begin());
                while (end < times.size() && times[end].begin == stop && parts[v].symbols[end].bar) ++end;
                next = end;
                if (next < times.size() && times[next].begin == stop && !parts[v].symbols[next].ticks) ++next;
            }
            int caret = (std::max)(100, (std::min)(grid.rows[v].end, grid.PlayheadX(stop)) - offset);
            if (end > first[v]) caret = (std::max)(caret, grid.rows[v].symbols[end - 1].right - offset);
            const int width = (std::max)(caret + 12, grid.PlayheadX(stop) - offset + 24);
            system.voices.push_back({first[v], end, static_cast<size_t>(firstBar), static_cast<size_t>(endBar),
                static_cast<size_t>(numberedEnd), offset, width, caret});
            first[v] = next;
        }
    }
    return grid;
}

std::string Encode(const Ensemble& ensemble)
{
    std::wostringstream text;
    text << L"NIM-ENSEMBLE 1\n" << ensemble.bpm << L' ' << ensemble.voices.size() << L'\n';
    for (const auto& voice : ensemble.voices)
        text << std::quoted(voice.name) << L' ' << std::quoted(voice.score) << L'\n';
    return nbase::UTF16ToUTF8(text.str());
}

bool Decode(const std::string& bytes, Ensemble& result)
{
    std::wistringstream text(nbase::UTF8ToUTF16(bytes));
    if (text.peek() == 0xfeff) text.get();
    std::wstring header;
    int version, count;
    Ensemble parsed;
    if (!(text >> header >> version >> parsed.bpm >> count) || header != L"NIM-ENSEMBLE" || version != 1 ||
        parsed.bpm < 40 || parsed.bpm > 240 || count < 1 || count > static_cast<int>(MaxVoices)) return false;
    ui::StaffView reader;
    for (int v = 0; v < count; ++v) {
        Voice voice;
        if (!(text >> std::quoted(voice.name) >> std::quoted(voice.score)) || voice.name.empty() ||
            !reader.SetScore(voice.score)) return false;
        voice.score = reader.GetScore();
        parsed.voices.push_back(std::move(voice));
    }
    text >> std::ws;
    if (!text.eof()) return false;
    result = std::move(parsed);
    return true;
}
}} // namespace ui::music
