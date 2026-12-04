#include "duilib/UIlib.h"
#include "ui_components/ensemble_score/ensemble_score.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool pass, const char* detail)
{
    if (!pass) {
        std::fprintf(stderr, "Music notation: %s\n", detail);
        std::exit(1);
    }
}

class ScoreWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"MusicScoreRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="320,330" shadowattached="false"><VBox>
            <StaffEditor name="staff" score="A3/4 A3/8 A3/4"/>
            <JianpuEditor name="numbers"/>
            <StaffView name="staffView" height="34"/>
            <JianpuView name="numbersView" height="34"/>
            <EnsembleScore name="ensemble" notation="jianpu" height="76"/>
        </VBox></Window>)";
    }
};

std::vector<DWORD> Paint(ui::MusicScore& control, const std::wstring& score)
{
    Require(control.SetScore(score), "render input parses");
    ui::RenderContext_GdiPlus canvas;
    canvas.Resize(212, 40);
    canvas.Clear();
    control.SetPos(ui::UiRect(3, 2, 209, 36));
    control.Paint(&canvas, control.GetPos());
    GdiFlush();
    auto bits = reinterpret_cast<const DWORD*>(canvas.GetBits());
    return std::vector<DWORD>(bits, bits + 212 * 40);
}

void CheckEngraving(ui::MusicScore& control)
{
    const auto blank = Paint(control, L"");
    const auto original = Paint(control, L"A3/4 A3/8 A3/4");
    Require(original != blank, "compact row displays ink beyond the clef or key");
    Require(original != Paint(control, L"A3/4 A3/4 A3/4"), "eighth and quarter notes differ");
    Require(original != Paint(control, L"A4/4 A4/8 A4/4"), "octave is visible in compact rows");
    const auto symbols = Paint(control, L"C#4/4 C4/4 R/8 |");
    Require(symbols != Paint(control, L"C4/4 C4/4 R/8 |"), "accidentals are visible");
    Require(symbols != Paint(control, L"C#4/4 C4/4 R/16 |"), "rest duration is visible");
    Require(Paint(control, L"C4/2.") != Paint(control, L"C4/2"), "dotted half notes differ");
    Require(Paint(control, L"C4+E4+G4/4") != Paint(control, L"C4+G4/4"), "middle chord member is visible");
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 212; ++x) {
            if (x < 3 || x >= 209 || y < 2 || y >= 36)
                Require(original[y * 212 + x] == 0, "symbols stay inside the score cell");
        }
    }
}

void CheckLineEditing(ScoreWindow* window, ui::MusicScore* editor, ui::MusicScore* view)
{
    editor->SetFocus();
    editor->SetScore(L"C4/4 D4/4");
    editor->SetSelection(1);
    const auto original = editor->EstimateSize(ui::CSize(700, 400));
    // Windows translates a physical Return into both messages.
    auto enter = [window] {
        window->SendMessage(WM_KEYDOWN, VK_RETURN, 1);
        window->SendMessage(WM_CHAR, L'\r', 1);
        window->SendMessage(WM_KEYUP, VK_RETURN, 1);
    };
    enter();
    Require(editor->GetScore() == L"C4/4\nD4/4" && editor->GetSelection() == 2, "Return splits once before a note");
    const auto split = editor->EstimateSize(ui::CSize(700, 400));
    Require(split.cy > original.cy, "manual break survives a wide viewport");
    editor->SetSelection(3);
    enter();
    enter();
    Require(editor->GetScore() == L"C4/4\nD4/4\n\n", "consecutive and trailing empty lines are retained");
    Require(editor->EstimateSize(ui::CSize(700, 400)).cy > split.cy, "trailing empty lines have layout");
    Require(view->SetScore(editor->GetScore()) && view->GetScore() == editor->GetScore(), "view preserves all breaks");
    window->SendMessage(WM_CHAR, L'3', 1);
    Require(editor->GetScore() == L"C4/4\nD4/4\n\nE4/4", "entry continues on the final line");
    editor->SetSelection(2);
    window->SendMessage(WM_KEYDOWN, VK_BACK, 1);
    Require(editor->GetScore() == L"C4/4 D4/4\n\nE4/4", "backspace at line start joins the lines");
    Require(editor->SetScore(L"\r\nC4\rD4 // E4\n") && editor->GetScore() == L"\nC4/4\nD4/4\nE4/4\n",
            "CRLF, CR, LF and the XML break token normalize");
    editor->SetSelection(0);
    Require(!editor->ChangeDuration(true) && !editor->ToggleDot() && editor->DeleteSelection(), "delete a leading break");
}

void CheckPassageEditing(ui::MusicScore& editor)
{
    const std::wstring original = L"C4/4 D4/4 E4/4";
    const std::wstring passage = L"Ab3+C4+Eb4/8. R/16 |\nF#4/2";
    editor.SetScore(original);
    editor.SetSelectionRange(1, 3);
    Require(!editor.PasteScore(L"R/4 invalid") && !editor.Undo(), "invalid paste is atomic and adds no history");
    Require(editor.PasteScore(passage) && editor.GetScore() == L"C4/4 " + passage, "paste replaces the whole passage");
    Require(editor.Undo() && editor.GetScore() == original && editor.GetSelection() == 1 &&
            editor.GetSelectionEnd() == 3, "undo restores the replaced passage and its selection");
    Require(editor.Redo() && editor.GetScore() == L"C4/4 " + passage && editor.GetSelection() == 6,
            "redo restores all pasted symbols and the insertion point");
    Require(editor.Undo() && editor.DeleteSelection() && editor.GetScore() == L"C4/4" &&
            !editor.Redo(), "new deletion discards the redo branch");
    Require(editor.Undo() && editor.GetScore() == original, "delete restores as one step");
    editor.SetSelection(1);
    Require(editor.PasteScore(L"G3/2") && editor.GetScore() == L"C4/4 G3/2 D4/4 E4/4", "click inserts before a single note");
}

void CheckSelectionPlayback()
{
    using namespace ui::music;
    ui::StaffEditor lead, harmony, shortPart;
    lead.SetScore(L"C4/4 D4/4 |\nE4/8. R/16 F4/2 |");
    harmony.SetScore(L"C3+E3+G3/1 | F3+A3/1 |");
    shortPart.SetScore(L"R/4 | G2/4 |");
    auto grid = ArrangeFullScore({&lead, &harmony, &shortPart});
    auto solo = grid.SelectionClip(0, 1, 2, true);
    Require(solo.range.begin == 96 && solo.range.end == 192 && solo.cues.size() == 2 &&
            solo.cues.front().voice == 0 && solo.cues.front().attack == std::vector<int>{62} &&
            solo.cues.back().release == std::vector<int>{62}, "solo uses selected ticks and channel");
    auto all = grid.SelectionClip(0, 1, 2, false);
    Require(all.cues.size() == 4, "early-ending third part stays silent");
    std::vector<int> triad{48,52,55};
    bool attack = false, release = false;
    for (const auto& cue : all.cues) {
        Require(cue.tick == 96 || cue.tick == 192, "events stay within the half-open listening window");
        if (cue.voice == 1 && cue.tick == 96 && cue.attack == triad && cue.symbol == 0) attack = true;
        if (cue.voice == 1 && cue.tick == 192 && cue.release == triad && cue.attack.empty()) release = true;
    }
    Require(attack && release, "sustained chord starts mid-note and stops at the selection boundary");
    auto padded = grid.SelectionClip(2, 0, 2, true);
    Require(padded.range.begin == 0 && padded.range.end == 384 && padded.cues.size() == 2 &&
            padded.cues[0].attack.empty() && padded.cues[0].symbol == 0 && padded.cues[1].tick == 96,
            "selected rest and closing bar retain ensemble-aligned silence through the loop boundary");
    auto dotted = grid.SelectionClip(0, 4, 6, true);
    Require(dotted.range.begin == 384 && dotted.range.end == 480 &&
            dotted.cues[1].tick == 456 && dotted.cues[2].symbol == 5, "dotted note and rest retain their exact times");
    Require(grid.SelectionClip(0, 2, 4, false).cues.empty() && grid.SelectionClip(0, 2, 2, true).cues.empty(),
            "barlines, line breaks and empty selections do not start transport");
}

void CheckEnsemble()
{
    using namespace ui::music;
    Ensemble piece;
    piece.bpm = 108;
    piece.voices = {{L"旋律", L"C4/4 D4/4\n\nE4/4"}, {L"和声", L"C4+E4+G4/2 R/8 A3/8"}};
    Ensemble restored;
    Require(Decode(Encode(piece), restored) && restored.bpm == 108 && restored.voices.size() == 2 &&
            restored.voices[0].score == piece.voices[0].score && restored.voices[1].name == L"和声" &&
            restored.voices[1].score == piece.voices[1].score, "ensemble file preserves voices, chords, breaks and tempo");
    const auto saved = Encode(restored);
    for (auto invalid : {"NIM-ENSEMBLE 1\n96 2\n\"one\" \"C4\"\n", "NIM-ENSEMBLE 1\n96 1\n\"x\" \"C4+BAD\"",
                         "NIM-ENSEMBLE 2\n96 1\n\"x\" \"\""})
        Require(!Decode(invalid, restored) && Encode(restored) == saved, "reject bad document atomically");
    ui::StaffEditor melody;
    ui::JianpuEditor harmony;
    melody.SetScore(restored.voices[0].score);
    harmony.SetScore(restored.voices[1].score);
    auto grid = ArrangeFullScore({&melody, &harmony});
    const auto& timeline = grid.cues;
    Require(grid.systems.size() == 3 && grid.systems[1].tick == 192 && grid.systems[2].tick == 192 &&
        grid.systems[1].voices[0].first == grid.systems[1].voices[0].end &&
        grid.SystemForSymbol(0, 4) == 2 && grid.SystemAtTick(192) == 2,
        "two Enters retain an empty system and place the cursor and transport on the continuation");
    Require(grid.BreaksToInsert(1, 1) == 3 && grid.BreaksToInsert(0, 4) == 1,
        "Enter in another voice adds a system even at an existing shared break");
    ui::StaffEditor continuation;
    continuation.SetScoreSnapshot(melody);
    continuation.SetSelection(4);
    Require(continuation.InsertLineBreaks(2) && continuation.GetSelection() == 6 &&
        melody.GetScore() == restored.voices[0].score && continuation.Undo() &&
        continuation.GetScore() == melody.GetScore(), "editing a system snapshot leaves the source intact and undoes in one step");
    Require(timeline.size() == 8 && timeline[0].tick == 0 && timeline[1].tick == 0 &&
            timeline[0].voice == 0 && timeline[1].voice == 1 && timeline[0].attack == std::vector<int>{60} &&
            timeline[1].attack == std::vector<int>({60, 64, 67}), "same-pitch voices and chord start on the same tick");
    Require(timeline[2].tick == 96 && timeline[2].release == std::vector<int>{60} && timeline[2].voice == 0 &&
            timeline[3].tick == 192 && timeline[3].symbol == 4 &&
            timeline[4].tick == 192 && timeline[4].release == timeline[1].attack && timeline[4].attack.empty() &&
            timeline[5].tick == 240 && timeline[5].attack == std::vector<int>{57} &&
            timeline[6].tick == 288 && timeline[7].tick == 288 && timeline[7].symbol == -1,
            "independent note-offs, zero-time breaks, rests and simultaneous track endings");

    melody.SetScore(L"C4/4 D4/4 E4/4 F4/4 | G4/4");
    harmony.SetScore(L"C3+E3+G3/2 R/2 |\nG3/4");
    ui::StaffEditor bass;
    bass.SetScore(L"C2/4 | G2/4");
    grid = ArrangeFullScore({&melody, &harmony, &bass});
    const auto& lead = grid.rows[0].symbols;
    const auto& chord = grid.rows[1].symbols;
    const auto& low = grid.rows[2].symbols;
    Require(grid.systems.size() == 2 && grid.SystemForSymbol(0, 5) == 1 &&
        grid.SystemForSymbol(1, 4) == 1 && grid.SystemForSymbol(2, 2) == 1 &&
        grid.systems[1].voices[0].offset == grid.systems[1].voices[2].offset &&
        lead[5].anchor - grid.systems[1].voices[0].offset < 180,
        "a break in harmony moves all three voices back to the same left-hand beat");
    int nextX = lead[5].anchor - grid.systems[1].voices[0].offset;
    auto forward = grid.DragRange(0, 0, lead[2].anchor, 1, nextX);
    auto reverse = grid.DragRange(0, 1, nextX, 0, lead[2].anchor);
    Require(forward.symbol == 2 && forward.rangeEnd == 6 &&
        reverse.symbol == forward.symbol && reverse.rangeEnd == forward.rangeEnd,
        "forward and reverse drags follow one voice across a break supplied by another voice");
    auto harmonyRange = grid.DragRange(1, 0, chord[1].anchor, 1, nextX);
    Require(harmonyRange.symbol == 1 && harmonyRange.rangeEnd == 5,
        "a wrapped chord passage keeps the bar and the voice's own explicit line break");
    Require(lead[0].anchor == chord[0].anchor && lead[2].anchor == chord[1].anchor &&
        lead[4].anchor == chord[2].anchor && chord[2].anchor == low[1].anchor &&
        lead[5].anchor == low[2].anchor && lead[5].anchor == chord[4].anchor, "shared beat, chord and bar anchors");
    Require(grid.PlayheadX(384) == lead[5].anchor && grid.PlayheadX(97) >= grid.PlayheadX(96) &&
        grid.PlayheadX(144) > grid.PlayheadX(96) && grid.PlayheadX(144) < grid.PlayheadX(192), "continuous common cursor");
    auto bassNext = std::find_if(grid.cues.begin(), grid.cues.end(), [](const Cue& cue) { return cue.voice == 2 && cue.symbol == 2; });
    auto bassOff = std::find_if(grid.cues.begin(), grid.cues.end(), [](const Cue& cue) { return cue.voice == 2 && cue.tick == 96; });
    Require(bassNext != grid.cues.end() && bassNext->tick == 384 && bassOff != grid.cues.end() &&
        bassOff->release == std::vector<int>{36} && bassOff->symbol == -1, "short part releases before aligned next measure");
    melody.SetScore(L"C4/1 D4/4 | E4/4");
    grid = ArrangeFullScore({&melody, &bass});
    Require(grid.rows[0].symbols[2].anchor == grid.rows[1].symbols[1].anchor &&
        grid.PlayheadX(480) == grid.rows[1].symbols[2].anchor, "edited overfull measure keeps next bar aligned");
    melody.SetScore(L"C4/4 | E4/4");
    grid = ArrangeFullScore({&melody, &bass});
    Require(grid.PlayheadX(96) == grid.rows[0].symbols[2].anchor, "shared pickup stays short");
    melody.SetScore(L"C4/1 D4/4");
    harmony.SetScore(L"R/1 | E4/4");
    bass.SetScore(L"");
    grid = ArrangeFullScore({&melody, &harmony, &bass});
    Require(grid.rows[0].symbols[1].anchor == grid.rows[1].symbols[2].anchor &&
        grid.rows[2].symbols.empty() && grid.rows[2].barlines == grid.rows[0].barlines, "implicit meter and empty part use the same grid");
}
}

void RunMusicScoreTests()
{
    auto window = new ScoreWindow;
    const HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create window with all four built-in XML tags");
    auto staff = dynamic_cast<ui::StaffEditor*>(window->FindControl(L"staff"));
    auto numbers = dynamic_cast<ui::JianpuEditor*>(window->FindControl(L"numbers"));
    auto staffView = dynamic_cast<ui::StaffView*>(window->FindControl(L"staffView"));
    auto numbersView = dynamic_cast<ui::JianpuView*>(window->FindControl(L"numbersView"));
    Require(staff && numbers && staffView && numbersView, "XML factories return the advertised types");
    Require(staff->GetScore() == L"A3/4 A3/8 A3/4", "screenshot score imports");
    auto ensemble = dynamic_cast<ui::EnsembleScore*>(window->FindControl(L"ensemble"));
    Require(ensemble && ensemble->IsNumbered(), "advanced factory loads the composite from a single XML tag");
    const std::vector<ui::music::Voice> voices{{L"Lead", L"C4/4 D4/4"}, {L"Bass", L"C3+G3/2"}};
    Require(ensemble->SetVoices(voices) && !ensemble->SetVoices({{L"Bad", L"D9/4"}}) &&
        ensemble->GetVoices().size() == 2, "invalid replacement preserves the current ensemble");
    ensemble->SelectVoice(0, {1, 0, 0});
    window->SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(ensemble->GetFullScore().systems.size() == 2 &&
        ensemble->GetVoices()[0].score == L"C4/4\nD4/4", "standalone composite handles Enter and reflows both voices");
    ensemble->SetNumbered(false);
    ensemble->SelectVoice(1, {0, 1, 0});
    Require(ensemble->GetActiveEditor()->ShiftOctave(true) && ensemble->Undo() &&
        ensemble->GetVoices()[1].score == voices[1].score && ensemble->Undo() &&
        ensemble->GetVoices()[0].score == voices[0].score && ensemble->Redo() &&
        ensemble->GetFullScore().systems.size() == 2, "component owns undo across systems, notation and voices");
    ensemble->SetAttribute(L"readonly", L"true");
    for (const bool numberedNotation : {true, false}) {
        ensemble->SetNumbered(numberedNotation);
        ensemble->SelectVoice(0, {2, 0, 0});
        auto* lane = ensemble->GetActiveEditor();
        BYTE saved[256], ctrl[256] = {};
        ctrl[VK_CONTROL] = 0x80;
        Require(GetKeyboardState(saved) && SetKeyboardState(ctrl), "set Ctrl for score shortcut");
        window->SendMessage(WM_KEYDOWN, 'A');
        Require(SetKeyboardState(saved) != FALSE, "restore modifier state");
        Require(lane->GetSelection() == 0 && lane->GetSelectionEnd() == 3,
            "Ctrl+A from second system selects all symbols in active voice");
        window->SendMessage(WM_CHAR, L'5');
        window->SendMessage(WM_KEYDOWN, VK_DELETE);
        Require(lane->IsReadOnly() && !lane->CutSelection() && !lane->PasteScore(L"G3/2") &&
            !lane->ShiftOctave(true) && !ensemble->InsertLineBreak() && !ensemble->Undo() && !ensemble->Redo() &&
            ensemble->GetVoices()[0].score == L"C4/4\nD4/4" && ensemble->GetVoices()[1].score == voices[1].score,
            "read-only survives rebuilding notation and blocks edits and history");
    }
    ensemble->SetReadOnly(false);
    Require(ensemble->Undo() && ensemble->GetVoices()[0].score == voices[0].score,
        "unlocking preserves edit history");
    Require(ensemble->SetVoices({}) && !ensemble->GetActiveEditor() && !ensemble->Undo(),
        "clearing the composite releases voices and edit history");
    Require(ensemble->Play(ui::EnsembleScore::Audition::Whole) == ui::EnsembleScore::PlayResult::Empty &&
        ensemble->Play(ui::EnsembleScore::Audition::SelectedEnsemble) == ui::EnsembleScore::PlayResult::Empty &&
        !ensemble->IsPlaying(), "empty playback requests leave the reusable transport stopped");
    ui::EnsembleScore detached;
    Require(detached.SetVoices(voices) && detached.InsertLineBreak() &&
        detached.GetVoices()[0].score == L"\nC4/4 D4/4" && detached.Undo(),
        "a programmatically constructed ensemble can be prepared before attachment");
    CheckEnsemble();
    CheckSelectionPlayback();
    CheckPassageEditing(*staff);
    CheckPassageEditing(*numbers);
    CheckLineEditing(window, staff, staffView);
    CheckLineEditing(window, numbers, numbersView);
    for (ui::MusicScore* editor : {static_cast<ui::MusicScore*>(staff), static_cast<ui::MusicScore*>(numbers)}) {
        const std::wstring score = L"D4/4 C#4+E4+G4/2. R/8 |\nF3/16 B8/4";
        editor->SetScore(score);
        editor->SetSelectionRange(1, 6);
        Require(editor->ShiftOctave(true) && editor->GetScore() == L"D4/4 C#5+E5+G5/2. R/8 |\nF4/16 B8/4" &&
                editor->GetSelectionEnd() == 6, "transpose a passage with a chord, rest, bar and line break");
        Require(editor->ShiftOctave(false) && editor->GetScore() == score, "repeat octave commands on same passage");
        editor->SetSelectionRange(1, 7);
        Require(!editor->ShiftOctave(true) && editor->GetScore() == score, "out-of-range member rejects the entire move");
        editor->SetSelection(1);
        Require(editor->ShiftOctave(false) && editor->GetScore() == L"D4/4 C#3+E3+G3/2. R/8 |\nF3/16 B8/4",
                "octave command moves every member of a single selected chord");
        editor->SetScore(L"C4/4 D4/4 E4/4 F4/4");
        editor->SetPos(ui::UiRect(0, 0, 400, 90));
        editor->HandleMessageTemplate(ui::kEventMouseButtonDown, MK_LBUTTON, 0, 0, ui::CPoint(155, 42));
        editor->HandleMessageTemplate(ui::kEventMouseMove, MK_LBUTTON, 0, 0, ui::CPoint(110, 34));
        editor->HandleMessageTemplate(ui::kEventMouseButtonUp, 0, 0, 0, ui::CPoint(110, 34));
        Require(editor->GetSelection() == 1 && editor->GetSelectionEnd() == 3 && editor->ShiftOctave(true) &&
                editor->GetScore() == L"C4/4 D5/4 E5/4 F4/4", "reverse drag selects only the covered passage");
    }
    numbers->SetScore(L"C4+E4+G4/2.");
    numbers->SetSelection(0);
    Require(numbers->ToggleChordTone(1) && numbers->GetScore() == L"C4+D4+E4+G4/2.", "add a degree without losing duration");
    Require(!numbers->MovePitch(1) && numbers->MovePitch(7) && numbers->GetScore() == L"C4+E4+G4+D5/2.",
            "move one chord member, rejecting pitch collisions");
    Require(numbers->SetAccidental(-1) && numbers->GetPlaybackNotes()[0].midiKeys == std::vector<int>({60,64,67,73}),
            "edited chromatic chord plays all members simultaneously");
    Require(!numbers->SetScore(L"C4+C4/4") && !numbers->SetScore(L"C4+R/2") && !numbers->SetScore(L"C4+/8"),
            "reject malformed or duplicate chord members");
    int changes = 0;
    staff->AttachValueChange([&](ui::EventArgs*) {
        ++changes;
        numbersView->SetScore(staff->GetScore());
        return true;
    });
    Require(staff->SetScore(L" c#4/8.\tBb3/16\n R/32 | c0 B8/1 ", true), "all pitch and duration forms");
    const std::wstring canonical = L"C#4/8. Bb3/16\nR/32 | C0/4 B8/1";
    Require(staff->GetScore() == canonical && numbersView->GetScore() == canonical && changes == 1,
            "canonical round trip and one sync notification");
    const auto sequence = staff->GetPlaybackNotes();
    Require(sequence.size() == 5 && sequence[0].midiKey == 61 && sequence[0].ticks == 72 &&
            sequence[1].midiKey == 58 && sequence[1].ticks == 24 &&
            sequence[2].midiKey == -1 && sequence[2].ticks == 12 &&
            sequence[3].symbol == 5 && sequence[3].midiKey == 12 &&
            sequence[4].midiKey == 119 && sequence[4].ticks == 384,
            "MIDI pitches, dots, rests and barline-free timing");
    for (const auto bad : {L"C", L"C9/4", L"R/", L"A3/3", L"Ab", L"G4/8..", L"C4/4x", L"R2/8"})
        Require(!staff->SetScore(std::wstring(L"D4/2 ") + bad, true), "reject malformed suffix atomically");
    Require(staff->SetScore(canonical, true) && staff->GetScore() == canonical && changes == 1,
            "same value and rejected updates preserve state without notifying");
    Require(staff->EstimateSize(ui::CSize(142, 100)).cy > staff->EstimateSize(ui::CSize(640, 100)).cy,
            "score wraps and auto-height tracks available width");

    staff->SetScore(L"A3/4 A3/8 A3/4");
    staff->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_HOME);
    window->SendMessage(WM_KEYDOWN, VK_UP);
    window->SendMessage(WM_CHAR, L'[');
    window->SendMessage(WM_CHAR, L'.');
    Require(staff->GetScore() == L"B3/8. A3/8 A3/4", "edit pitch, duration and augmentation dot");
    window->SendMessage(WM_CHAR, L'+');
    Require(numbersView->GetScore() == L"B#3/8. A3/8 A3/4", "edits propagate to another notation");
    window->SendMessage(WM_KEYDOWN, VK_END);
    window->SendMessage(WM_CHAR, L'0');
    window->SendMessage(WM_CHAR, L'|');
    window->SendMessage(WM_KEYDOWN, VK_BACK);
    Require(staff->GetScore() == L"B#3/8. A3/8 A3/4 R/4", "append rest and bar then backspace");

    staff->SetScore(L"C4/4 D4/4");
    staff->SetPos(ui::UiRect(10, 10, 230, 83));
    staff->HandleMessageTemplate(ui::kEventMouseButtonDown, 0, 0, 0, ui::CPoint(118, 61));
    Require(staff->GetSelection() == 1 && staff->MovePitch(1) && staff->GetScore() == L"C4/4 E4/4",
            "hit-test selects the rendered column for mouse toolbar commands");
    staff->HandleMessageTemplate(ui::kEventInternalDoubleClick, 0, 0, 0, ui::CPoint(190, 53));
    Require(staff->GetScore() == L"C4/4 E4/4 G4/4", "double-click places G4 on the second staff line");

    numbers->SetScore(L"C4/2");
    numbers->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_HOME);
    window->SendMessage(WM_CHAR, L'6');
    window->SendMessage(WM_CHAR, L'2');
    Require(numbers->GetScore() == L"A4/2 D4/4", "numbered entry replaces pitch and appends");
    window->SendMessage(WM_KEYDOWN, VK_LEFT);
    Require(numbers->InsertSymbol(L"|") && !numbers->MovePitch(1) && !numbers->ChangeDuration(true),
            "bar can be inserted and selected without turning into a note");
    Require(numbers->DeleteSelection() && numbers->GetScore() == L"A4/2 D4/4", "delete selected bar");
    Require(numbers->SetScore(L""), "clear to an empty editable score");
    window->SendMessage(WM_CHAR, L'5');
    Require(numbers->GetScore() == L"G4/4", "edit from an empty score");
    numbers->SetEnabled(false);
    numbers->HandleMessageTemplate(ui::kEventChar, L'1', 0, L'1');
    Require(numbers->GetScore() == L"G4/4" && !numbers->InsertSymbol(L"R/4"), "disabled editor ignores edits");
    for (ui::MusicScore* view : {static_cast<ui::MusicScore*>(numbersView), static_cast<ui::MusicScore*>(staffView)}) {
        view->SetScore(L"A3/4");
        view->HandleMessageTemplate(ui::kEventKeyDown, VK_HOME);
        view->HandleMessageTemplate(ui::kEventChar, L'2', 0, L'2');
        Require(!view->GetControlFlags() && !view->DeleteSelection() && view->GetScore() == L"A3/4",
                "display control stays read-only and outside tab order");
        CheckEngraving(*view);
        Require(view->SetTimeSignature(3, 4) && !view->SetTimeSignature(4, 3), "validate optional meter");
        const auto triple = Paint(*view, L"A3/4");
        Require(view->SetTimeSignature(4, 4) && Paint(*view, L"A3/4") != triple, "meter is visible in a compact cell");
    }
    DestroyWindow(hwnd);
    std::puts("PASS: staff and jianpu XML, compact engraving, wrap, editing, sync and read-only views");
}
