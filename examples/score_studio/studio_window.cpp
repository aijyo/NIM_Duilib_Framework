#include "ui_components/advanced_controls.h"
#include "base/file/file_util.h"
#include "studio_window.h"
#include <commdlg.h>

#pragma comment(lib, "comdlg32.lib")

namespace score_studio {
using namespace ui::music;
namespace {

Ensemble OpeningScore()
{
    Ensemble piece;
    piece.voices = {
        {L"主旋律", L"E4/4 G4/4 A4/4 G4/4 | E4+G4/2 D4/4 C4/4 |\nD4/4 E4/4 G4/2 | E4/2 C4/2 |"},
        {L"和声", L"C4+E4+G4/2 F4+A4+C5/2 | C4+E4+G4/1 |\nD4+F4+A4/2 G3+B3+D4/2 | C4+E4+G4/1 |"},
        {L"低音", L"C3/2 F3/2 | C3/2 R/2 |\nD3/2 G3/2 | C3/1 |"}
    };
    return piece;
}

class StudioWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimEnsembleStudio"; }
    std::wstring GetSkinFolder() override { return L"score_studio"; }
    std::wstring GetSkinFile() override { return L"studio.xml"; }

    void InitWindow() override
    {
        embedded_ = (::GetWindowLongPtr(m_hWnd, GWL_STYLE) & WS_CHILD) != 0;
        if (embedded_) {
            FindControl(L"maxbtn")->GetParent()->SetVisible(false);
        }
        staff_ = static_cast<ui::StaffEditor*>(FindControl(L"staff"));
        numbered_ = static_cast<ui::JianpuEditor*>(FindControl(L"numbered"));
        detailEditor_ = staff_;
        voices_ = static_cast<ui::ListBox*>(FindControl(L"voice_list"));
        score_ = static_cast<ui::EnsembleScore*>(FindControl(L"full_page"));
        score_->SetHistoryCallbacks([this] { RememberEdit(); }, [this](bool redo) { return Restore(redo); });
        score_->AttachVoiceSelected([this](ui::EventArgs*) {
            if (view_ != View::Detail) MarkVoice(score_->GetActiveVoice(), score_->GetCursor().symbol);
            return true;
        });
        score_->AttachValueChange([this](ui::EventArgs*) {
            Commit(score_->GetActiveEditor(), score_->GetActiveVoice());
            return true;
        });
        status_ = static_cast<ui::Label*>(FindControl(L"status"));
        for (ui::MusicScore* editor : {static_cast<ui::MusicScore*>(staff_), static_cast<ui::MusicScore*>(numbered_)}) {
            auto* other = editor == staff_ ? static_cast<ui::MusicScore*>(numbered_) : staff_;
            editor->AttachSetFocus([this, editor](ui::EventArgs*) { detailEditor_ = editor; return true; });
            editor->AttachKillFocus([editor, other](ui::EventArgs*) {
                other->SetCursor(editor->GetCursor());
                return true;
            });
            editor->AttachValueChange([this, editor](ui::EventArgs*) { Commit(editor, current_); return true; });
            editor->SetBeforeEditCallback([this] { RememberEdit(); });
        }
        Bind(L"full_staff", [this] { ChangeView(View::Staff); });
        Bind(L"full_numbers", [this] { ChangeView(View::Numbers); });
        Bind(L"detail", [this] { ChangeView(View::Detail); });
        Bind(L"add_voice", [this] { AddVoice(); });
        Bind(L"remove_voice", [this] { RemoveVoice(); });
        auto* readOnly = static_cast<ui::CheckBox*>(FindControl(L"read_only"));
        readOnly->AttachSelect([this](ui::EventArgs*) { SetReadOnly(true); return true; });
        readOnly->AttachUnSelect([this](ui::EventArgs*) { SetReadOnly(false); return true; });
        loop_ = static_cast<ui::CheckBox*>(FindControl(L"loop"));
        loop_->AttachSelect([this](ui::EventArgs*) { score_->SetLoop(true); return true; });
        loop_->AttachUnSelect([this](ui::EventArgs*) { score_->SetLoop(false); return true; });
        score_->SetPlaybackCallback([this](bool failed) {
            RefreshPlayheads();
            if (!score_->IsPlaying()) {
                static_cast<ui::Button*>(FindControl(L"play"))->SetText(L"合奏试听");
                SetTempo(piece_.bpm);
                status_->SetText(failed ? L"合奏中断，请检查 MIDI 输出设备。" : L"");
            }
        });
        Bind(L"play", [this] { if (score_->IsPlaying()) Stop(); else Play(Playback::Whole); });
        Bind(L"play_part", [this] { Play(Playback::SelectedPart); });
        Bind(L"play_ensemble", [this] { Play(Playback::SelectedEnsemble); });
        Bind(L"tempo_down", [this] { ChangeTempo(-4); });
        Bind(L"tempo_up", [this] { ChangeTempo(4); });
        Bind(L"undo", [this] { Restore(false); });
        Bind(L"redo", [this] { Restore(true); });
        Bind(L"open", [this] { Transfer(false); });
        Bind(L"save", [this] { Transfer(true); });
        Edit(L"note", [](ui::MusicScore& s) { s.InsertSymbol(L"C4"); });
        Edit(L"triad", [](ui::MusicScore& s) { s.InsertSymbol(L"C4+E4+G4/4"); });
        Edit(L"rest", [](ui::MusicScore& s) { s.InsertSymbol(L"R/4"); });
        Edit(L"bar", [](ui::MusicScore& s) { s.InsertSymbol(L"|"); });
        Bind(L"newline", [this] { ActiveEditor()->SetFocus(); BreakLine(); });
        Edit(L"shorter", [](ui::MusicScore& s) { s.ChangeDuration(true); });
        Edit(L"longer", [](ui::MusicScore& s) { s.ChangeDuration(false); });
        Edit(L"dot", [](ui::MusicScore& s) { s.ToggleDot(); });
        Edit(L"octave_up", [](ui::MusicScore& s) { s.ShiftOctave(true); });
        Edit(L"octave_down", [](ui::MusicScore& s) { s.ShiftOctave(false); });
        Edit(L"delete", [](ui::MusicScore& s) { s.DeleteSelection(); });
        Edit(L"copy", [](ui::MusicScore& s) { s.CopySelection(); });
        Edit(L"cut", [](ui::MusicScore& s) { s.CutSelection(); });
        Edit(L"paste", [](ui::MusicScore& s) { s.PasteClipboard(); });
        piece_ = OpeningScore();
        RebuildVoices(0);
        SetTempo(piece_.bpm);
        UpdateHistoryButtons();
    }

    LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override
    {
        if (message == WM_KEYDOWN && score_ && ActiveEditor() && ::GetKeyState(VK_CONTROL) < 0 && ::GetKeyState(VK_MENU) >= 0) {
            if (w == 'Z' || w == 'Y') {
                Restore(w == 'Y' || ::GetKeyState(VK_SHIFT) < 0);
                return 0;
            }
            if (w == 'A' || w == 'C' || w == 'X' || w == 'V') ActiveEditor()->SetFocus();
        }
        if (message == WM_DESTROY && score_ && score_->IsPlaying()) Stop();
        return WindowImplBase::HandleMessage(message, w, l);
    }
    void OnFinalMessage(HWND hwnd) override
    {
        if (!embedded_) ::PostQuitMessage(0);
        WindowImplBase::OnFinalMessage(hwnd);
    }
private:
    enum class View { Staff, Numbers, Detail };
    using Playback = ui::EnsembleScore::Audition;

    struct Location { size_t voice; ui::MusicScore::Cursor cursor; };
    struct EditStep { Ensemble piece; Location before, after; };
    std::vector<EditStep> history_;
    size_t applied_ = 0;

    void RememberEdit()
    {
        history_.resize(applied_);
        if (history_.size() == 64) history_.erase(history_.begin());
        Location loc{current_, ActiveEditor()->GetCursor()};
        history_.push_back({piece_, loc, loc});
        applied_ = history_.size();
    }
    void FinishEdit()
    {
        history_.back().after = {current_, ActiveEditor()->GetCursor()};
        UpdateHistoryButtons();
    }
    void SetReadOnly(bool readOnly)
    {
        score_->SetReadOnly(readOnly);
        staff_->SetReadOnly(readOnly);
        numbered_->SetReadOnly(readOnly);
        for (auto name : {L"cut", L"paste", L"note", L"triad", L"rest", L"bar", L"newline",
                          L"shorter", L"longer", L"dot", L"octave_up", L"octave_down", L"delete"})
            FindControl(name)->SetEnabled(!readOnly);
        UpdateVoiceButtons();
        UpdateHistoryButtons();
        SetTempo(piece_.bpm);
        UpdateHint();
        ActiveEditor()->SetFocus();
    }
    void UpdateHistoryButtons()
    {
        FindControl(L"undo")->SetEnabled(!score_->IsReadOnly() && applied_ > 0);
        FindControl(L"redo")->SetEnabled(!score_->IsReadOnly() && applied_ < history_.size());
    }
    bool Restore(bool redo)
    {
        if (score_->IsReadOnly() || (redo ? applied_ == history_.size() : applied_ == 0)) return false;
        Stop();
        auto& step = history_[redo ? applied_++ : --applied_];
        const auto loc = redo ? step.after : step.before;
        // Swap the document with the stored version so this same step is reversible.
        std::swap(step.piece, piece_);
        if (piece_.voices.size() != step.piece.voices.size()) RebuildVoices(loc.voice);
        else score_->SetVoices(piece_.voices);
        SelectVoice(loc.voice, loc.cursor.symbol);
        if (view_ == View::Detail) ActiveEditor()->SetCursor(loc.cursor);
        else score_->SelectVoice(loc.voice, loc.cursor);
        SetTempo(piece_.bpm);
        UpdateHistoryButtons();
        status_->SetText(redo ? L"已重做。" : L"已撤销。");
        return true;
    }
    void ChangeTempo(int delta)
    {
        RememberEdit();
        SetTempo(piece_.bpm + delta);
        FinishEdit();
    }

    void BreakLine()
    {
        if (view_ == View::Detail) ActiveEditor()->InsertLineBreak();
        else score_->InsertLineBreak();
    }

    void Commit(ui::MusicScore* source, size_t voice)
    {
        Stop();
        const auto cursor = source->GetCursor();
        piece_.voices[voice].score = source->GetScore();
        if (view_ == View::Detail) score_->SetVoiceScore(voice, piece_.voices[voice].score);
        for (ui::MusicScore* target : {static_cast<ui::MusicScore*>(staff_), static_cast<ui::MusicScore*>(numbered_)}) {
            if (target == source) continue;
            target->SetScoreSnapshot(*source);
            target->SetCursor(cursor);
        }
        status_->SetText(L"");
        FinishEdit();
    }

    ui::MusicScore* ActiveEditor() const
    {
        return view_ == View::Detail ? detailEditor_ : score_->GetActiveEditor();
    }

    void ChangeView(View view)
    {
        const auto selection = ActiveEditor()->GetCursor();
        view_ = view;
        if (view != View::Detail) score_->SetNumbered(view == View::Numbers);
        FindControl(L"detail_page")->SetVisible(view == View::Detail);
        score_->SetVisible(view != View::Detail);
        SelectVoice(current_, selection.symbol);
        if (view == View::Detail) detailEditor_->SetCursor(selection);
        else score_->SelectVoice(current_, selection);
        RefreshPlayheads();
    }
    void Bind(const wchar_t* name, std::function<void()> action)
    {
        static_cast<ui::Button*>(FindControl(name))->AttachClick([action](ui::EventArgs*) { action(); return true; });
    }
    void Edit(const wchar_t* name, void (*action)(ui::MusicScore&))
    {
        Bind(name, [this, action] { ActiveEditor()->SetFocus(); action(*ActiveEditor()); });
    }
    void SetTempo(int bpm)
    {
        piece_.bpm = (std::max)(40, (std::min)(240, bpm));
        static_cast<ui::Label*>(FindControl(L"tempo"))->SetText(std::to_wstring(piece_.bpm) + L" BPM");
        FindControl(L"tempo_down")->SetEnabled(!score_->IsReadOnly() && !score_->IsPlaying() && piece_.bpm > 40);
        FindControl(L"tempo_up")->SetEnabled(!score_->IsReadOnly() && !score_->IsPlaying() && piece_.bpm < 240);
    }
    void MarkVoice(size_t index, size_t selection)
    {
        current_ = index;
        const auto& voice = piece_.voices[index];
        static_cast<ui::Label*>(FindControl(L"voice_name"))->SetText(voice.name);
        for (ui::MusicScore* score : {static_cast<ui::MusicScore*>(staff_), static_cast<ui::MusicScore*>(numbered_)}) {
            score->SetScore(voice.score);
            score->SetSelection(selection);
            score->SetPlaybackPosition(score_->GetPlayingSymbol(index));
        }
        for (size_t i = 0; i < piece_.voices.size(); ++i) {
            auto button = static_cast<ui::Button*>(voices_->GetItemAt(i));
            const wchar_t* color = i == index ? L"#cbeae0" : L"#eff4f1";
            button->SetStateColor(ui::kControlStateNormal, color);
        }
    }
    void SelectVoice(size_t index, size_t selection)
    {
        MarkVoice(index, selection);
        if (view_ == View::Detail) {
            detailEditor_->SetFocus();
        } else {
            score_->SelectVoice(index, {selection, 0, 0});
        }
        UpdateHint();
        for (const auto& tab : {std::make_pair(L"full_staff", View::Staff), std::make_pair(L"full_numbers", View::Numbers),
                                std::make_pair(L"detail", View::Detail)}) {
            static_cast<ui::Button*>(FindControl(tab.first))->SetStateColor(ui::kControlStateNormal,
                tab.second == view_ ? L"#bfe4d4" : L"#eef4f0");
        }
    }
    void UpdateHint()
    {
        auto* hint = static_cast<ui::Label*>(FindControl(L"edit_hint"));
        if (score_->IsReadOnly())
            hint->SetText(L"只读模式。Ctrl+A 全选当前声部，Ctrl+C 复制选区，也可试听选中的片段。");
        else if (view_ == View::Detail)
            hint->SetText(L"Ctrl+A 全选当前声部，Ctrl+C 复制。Enter 换行，Ctrl+1–7 叠加或移除和弦音。");
        else
            hint->SetText(L"Ctrl+A 全选当前声部，Ctrl+C 复制。可在同一声部跨行拖选，Enter 换行，Shift+↑/↓ 升降八度。");
    }
    void SelectVoice(size_t index)
    {
        SelectVoice(index, index == current_ ? ActiveEditor()->GetSelection() : score_->GetVoiceCursor(index).symbol);
    }
    void RebuildVoices(size_t select)
    {
        voices_->RemoveAll();
        for (size_t i = 0; i < piece_.voices.size(); ++i) {
            auto button = new ui::Button;
            voices_->Add(button);
            button->SetClass(L"voice_item");
            button->SetText(piece_.voices[i].name);
            button->AttachClick([this, i](ui::EventArgs*) { SelectVoice(i); return true; });
        }
        UpdateVoiceButtons();
        score_->SetVoices(piece_.voices);
        SelectVoice(select, 0);
    }
    void UpdateVoiceButtons()
    {
        FindControl(L"add_voice")->SetEnabled(!score_->IsReadOnly() && piece_.voices.size() < MaxVoices);
        FindControl(L"remove_voice")->SetEnabled(!score_->IsReadOnly() && piece_.voices.size() > 1);
    }
    void AddVoice()
    {
        if (piece_.voices.size() >= MaxVoices) return;
        Stop();
        int n = static_cast<int>(piece_.voices.size()) + 1;
        std::wstring name;
        do { name = L"声部 " + std::to_wstring(n++); }
        while (std::any_of(piece_.voices.begin(), piece_.voices.end(), [&](const Voice& v) { return v.name == name; }));
        RememberEdit();
        piece_.voices.push_back({name, L""});
        RebuildVoices(piece_.voices.size() - 1);
        FinishEdit();
    }
    void RemoveVoice()
    {
        if (piece_.voices.size() <= 1) return;
        Stop();
        if (!piece_.voices[current_].score.empty() &&
            ::MessageBoxW(m_hWnd, (L"删除声部「" + piece_.voices[current_].name + L"」及其中的音符？").c_str(),
                          L"简线合一", MB_YESNO | MB_DEFBUTTON2) != IDYES) return;
        RememberEdit();
        piece_.voices.erase(piece_.voices.begin() + current_);
        RebuildVoices((std::min)(current_, piece_.voices.size() - 1));
        FinishEdit();
    }
    void Play(Playback mode)
    {
        if (view_ == View::Detail) score_->SelectVoice(current_, ActiveEditor()->GetCursor(), false);
        const auto result = score_->Play(mode, piece_.bpm);
        if (result != ui::EnsembleScore::PlayResult::Started) {
            status_->SetText(result == ui::EnsembleScore::PlayResult::DeviceError ? L"无法打开 Windows MIDI 输出设备。" :
                mode == Playback::Whole ? L"请先输入音符。" : L"请在同一声部拖选要试听的音符或休止符。");
            return;
        }
        SetTempo(piece_.bpm);
        static_cast<ui::Button*>(FindControl(L"play"))->SetText(L"停止试听");
        status_->SetText(mode == Playback::Whole ? L"正在合奏" : mode == Playback::SelectedPart ?
            L"选区独奏 · " + piece_.voices[current_].name : L"选区合奏 · 全部声部");
    }
    void RefreshPlayheads()
    {
        const int symbol = score_->GetPlayingSymbol(current_);
        staff_->SetPlaybackPosition(symbol);
        numbered_->SetPlaybackPosition(symbol);
    }
    void Stop() { score_->Stop(); }
    void Transfer(bool save)
    {
        Stop();
        wchar_t path[MAX_PATH] = {};
        OPENFILENAMEW dlg = {};
        dlg.lStructSize = sizeof(dlg);
        dlg.hwndOwner = m_hWnd;
        dlg.lpstrFile = path;
        dlg.nMaxFile = _countof(path);
        dlg.lpstrFilter = L"简线合一乐谱 (*.nscore)\0*.nscore\0";
        dlg.lpstrDefExt = L"nscore";
        dlg.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if (!(save ? GetSaveFileNameW(&dlg) : GetOpenFileNameW(&dlg))) return;
        if (save) {
            const auto bytes = Encode(piece_);
            std::wstring directory;
            wchar_t temp[MAX_PATH] = {};
            bool ok = nbase::FilePathApartDirectory(path, directory) && GetTempFileNameW(directory.c_str(), L"ens", 0, temp);
            if (ok) {
                ok = nbase::WriteFile(temp, bytes) == static_cast<int>(bytes.size()) &&
                     MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
                if (!ok) DeleteFileW(temp);
            }
            status_->SetText(ok ? L"已保存全部声部。" : L"无法写入乐谱文件。");
        } else {
            std::string bytes;
            if (!nbase::ReadFileToString(path, bytes) || !Decode(bytes, piece_)) {
                status_->SetText(L"无法读取乐谱，请检查文件格式。");
                return;
            }
            RebuildVoices(0);
            SetTempo(piece_.bpm);
            history_.clear();
            applied_ = 0;
            UpdateHistoryButtons();
            status_->SetText(L"已打开乐谱。");
        }
    }
    bool embedded_ = false;
    Ensemble piece_;
    size_t current_ = 0;
    ui::StaffEditor* staff_ = nullptr;
    ui::JianpuEditor* numbered_ = nullptr;
    ui::MusicScore* detailEditor_ = nullptr;
    ui::ListBox* voices_ = nullptr;
    ui::EnsembleScore* score_ = nullptr;
    View view_ = View::Staff;
    ui::CheckBox* loop_ = nullptr;
    ui::Label* status_ = nullptr;
};

} // namespace

ui::WindowImplBase* CreateScoreStudio() { return new StudioWindow; }
} // namespace score_studio
