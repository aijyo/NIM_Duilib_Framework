#pragma once
#include "duilib/UIlib.h"
#include <map>

namespace ui { namespace music {
// Each voice has its own melodic MIDI channel; channel 10 is reserved for percussion.
constexpr size_t MaxVoices = 15;
struct Voice {
    std::wstring name;
    std::wstring score;
};
struct Ensemble {
    int bpm = 96;
    std::vector<Voice> voices;
};
struct Cue {
    long long tick;
    size_t voice;
    int symbol; // -1 during a gap or at the end of this voice
    std::vector<int> release, attack;
};
struct TickRange { long long begin = 0, end = 0; };
struct PlaybackClip {
    TickRange range;
    std::vector<Cue> cues;
};
struct FullScore {
    struct System {
        long long tick;
        std::vector<ui::MusicScore::SystemLayout> voices;
    };
    std::vector<System> systems;
    std::vector<ui::MusicScore::HorizontalLayout> rows;
    std::vector<Cue> cues;
    std::map<long long, int> anchors;
    std::vector<std::vector<TickRange>> symbolTimes;
    int PlayheadX(long long tick) const;
    size_t SystemForSymbol(size_t voice, size_t symbol) const;
    size_t SystemAtTick(long long tick) const;
    size_t BreaksToInsert(size_t voice, size_t symbol) const;
    ui::MusicScore::Cursor DragRange(size_t voice, size_t fromSystem, int fromX, size_t toSystem, int toX) const;
    PlaybackClip SelectionClip(size_t voice, size_t first, size_t end, bool solo) const;
};
FullScore ArrangeFullScore(const std::vector<ui::MusicScore*>& parts);
std::string Encode(const Ensemble& ensemble);
bool Decode(const std::string& bytes, Ensemble& result);
}} // namespace ui::music
