#pragma once
#include "ensemble.h"

namespace ui {

// Editable full score. Each voice uses MusicScore notation and global symbol indices.
class EnsembleScore : public HBox {
public:
    using Cursor = MusicScore::Cursor;
    EnsembleScore();
    ~EnsembleScore() override;
    bool SetVoices(std::vector<music::Voice> voices);
    const std::vector<music::Voice>& GetVoices() const { return voices_; }
    bool SetVoiceScore(size_t voice, const std::wstring& score);
    void SetReadOnly(bool readOnly);
    bool IsReadOnly() const { return readOnly_; }
    void SetNumbered(bool numbered);
    bool IsNumbered() const { return numbered_; }
    size_t GetActiveVoice() const { return current_; }
    void SelectVoice(size_t voice, Cursor cursor, bool takeFocus = true);
    // Resolve at command time. Changing notation or replacing voices rebuilds the editors.
    MusicScore* GetActiveEditor() const { return active_; }
    Cursor GetCursor() const { return active_ ? active_->GetCursor() : Cursor{}; }
    Cursor GetVoiceCursor(size_t voice) const;
    bool InsertLineBreak();
    bool Undo();
    bool Redo();
    void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }
    void AttachVoiceSelected(const EventCallback& cb) { OnEvent[kEventSelect] += cb; }
    // Optional document-wide history for hosts that combine this score with other editors.
    void SetHistoryCallbacks(std::function<void()> beforeEdit, std::function<bool(bool redo)> restore);
    const music::FullScore& GetFullScore() const { return grid_; }
    enum class Audition { Whole, SelectedPart, SelectedEnsemble };
    enum class PlayResult { Started, Empty, DeviceError };
    PlayResult Play(Audition scope, int bpm = 96);
    void Stop();
    bool IsPlaying() const;
    void SetLoop(bool loop) { loop_ = loop; }
    int GetPlayingSymbol(size_t voice) const;
    // Called on the UI thread as the playhead advances or stops.
    void SetPlaybackCallback(std::function<void(bool failed)> cb) { playbackCallback_ = std::move(cb); }
    void SetPlaybackTick(long long tick, const std::vector<int>& positions, int soloVoice = -1);
    void ClearPlayback();
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    class Part;
    class Player;
    void ArrangeScore();
    void BuildParts();
    void AddLane(size_t voice);
    bool Activate(size_t voice, MusicScore* part);
    void Commit(MusicScore* source, size_t voice);
    void RememberEdit();
    bool Restore(bool redo);
    void FollowX(int x);
    void FollowSelection();
    void RevealLane(MusicScore* lane);
    UiRect DragViewport() const;
    void EndDrag();
    void DragVoice(size_t lane, CPoint start, CPoint point);
    void UpdateDrag();
    void ScrollDrag();
    MusicScore::SelectionDisplay LaneDisplay(size_t lane) const;

    std::vector<music::Voice> voices_;
    std::vector<Cursor> cursors_;
    ListBox* sheet_;
    ListBox* gutter_;
    MusicScore* active_ = nullptr;
    std::vector<MusicScore*> parts_, lanes_;
    music::FullScore grid_;
    size_t current_ = 0;
    bool numbered_ = false;
    bool readOnly_ = false;
    static constexpr size_t NoLane = static_cast<size_t>(-1);
    size_t dragLane_ = NoLane, dragSystem_ = 0, playbackSystem_ = NoLane;
    CPoint dragStart_, dragTip_, dragPointer_;
    nbase::WeakCallbackFlag dragTimer_;
    struct EditState { size_t voice; std::wstring score; Cursor cursor; };
    std::vector<EditState> undo_, redo_;
    std::function<void()> beforeEdit_;
    std::function<bool(bool)> restore_;
    std::function<void(bool)> playbackCallback_;
    bool loop_ = false;
    std::shared_ptr<Player> player_;
};
} // namespace ui
