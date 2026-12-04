#include "StdAfx.h"
#include <sstream>

namespace ui {
namespace {
const wchar_t kPitchNames[] = L"CDEFGAB";
const int kHighestPitch = 8 * 7 + 6;

int Degree(wchar_t letter)
{
    if (letter >= L'a' && letter <= L'g') letter -= L'a' - L'A';
    const wchar_t* match = std::find(kPitchNames, kPitchNames + 7, letter);
    return match == kPitchNames + 7 ? -1 : static_cast<int>(match - kPitchNames);
}
}

MusicScore::MusicScore(Notation notation, bool editable)
    : notation_(notation), editable_(editable), readOnly_(!editable)
{
    SetFixedHeight(DUI_LENGTH_AUTO);
    if (!editable) {
        SetNoFocus();
        SetMouseEnabled(false);
        SetKeyboardEnabled(false);
    }
}

bool MusicScore::ParseNote(const std::wstring& token, Note& note)
{
    if (token == L"//" || token == L"\n") {
        note.kind = Note::LineBreak;
        return true;
    }
    if (token == L"|") {
        note.kind = Note::Bar;
        return true;
    }
    if (token.empty()) return false;
    size_t pos = 0;
    if (token[0] == L'R' || token[0] == L'r') {
        note.kind = Note::Rest;
        ++pos;
    } else {
        for (;;) {
            if (pos == token.size()) return false;
            const int degree = Degree(token[pos++]);
            if (degree < 0) return false;
            Pitch pitch;
            if (token[pos] == L'#' || token[pos] == L'b')
                pitch.accidental = token[pos++] == L'#' ? 1 : -1;
            if (token[pos] < L'0' || token[pos] > L'8') return false;
            pitch.step = 7 * (token[pos++] - L'0') + degree;
            for (const auto& other : note.pitches)
                if (other.step == pitch.step || other.MidiKey() == pitch.MidiKey()) return false;
            note.pitches.push_back(pitch);
            if (token[pos] != L'+') break;
            ++pos;
        }
        std::sort(note.pitches.begin(), note.pitches.end(), [](Pitch a, Pitch b) { return a.step < b.step; });
    }
    if (pos == token.size()) return true;
    if (token[pos++] != L'/') return false;
    const size_t end = token.size() - (token.back() == L'.' ? 1 : 0);
    note.dotted = end < token.size();
    const std::wstring length = token.substr(pos, end - pos);
    for (int duration : {1, 2, 4, 8, 16, 32}) {
        if (length == std::to_wstring(duration)) {
            note.duration = duration;
            return true;
        }
    }
    return false;
}

bool MusicScore::ParseScore(const std::wstring& score, std::vector<Note>& parsed)
{
    for (size_t pos = 0; pos < score.size();) {
        Note note;
        if (score[pos] == L'\r' || score[pos] == L'\n') {
            if (score[pos++] == L'\r' && pos < score.size() && score[pos] == L'\n') ++pos;
            note.kind = Note::LineBreak;
        } else if (iswspace(score[pos])) {
            ++pos;
            continue;
        } else {
            const size_t first = pos++;
            while (pos < score.size() && !iswspace(score[pos])) ++pos;
            if (!ParseNote(score.substr(first, pos - first), note)) return false;
        }
        parsed.push_back(note);
    }
    return true;
}

bool MusicScore::SetScore(const std::wstring& score, bool notify)
{
    std::vector<Note> parsed;
    if (!ParseScore(score, parsed)) return false;
    if (std::equal(parsed.begin(), parsed.end(), Notes().begin(), Notes().end(),
        [](const Note& a, const Note& b) {
            return a.kind == b.kind && a.duration == b.duration && a.dotted == b.dotted &&
                a.pitches == b.pitches;
        })) return true;
    if (editable_ && notify) BeforeEdit();
    else { undo_.clear(); redo_.clear(); }
    notesData_ = std::make_shared<std::vector<Note>>(std::move(parsed));
    selected_ = Notes().size();
    member_ = 0;
    Changed(notify);
    return true;
}

std::vector<MusicScore::Note>& MusicScore::EditNotes()
{
    if (!notesData_.unique()) notesData_ = std::make_shared<std::vector<Note>>(*notesData_);
    return *notesData_;
}

void MusicScore::SetScoreSnapshot(const MusicScore& source)
{
    if (notesData_ == source.notesData_) return;
    notesData_ = source.notesData_;
    undo_.clear();
    redo_.clear();
    SetCursor(GetCursor());
    Changed(false, true);
}

std::wstring MusicScore::GetScore() const
{
    return FormatRange(0, Notes().size());
}

std::wstring MusicScore::FormatRange(size_t first, size_t end) const
{
    std::wstring score;
    for (size_t i = first; i < end; ++i) {
        const auto& note = Notes()[i];
        if (note.kind == Note::LineBreak) { score += L'\n'; continue; }
        if (!score.empty() && score.back() != L'\n') score += L' ';
        if (note.kind == Note::Bar) {
            score += L'|';
            continue;
        }
        if (note.kind == Note::Rest) score += L'R';
        else {
            for (size_t j = 0; j < note.pitches.size(); ++j) {
                const Pitch& pitch = note.pitches[j];
                if (j) score += L'+';
                score += kPitchNames[pitch.step % 7];
                if (pitch.accidental) score += pitch.accidental > 0 ? L'#' : L'b';
                score += wchar_t(L'0' + pitch.step / 7);
            }
        }
        score += L'/' + std::to_wstring(note.duration);
        if (note.dotted) score += L'.';
    }
    return score;
}

int MusicScore::Pitch::MidiKey() const
{
    const int semitones[] = {0, 2, 4, 5, 7, 9, 11};
    return (step / 7 + 1) * 12 + semitones[step % 7] + accidental;
}

std::vector<MusicScore::TimedNote> MusicScore::GetPlaybackNotes() const
{
    std::vector<TimedNote> sequence;
    for (size_t i = 0; i < Notes().size(); ++i) {
        const Note& note = Notes()[i];
        if (!note.Timed()) continue;
        TimedNote event{i, -1, note.Ticks(), {}};
        for (const auto& pitch : note.pitches) event.midiKeys.push_back(pitch.MidiKey());
        if (!event.midiKeys.empty()) event.midiKey = event.midiKeys.front();
        sequence.push_back(std::move(event));
    }
    return sequence;
}

void MusicScore::SetPlaybackPosition(int symbol)
{
    const int next = symbol >= 0 && static_cast<size_t>(symbol) < Notes().size() ? symbol : -1;
    if (next == playing_) return;
    playing_ = next;
    Invalidate();
}

void MusicScore::SetSelection(size_t symbol)
{
    rangeEnd_ = 0;
    selected_ = (std::min)(symbol, Notes().size());
    member_ = 0;
    Invalidate();
}

void MusicScore::SetSelectionRange(size_t first, size_t end)
{
    SetSelection(first);
    rangeEnd_ = (std::min)(end, Notes().size());
}

void MusicScore::SetCursor(Cursor cursor)
{
    SetSelectionRange(cursor.symbol, cursor.rangeEnd);
    if (selected_ < Notes().size() && cursor.member < Notes()[selected_].pitches.size()) member_ = cursor.member;
}

void MusicScore::BeforeEdit()
{
    if (beforeEdit_) { beforeEdit_(); return; }
    if (undo_.size() == 64) undo_.erase(undo_.begin());
    undo_.push_back({Notes(), GetCursor()});
    redo_.clear();
}

bool MusicScore::RestoreEdit(bool redo)
{
    auto& from = redo ? redo_ : undo_;
    auto& to = redo ? undo_ : redo_;
    if (IsReadOnly() || !IsEnabled() || from.empty()) return false;
    to.push_back({{}, GetCursor()});
    to.back().notes.swap(EditNotes());
    EditNotes().swap(from.back().notes);
    SetCursor(from.back().cursor);
    from.pop_back();
    Changed(true, true);
    return true;
}

bool MusicScore::Undo() { return RestoreEdit(false); }
bool MusicScore::Redo() { return RestoreEdit(true); }

void MusicScore::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"readonly") { SetReadOnly(value == L"true"); return; }
    if (name == L"score") { SetScore(value); return; }
    if (name == L"meter") {
        if (value.empty()) SetTimeSignature(0, 0);
        else {
            std::wistringstream text(value);
            int beats, unit;
            wchar_t slash, extra;
            if (text >> beats >> slash >> unit && slash == L'/' && !(text >> extra))
                SetTimeSignature(beats, unit);
        }
        return;
    }
    if (name == L"inkcolor") ink_ = value;
    else if (name == L"staffcolor") lines_ = value;
    else if (name == L"selectioncolor") selection_ = value;
    else if (name == L"font") font_ = value;
    else { Control::SetAttribute(name, value); return; }
    Invalidate();
}

bool MusicScore::SetTimeSignature(int beats, int unit)
{
    if (beats != 0 || unit != 0) {
        if (beats < 1 || beats > 32 || unit < 1 || unit > 32 || (unit & (unit - 1))) return false;
    }
    if (beats == beats_ && unit == beatUnit_) return true;
    beats_ = beats;
    beatUnit_ = unit;
    ArrangeAncestor();
    Invalidate();
    return true;
}

UINT MusicScore::GetControlFlags() const
{
    return editable_ && IsKeyboardEnabled() ? UIFLAG_TABSTOP : 0;
}

void MusicScore::Changed(bool notify, bool keepRange)
{
    if (!keepRange) rangeEnd_ = 0;
    playing_ = -1;
    if (GetFixedHeight() == DUI_LENGTH_AUTO || GetFixedWidth() == DUI_LENGTH_AUTO)
        ArrangeAncestor();
    Invalidate();
    if (notify) NotifyScoreChanged();
}

void MusicScore::NotifyScoreChanged()
{
    if (m_pWindow) m_pWindow->SendNotify(this, kEventValueChange);
}

void MusicScore::Insert(Note note)
{
    BeforeEdit();
    member_ = 0;
    auto& notes = EditNotes();
    notes.insert(notes.begin() + selected_, note);
    Changed(true);
}

bool MusicScore::InsertLineBreak()
{
    return InsertLineBreaks(1);
}

bool MusicScore::InsertLineBreaks(size_t count)
{
    if (IsReadOnly() || !IsEnabled() || !count) return false;
    BeforeEdit();
    Note mark;
    mark.kind = Note::LineBreak;
    auto& notes = EditNotes();
    notes.insert(notes.begin() + selected_, count, mark);
    selected_ += count;
    member_ = 0;
    Changed(true);
    return true;
}

bool MusicScore::InsertSymbol(const std::wstring& token)
{
    Note note;
    if (IsReadOnly() || !IsEnabled() || !ParseNote(token, note)) return false;
    if (note.kind == Note::LineBreak) return InsertLineBreak();
    Insert(note);
    return true;
}

bool MusicScore::DeleteSelection()
{
    return Erase(selected_, GetSelectionEnd());
}

bool MusicScore::Erase(size_t first, size_t end)
{
    if (IsReadOnly() || !IsEnabled() || first >= end) return false;
    BeforeEdit();
    auto& notes = EditNotes();
    notes.erase(notes.begin() + first, notes.begin() + end);
    selected_ = first;
    member_ = 0;
    Changed(true);
    return true;
}

bool MusicScore::CopySelection() const
{
    if (!GetWindow() || selected_ == Notes().size()) return false;
    const auto text = FormatRange(selected_, GetSelectionEnd());
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL data = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!data) return false;
    void* dest = ::GlobalLock(data);
    bool copied = false;
    if (dest) {
        memcpy(dest, text.c_str(), bytes);
        ::GlobalUnlock(data);
        if (::OpenClipboard(GetWindow()->GetHWND())) {
            copied = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, data);
            ::CloseClipboard();
        }
    }
    if (!copied) ::GlobalFree(data);
    return copied;
}

bool MusicScore::CutSelection()
{
    return !IsReadOnly() && IsEnabled() && CopySelection() && DeleteSelection();
}

bool MusicScore::PasteClipboard()
{
    std::wstring text;
    GetClipboardText(text);
    return PasteScore(text);
}

bool MusicScore::PasteScore(const std::wstring& score)
{
    std::vector<Note> symbols;
    if (IsReadOnly() || !IsEnabled() || !ParseScore(score, symbols) || symbols.empty()) return false;
    BeforeEdit();
    auto& notes = EditNotes();
    if (rangeEnd_ > selected_) notes.erase(notes.begin() + selected_, notes.begin() + rangeEnd_);
    notes.insert(notes.begin() + selected_, symbols.begin(), symbols.end());
    selected_ += symbols.size();
    member_ = 0;
    Changed(true);
    return true;
}

bool MusicScore::ReplaceMember(Pitch pitch, bool notify)
{
    auto& pitches = EditNotes()[selected_].pitches;
    for (size_t i = 0; i < pitches.size(); ++i)
        if (i != member_ && (pitches[i].step == pitch.step || pitches[i].MidiKey() == pitch.MidiKey())) return false;
    BeforeEdit();
    pitches[member_] = pitch;
    std::sort(pitches.begin(), pitches.end(), [](Pitch a, Pitch b) { return a.step < b.step; });
    member_ = std::find(pitches.begin(), pitches.end(), pitch) - pitches.begin();
    if (notify) Changed(true);
    return true;
}

bool MusicScore::ToggleChordTone(int degree)
{
    if (IsReadOnly() || !IsEnabled() || degree < 0 || degree > 6 || selected_ >= Notes().size()) return false;
    auto& pitches = EditNotes()[selected_].pitches;
    if (pitches.empty()) return false;
    Pitch pitch{pitches[member_].step / 7 * 7 + degree, 0};
    auto it = std::find_if(pitches.begin(), pitches.end(), [pitch](Pitch p) { return p.step == pitch.step; });
    if (it != pitches.end()) {
        if (pitches.size() == 1) return false;
        BeforeEdit();
        pitches.erase(it);
        member_ = 0;
    } else {
        if (std::any_of(pitches.begin(), pitches.end(), [pitch](Pitch p) { return p.MidiKey() == pitch.MidiKey(); })) return false;
        it = std::find_if(pitches.begin(), pitches.end(), [pitch](Pitch p) { return p.step > pitch.step; });
        BeforeEdit();
        member_ = it - pitches.begin();
        pitches.insert(it, pitch);
    }
    Changed(true);
    return true;
}

bool MusicScore::MovePitch(int steps)
{
    if (IsReadOnly() || !IsEnabled() || selected_ == Notes().size()) return false;
    auto& note = EditNotes()[selected_];
    if (note.kind != Note::Tone) return false;
    Pitch pitch = note.pitches[member_];
    if (!steps || steps < -pitch.step || steps > kHighestPitch - pitch.step) return false;
    pitch.step += steps;
    return ReplaceMember(pitch, true);
}

bool MusicScore::ShiftOctave(bool up)
{
    if (IsReadOnly() || !IsEnabled()) return false;
    const size_t end = GetSelectionEnd();
    const int shift = up ? 7 : -7;
    bool hasPitch = false;
    for (size_t i = selected_; i < end; ++i) {
        for (const auto& pitch : Notes()[i].pitches) {
            if (pitch.step + shift < 0 || pitch.step + shift > kHighestPitch) return false;
            hasPitch = true;
        }
    }
    if (!hasPitch) return false;
    BeforeEdit();
    auto& notes = EditNotes();
    for (size_t i = selected_; i < end; ++i)
        for (auto& pitch : notes[i].pitches) pitch.step += shift;
    Changed(true, true);
    return true;
}

bool MusicScore::ChangeDuration(bool shorter)
{
    if (IsReadOnly() || !IsEnabled() || selected_ == Notes().size()) return false;
    auto& note = EditNotes()[selected_];
    if (!note.Timed() || (shorter ? note.duration == 32 : note.duration == 1)) return false;
    BeforeEdit();
    note.duration = shorter ? note.duration * 2 : note.duration / 2;
    Changed(true);
    return true;
}

bool MusicScore::ToggleDot()
{
    if (IsReadOnly() || !IsEnabled() || selected_ == Notes().size() || !Notes()[selected_].Timed()) return false;
    BeforeEdit();
    EditNotes()[selected_].dotted = !Notes()[selected_].dotted;
    Changed(true);
    return true;
}

bool MusicScore::SetAccidental(int alteration)
{
    if (IsReadOnly() || !IsEnabled() || selected_ == Notes().size() || alteration < -1 || alteration > 1) return false;
    auto& note = EditNotes()[selected_];
    if (note.kind != Note::Tone || note.pitches[member_].accidental == alteration) return false;
    Pitch pitch = note.pitches[member_];
    pitch.accidental = alteration;
    return ReplaceMember(pitch, true);
}

bool MusicScore::EditCharacter(wchar_t key)
{
    if (key == L'|') {
        BeforeEdit();
        Note bar;
        bar.kind = Note::Bar;
        auto& notes = EditNotes();
        notes.insert(notes.begin() + selected_, bar);
        ++selected_;
        member_ = 0;
        Changed(true);
        return true;
    }
    const int degree = key >= L'1' && key <= L'7' ? key - L'1' : Degree(key);
    if (degree >= 0 || key == L'0' || key == L'r' || key == L'R') {
        const bool replace = selected_ < Notes().size() && Notes()[selected_].Timed();
        int octave = 4;
        if (replace && !Notes()[selected_].pitches.empty()) octave = Notes()[selected_].pitches[member_].step / 7;
        else if (!replace) {
            size_t previous = selected_;
            while (previous && Notes()[previous - 1].kind == Note::LineBreak) --previous;
            if (previous && !Notes()[previous - 1].pitches.empty())
                octave = Notes()[previous - 1].pitches.front().step / 7;
        }
        if (!replace) {
            BeforeEdit();
            auto& notes = EditNotes();
            notes.insert(notes.begin() + selected_, Note());
        }
        auto& note = EditNotes()[selected_];
        bool changed = !replace;
        if (degree < 0) {
            if (replace && note.kind != Note::Rest) BeforeEdit();
            changed |= note.kind != Note::Rest;
            note.kind = Note::Rest;
            note.pitches.clear();
        } else {
            Pitch pitch{octave * 7 + degree, 0};
            if (replace && note.kind == Note::Rest) BeforeEdit();
            note.kind = Note::Tone;
            if (note.pitches.empty()) { note.pitches.push_back(pitch); changed = true; }
            else if (!(note.pitches[member_] == pitch)) {
                if (!ReplaceMember(pitch, false)) return true;
                changed = true;
            }
        }
        ++selected_;
        member_ = 0;
        rangeEnd_ = 0;
        if (changed) Changed(true);
        else Invalidate();
        return true;
    }
    switch (key) {
    case L'[': case L']': ChangeDuration(key == L'['); return true;
    case L'.': ToggleDot(); return true;
    case L'+': SetAccidental(1); return true;
    case L'-': SetAccidental(-1); return true;
    case L'=': SetAccidental(0); return true;
    default: return false;
    }
}

bool MusicScore::EditKey(WPARAM key)
{
    switch (key) {
    case VK_RETURN: return InsertLineBreak();
    case VK_HOME: selected_ = 0; break;
    case VK_END: selected_ = Notes().size(); break;
    case VK_LEFT: if (selected_) --selected_; break;
    case VK_RIGHT: if (selected_ < Notes().size()) ++selected_; break;
    case VK_BACK:
        if (rangeEnd_ > selected_) DeleteSelection();
        else if (selected_) Erase(selected_ - 1, selected_);
        return true;
    case VK_DELETE:
        DeleteSelection();
        return true;
    case VK_INSERT:
        InsertSymbol(L"C4");
        return true;
    case VK_UP: case VK_DOWN: {
        if (::GetKeyState(VK_SHIFT) < 0) ShiftOctave(key == VK_UP);
        else MovePitch(key == VK_UP ? 1 : -1);
        return true;
    }
    default: return false;
    }
    rangeEnd_ = 0;
    member_ = 0;
    Invalidate();
    return true;
}

void MusicScore::HandleMessage(EventArgs& event)
{
    if (event.Type == kEventInternalKillFocus) EndSelectionDrag();
    if (editable_ && IsEnabled()) {
        if (IsKeyboardEnabled() && event.Type == kEventKeyDown && ::GetKeyState(VK_CONTROL) < 0 &&
            ::GetKeyState(VK_MENU) >= 0) {
            switch (event.wParam) {
            case 'A': SelectAll(); return;
            case 'C': CopySelection(); return;
            case 'X': CutSelection(); return;
            case 'V': PasteClipboard(); return;
            case 'Z': RestoreEdit(::GetKeyState(VK_SHIFT) < 0); return;
            case 'Y': Redo(); return;
            default:
                if (event.wParam >= '1' && event.wParam <= '7') {
                    ToggleChordTone(static_cast<int>(event.wParam - '1'));
                    return;
                }
            }
        }
        if (IsKeyboardEnabled() && ::GetKeyState(VK_CONTROL) >= 0 && ::GetKeyState(VK_MENU) >= 0) {
            if (event.Type == kEventKeyDown && EditKey(event.wParam)) return;
            if (event.Type == kEventChar && !IsReadOnly() && EditCharacter(event.chKey)) return;
        }
        if (IsMouseEnabled() && (event.Type == kEventMouseButtonDown ||
            event.Type == kEventPointDown || event.Type == kEventInternalDoubleClick)) {
            CPoint point = event.ptMouse;
            point.Offset(GetScrollOffset());
            rangeEnd_ = 0;
            mouseDown_ = event.Type == kEventMouseButtonDown;
            dragging_ = false;
            dragPoint_ = dragStart_ = point;
            SelectAt(point, !IsReadOnly() && event.Type == kEventInternalDoubleClick && notation_ == Notation::Staff);
            return;
        }
        if (mouseDown_ && (event.Type == kEventMouseMove || event.Type == kEventMouseButtonUp)) {
            const bool release = event.Type == kEventMouseButtonUp;
            if (!event.cancelled && (release || (event.wParam & MK_LBUTTON))) {
                CPoint point = event.ptMouse;
                point.Offset(GetScrollOffset());
                DragSelection(point);
            }
            if (release) EndSelectionDrag();
            return;
        }
    }
    Control::HandleMessage(event);
}

void MusicScore::EndSelectionDrag()
{
    mouseDown_ = false;
    if (!dragging_) return;
    dragging_ = false;
    UpdateSelectionDrag(dragStart_, dragPoint_, true);
    Invalidate();
}

} // namespace ui
