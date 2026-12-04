#pragma once

namespace ui {

// One rhythmic voice, with single pitches or chords, in either notation.
class UILIB_API MusicScore : public Control {
public:
    // Spaces separate symbols, newlines start systems. Example: "C4+E4+G4/2 R/2 |".
    // An invalid token rejects the entire update. User edits send kEventValueChange.
    bool SetScore(const std::wstring& score, bool notify = false);
    std::wstring GetScore() const;
    // Share an immutable snapshot until either editor next changes its notes.
    void SetScoreSnapshot(const MusicScore& source);
    bool SetTimeSignature(int beats, int beatUnit); // (0, 0) hides the meter
    void AttachValueChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

    // Editor commands operate on the selected symbol. Insertion at the end appends.
    bool InsertSymbol(const std::wstring& token);
    bool InsertLineBreak();
    bool InsertLineBreaks(size_t count);
    bool ToggleChordTone(int degree); // 0 = C ... 6 = B, in the selected member's octave
    bool DeleteSelection();
    void SelectAll() { SetSelectionRange(0, Notes().size()); }
    // Read-only editors keep keyboard focus, navigation and copying.
    void SetReadOnly(bool readOnly) { readOnly_ = !editable_ || readOnly; }
    bool IsReadOnly() const { return readOnly_; }
    bool CopySelection() const;
    bool CutSelection();
    bool PasteClipboard();
    bool PasteScore(const std::wstring& score);
    bool Undo();
    bool Redo();
    // A document host can record its own undo history before each successful edit.
    void SetBeforeEditCallback(std::function<void()> callback) { beforeEdit_ = std::move(callback); }
    bool MovePitch(int diatonicSteps);
    bool ShiftOctave(bool up); // All pitches in the selected passage, including entire chords.
    bool ChangeDuration(bool shorter);
    bool ToggleDot();
    bool SetAccidental(int alteration); // -1 flat, 0 natural, +1 sharp
    size_t GetSelection() const { return selected_; }
    size_t GetSelectionEnd() const { return rangeEnd_ > selected_ ? rangeEnd_ : (std::min)(selected_ + 1, Notes().size()); }
    void SetSelection(size_t symbol);
    void SetSelectionRange(size_t first, size_t end); // half-open symbol interval
    struct Cursor { size_t symbol, rangeEnd, member; };
    struct SelectionDisplay { Cursor range{}; UiRect frame; };
    Cursor GetCursor() const { return {selected_, rangeEnd_, member_}; }
    void SetCursor(Cursor cursor);
    struct TimedNote {
        size_t symbol;
        int midiKey; // -1 for a rest
        int ticks;
        std::vector<int> midiKeys; // all simultaneous keys; empty for a rest
    };
    enum { TicksPerQuarter = 96 };
    std::vector<TimedNote> GetPlaybackNotes() const;
    void SetPlaybackPosition(int symbol); // -1 clears the playback highlight

    // A host laying out a full score can supply a single shared horizontal axis.
    // Coordinates are logical pixels from the left of this control.
    struct SymbolMetrics { int ticks, before, after; bool bar; }; // zero ticks for bars and breaks
    struct Column { int left, anchor, right; };
    struct HorizontalLayout {
        std::vector<Column> symbols;
        std::shared_ptr<const std::vector<int>> barlines;
        int end = 0, width = 0;
        bool measureNumbers = false;
    };
    std::vector<SymbolMetrics> GetSymbolMetrics() const;
    void SetHorizontalLayout(HorizontalLayout layout);
    // One displayed system of an aligned voice. Symbol indices remain relative
    // to the complete voice for keyboard editing, the clipboard and playback.
    struct SystemLayout {
        size_t first, end, firstBar, endBar, numberedEnd;
        int offset, width, caret;
    };
    void SetHorizontalSystem(std::shared_ptr<const HorizontalLayout> layout, SystemLayout system);
    void SetPlayheadX(int x); // -1 hides the shared transport line

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    CSize EstimateSize(CSize available) override;
    UINT GetControlFlags() const override;

protected:
    enum class Notation { Staff, Numbered };
    MusicScore(Notation notation, bool editable);
    void PaintText(IRenderContext* render) override;
    void HandleMessage(EventArgs& event) override;
    // Drag points and the optional frame use GetPos() coordinates, including
    // ancestor scroll offsets. Hosts can map the same voice across systems.
    virtual void UpdateSelectionDrag(CPoint start, CPoint point, bool finished);
    virtual SelectionDisplay GetSelectionDisplay() const;
    virtual void NotifyScoreChanged();

private:
    struct Pitch {
        int step = 28; // Diatonic steps above C0. C4 = 28, E4 = 30.
        int accidental = 0;
        bool operator==(const Pitch& other) const { return step == other.step && accidental == other.accidental; }
        int MidiKey() const;
    };
    struct Note {
        enum Kind { Tone, Rest, Bar, LineBreak } kind = Tone;
        std::vector<Pitch> pitches;
        int duration = 4;
        bool dotted = false;
        bool Timed() const { return kind == Tone || kind == Rest; }
        int Ticks() const {
            const int ticks = 4 * TicksPerQuarter / duration;
            return Timed() ? ticks + (dotted ? ticks / 2 : 0) : 0;
        }
    };
    struct Row {
        size_t first, end;
        int top, axis, bottom, usedWidth;
    };
    struct Page {
        std::vector<Row> rows;
        float scale;
        int width, offsetY;
    };
    static bool ParseNote(const std::wstring& token, Note& note);
    static bool ParseScore(const std::wstring& score, std::vector<Note>& parsed);
    std::wstring FormatRange(size_t first, size_t end) const;
    void BeforeEdit();
    bool RestoreEdit(bool redo);
    bool Erase(size_t first, size_t end);
    struct EditState { std::vector<Note> notes; Cursor cursor; };
    std::vector<EditState> undo_, redo_;
    std::function<void()> beforeEdit_;
    bool ReplaceMember(Pitch pitch, bool notify);
    int CellWidth(const Note& note) const;
    int AnchorOffset(const Note& note) const;
    bool Aligned() const { return horizontal_ && horizontal_->barlines && horizontal_->symbols.size() == Notes().size(); }
    static int NumberGap(const Pitch& lower, const Pitch& upper);
    static std::vector<int> AccidentalColumns(const Note& note);
    int HeaderWidth() const;
    std::vector<Row> LayoutRows(int width) const;
    Page LayoutPage() const;
    void SelectAt(CPoint point, bool addAtPitch);
    void DragSelection(CPoint point);
    void EndSelectionDrag();
    bool EditCharacter(wchar_t key);
    bool EditKey(WPARAM key);
    void Insert(Note note);
    void Changed(bool notify, bool keepRange = false);

    Notation notation_;
    const bool editable_;
    bool readOnly_;
    std::shared_ptr<std::vector<Note>> notesData_ = std::make_shared<std::vector<Note>>();
    const std::vector<Note>& Notes() const { return *notesData_; }
    std::vector<Note>& EditNotes();
    std::shared_ptr<const HorizontalLayout> horizontal_;
    SystemLayout system_{};
    int playheadX_ = -1;
    size_t selected_ = 0; // Notes().size() is the insertion point at the end.
    size_t member_ = 0;
    size_t rangeEnd_ = 0;
    bool mouseDown_ = false, dragging_ = false;
    CPoint dragStart_, dragPoint_;
    int playing_ = -1;
    int beats_ = 0, beatUnit_ = 0;
    std::wstring ink_ = L"#243449";
    std::wstring lines_ = L"#8592a0";
    std::wstring selection_ = L"#553e9ae3";
    std::wstring font_;
};

class UILIB_API StaffView : public MusicScore {
public:
    StaffView() : MusicScore(Notation::Staff, false) {}
};
class UILIB_API StaffEditor : public MusicScore {
public:
    StaffEditor() : MusicScore(Notation::Staff, true) {}
};
class UILIB_API JianpuView : public MusicScore {
public:
    JianpuView() : MusicScore(Notation::Numbered, false) {}
};
class UILIB_API JianpuEditor : public MusicScore {
public:
    JianpuEditor() : MusicScore(Notation::Numbered, true) {}
};

} // namespace ui
