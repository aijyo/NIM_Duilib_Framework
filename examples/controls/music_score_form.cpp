#include "stdafx.h"
#include "music_score_form.h"
#include "ui_components/spin_box/spin_box.h"
#include <commdlg.h>
#include <mmsystem.h>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "winmm.lib")

namespace {
class MusicScoreForm : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"MusicScoreGallery"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"music_score.xml"; }

    void InitWindow() override
    {
        auto staff = static_cast<ui::StaffEditor*>(FindControl(L"staff"));
        auto jianpu = static_cast<ui::JianpuEditor*>(FindControl(L"jianpu"));
        auto staffView = static_cast<ui::StaffView*>(FindControl(L"staff_preview"));
        auto jianpuView = static_cast<ui::JianpuView*>(FindControl(L"jianpu_preview"));
        scores_ = {staff, jianpu, staffView, jianpuView};
        active_ = staff;
        tempo_ = static_cast<ui::SpinBox*>(FindControl(L"tempo"));
        status_ = static_cast<ui::Label*>(FindControl(L"score_status"));
        Sync(staff);
        for (ui::MusicScore* editor : {static_cast<ui::MusicScore*>(staff), static_cast<ui::MusicScore*>(jianpu)})
            editor->AttachValueChange([this, editor](ui::EventArgs*) { Sync(editor); return true; });
        auto switchTo = [=](ui::MusicScore* editor) {
            editor->SetSelection(active_->GetSelection());
            active_ = editor;
            staff->SetVisible(editor == staff);
            jianpu->SetVisible(editor == jianpu);
            editor->SetFocus();
            return true;
        };
        static_cast<ui::Option*>(FindControl(L"use_staff"))->AttachSelect(
            [=](ui::EventArgs*) { return switchTo(staff); });
        static_cast<ui::Option*>(FindControl(L"use_jianpu"))->AttachSelect(
            [=](ui::EventArgs*) { return switchTo(jianpu); });

        Command(L"note", [](ui::MusicScore& s) { s.InsertSymbol(L"C4/4"); });
        Command(L"rest", [](ui::MusicScore& s) { s.InsertSymbol(L"R/4"); });
        Command(L"up", [](ui::MusicScore& s) { s.MovePitch(1); });
        Command(L"down", [](ui::MusicScore& s) { s.MovePitch(-1); });
        Command(L"shorter", [](ui::MusicScore& s) { s.ChangeDuration(true); });
        Command(L"longer", [](ui::MusicScore& s) { s.ChangeDuration(false); });
        Command(L"remove", [](ui::MusicScore& s) { s.DeleteSelection(); });
        Command(L"bar", [](ui::MusicScore& s) { s.InsertSymbol(L"|"); });
        Command(L"dot", [](ui::MusicScore& s) { s.ToggleDot(); });
        Command(L"sharp", [](ui::MusicScore& s) { s.SetAccidental(1); });
        Command(L"flat", [](ui::MusicScore& s) { s.SetAccidental(-1); });
        Command(L"natural", [](ui::MusicScore& s) { s.SetAccidental(0); });
        static_cast<ui::Button*>(FindControl(L"play"))->AttachClick([this](ui::EventArgs*) {
            if (device_) StopPlayback(); else StartPlayback();
            return true;
        });
        for (bool save : {false, true})
            static_cast<ui::Button*>(FindControl(save ? L"save" : L"open"))->AttachClick([this, save](ui::EventArgs*) {
                TransferScore(save);
                return true;
            });
    }

    LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override
    {
        if (message == WM_TIMER && w == kPlaybackTimer) {
            if (device_) AdvancePlayback();
            return 0;
        }
        if (device_ && (message == WM_DESTROY || (message == WM_SHOWWINDOW && !w)))
            StopPlayback();
        return WindowImplBase::HandleMessage(message, w, l);
    }
private:
    void Sync(ui::MusicScore* source)
    {
        StopPlayback();
        const auto score = source->GetScore();
        for (auto target : scores_) if (target != source) target->SetScore(score);
        status_->SetTextId(L"");
    }

    void StartPlayback()
    {
        sequence_ = active_->GetPlaybackNotes();
        if (sequence_.empty()) { status_->SetTextId(L"score.empty"); return; }
        if (midiOutOpen(&device_, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            device_ = nullptr;
            status_->SetTextId(L"score.audio_error");
            return;
        }
        status_->SetTextId(L"");
        tempo_->CommitEdit(false);
        bpm_ = static_cast<int>(tempo_->GetValue());
        tempo_->SetEnabled(false);
        static_cast<ui::Button*>(FindControl(L"play"))->SetTextId(L"score.stop");
        next_ = 0;
        elapsedTicks_ = 0;
        startTime_ = timeGetTime();
        AdvancePlayback();
    }

    void AdvancePlayback()
    {
        if (next_) {
            for (int key : sequence_[next_ - 1].midiKeys) midiOutShortMsg(device_, 0x80 | (key << 8));
        }
        if (next_ == sequence_.size()) { StopPlayback(); return; }
        const auto& note = sequence_[next_++];
        for (int key : note.midiKeys) {
            if (midiOutShortMsg(device_, 0x90 | (key << 8) | (85 << 16)) != MMSYSERR_NOERROR) {
                StopPlayback();
                status_->SetTextId(L"score.audio_error");
                return;
            }
        }
        for (auto score : scores_) score->SetPlaybackPosition(static_cast<int>(note.symbol));
        elapsedTicks_ += note.ticks;
        const auto deadline = elapsedTicks_ * 60000 / (bpm_ * ui::MusicScore::TicksPerQuarter);
        const auto elapsed = static_cast<DWORD>(timeGetTime() - startTime_);
        const UINT delay = static_cast<UINT>((std::max)(1LL, deadline - elapsed));
        if (!::SetTimer(m_hWnd, kPlaybackTimer, delay, nullptr)) {
            StopPlayback();
            status_->SetTextId(L"score.audio_error");
        }
    }

    void StopPlayback()
    {
        if (!device_) return;
        ::KillTimer(m_hWnd, kPlaybackTimer);
        midiOutReset(device_);
        midiOutClose(device_);
        device_ = nullptr;
        for (auto score : scores_) score->SetPlaybackPosition(-1);
        tempo_->SetEnabled(true);
        static_cast<ui::Button*>(FindControl(L"play"))->SetTextId(L"score.play");
    }

    void TransferScore(bool save)
    {
        StopPlayback();
        wchar_t path[MAX_PATH] = {};
        OPENFILENAMEW dialog = {};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = m_hWnd;
        dialog.lpstrFilter = L"Score text (*.txt)\0*.txt\0";
        dialog.lpstrDefExt = L"txt";
        dialog.lpstrFile = path;
        dialog.nMaxFile = _countof(path);
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if (!(save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))) return;
        if (save) {
            std::wstring dir;
            wchar_t temp[MAX_PATH] = {};
            const std::string bytes = nbase::UTF16ToUTF8(active_->GetScore());
            bool ok = nbase::FilePathApartDirectory(path, dir) && GetTempFileNameW(dir.c_str(), L"nsc", 0, temp);
            if (ok) {
                ok = nbase::WriteFile(temp, bytes) == static_cast<int>(bytes.size()) &&
                     MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
                if (!ok) DeleteFileW(temp);
            }
            status_->SetTextId(ok ? L"score.saved" : L"score.file_error");
        } else {
            std::string bytes;
            if (!nbase::ReadFileToString(path, bytes)) { status_->SetTextId(L"score.file_error"); return; }
            if (bytes.compare(0, 3, "\xef\xbb\xbf") == 0) bytes.erase(0, 3);
            // Tokens are ASCII. Refuse malformed encodings without clearing the current score.
            const std::wstring text(bytes.begin(), bytes.end());
            status_->SetTextId(active_->SetScore(text, true) ? L"score.loaded" : L"score.invalid");
        }
    }

    void Command(const wchar_t* name, void (*action)(ui::MusicScore&))
    {
        static_cast<ui::Button*>(FindControl(name))->AttachClick([this, action](ui::EventArgs*) {
            active_->SetFocus();
            action(*active_);
            return true;
        });
    }
    ui::MusicScore* active_ = nullptr;
    std::vector<ui::MusicScore*> scores_;
    ui::SpinBox* tempo_ = nullptr;
    ui::Label* status_ = nullptr;
    enum { kPlaybackTimer = 0x4d53 };
    HMIDIOUT device_ = nullptr;
    std::vector<ui::MusicScore::TimedNote> sequence_;
    size_t next_ = 0;
    int bpm_ = 96;
    long long elapsedTicks_ = 0;
    DWORD startTime_ = 0;
};
}

ui::WindowImplBase* CreateMusicScoreForm() { return new MusicScoreForm; }
