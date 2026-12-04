#include "stdafx.h"
#include "ensemble_score.h"
#include <chrono>
#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

namespace ui {
class EnsembleScore::Player {
public:
    explicit Player(EnsembleScore& owner) : owner_(owner) {}
    ~Player() { Close(); }

    PlayResult Start(music::PlaybackClip clip, int bpm, int solo)
    {
        if (midiOutOpen(&output_, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            output_ = nullptr;
            return PlayResult::DeviceError;
        }
        clip_ = std::move(clip);
        solo_ = solo;
        rate_ = (std::max)(40, (std::min)(240, bpm)) * MusicScore::TicksPerQuarter;
        positions_.assign(owner_.voices_.size(), -1);
        sounding_.assign(positions_.size(), {});
        cycle_ = 0;
        next_ = 0;
        start_ = Clock::now();
        TimerManager::GetInstance()->AddCancelableTimer(timer_.GetWeakFlag(),
            [this] { Advance(); }, 16, TimerManager::REPEAT_FOREVER);
        return Advance() ? PlayResult::Started : PlayResult::DeviceError;
    }
    bool IsPlaying() const { return output_ != nullptr; }
    int Symbol(size_t voice) const { return IsPlaying() && voice < positions_.size() ? positions_[voice] : -1; }
    void Close()
    {
        timer_.Cancel();
        if (output_) {
            midiOutReset(output_);
            midiOutClose(output_);
            output_ = nullptr;
        }
    }
    void Finish(bool failed)
    {
        Close();
        owner_.ClearPlayback();
        auto callback = owner_.playbackCallback_;
        if (callback) callback(failed);
    }
private:
    bool SendKeys(size_t voice, const std::vector<int>& keys, bool attack)
    {
        const DWORD channel = static_cast<DWORD>(voice < 9 ? voice : voice + 1);
        for (int key : keys) {
            const DWORD msg = (attack ? 0x90 | (80 << 16) : 0x80) | channel | (key << 8);
            if (midiOutShortMsg(output_, msg) != MMSYSERR_NOERROR) return false;
        }
        return true;
    }
    bool Advance()
    {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_).count();
        const long long elapsed = ms * rate_ / 60000;
        const auto length = clip_.range.end - clip_.range.begin;
        if (elapsed / length != cycle_) {
            if (!owner_.loop_) { Finish(false); return true; }
            for (size_t v = 0; v < sounding_.size(); ++v) {
                if (!SendKeys(v, sounding_[v], false)) { Finish(true); return false; }
                sounding_[v].clear();
            }
            std::fill(positions_.begin(), positions_.end(), -1);
            cycle_ = elapsed / length;
            next_ = 0;
        }
        const auto tick = clip_.range.begin + elapsed % length;
        while (next_ < clip_.cues.size() && clip_.cues[next_].tick <= tick) {
            const auto& cue = clip_.cues[next_++];
            if (!SendKeys(cue.voice, cue.release, false) || !SendKeys(cue.voice, cue.attack, true)) {
                Finish(true);
                return false;
            }
            sounding_[cue.voice] = cue.attack;
            positions_[cue.voice] = cue.symbol;
        }
        if (owner_.IsVisible()) owner_.SetPlaybackTick(tick, positions_, solo_);
        auto callback = owner_.playbackCallback_;
        if (callback) callback(false);
        return true;
    }
    using Clock = std::chrono::steady_clock;
    EnsembleScore& owner_;
    nbase::WeakCallbackFlag timer_;
    HMIDIOUT output_ = nullptr;
    music::PlaybackClip clip_;
    std::vector<int> positions_;
    std::vector<std::vector<int>> sounding_;
    Clock::time_point start_;
    size_t next_ = 0;
    long long cycle_ = 0;
    int rate_ = 0, solo_ = -1;
};

EnsembleScore::~EnsembleScore() = default;

EnsembleScore::PlayResult EnsembleScore::Play(Audition scope, int bpm)
{
    Stop();
    music::PlaybackClip clip;
    int solo = -1;
    if (scope == Audition::Whole) {
        if (grid_.cues.empty()) return PlayResult::Empty;
        clip = {{0, grid_.cues.back().tick}, grid_.cues};
    } else {
        const auto cursor = GetCursor();
        if (scope == Audition::SelectedPart) solo = static_cast<int>(current_);
        clip = grid_.SelectionClip(current_, cursor.symbol, cursor.rangeEnd, solo >= 0);
    }
    if (clip.range.end <= clip.range.begin) return PlayResult::Empty;
    if (!player_) player_ = std::make_shared<Player>(*this);
    return player_->Start(std::move(clip), bpm, solo);
}

bool EnsembleScore::IsPlaying() const { return player_ && player_->IsPlaying(); }
int EnsembleScore::GetPlayingSymbol(size_t voice) const { return player_ ? player_->Symbol(voice) : -1; }
void EnsembleScore::Stop() { if (IsPlaying()) player_->Finish(false); }
} // namespace ui
