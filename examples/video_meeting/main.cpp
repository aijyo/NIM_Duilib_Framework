#include "base/base.h"
#include "duilib/UIlib.h"
#include "meeting_form.h"
#include <crtdbg.h>
#include <cstdio>
#include <fstream>
#include <iostream>

enum ThreadId {
    kThreadUI = 0,
};

class MeetingMainThread : public nbase::FrameworkThread {
public:
    MeetingMainThread(bool self_test, bool layered, bool popup_style, std::wstring drag_log)
        : nbase::FrameworkThread("MainThread"),
          self_test_(self_test),
          layered_(layered),
          popup_style_(popup_style),
          drag_log_(std::move(drag_log)) {}

    int ExitCode() const { return exit_code_; }

private:
    void Init() override {
        std::wcout << L"[TRACE] Startup begin\n";
        nbase::ThreadManager::RegisterThread(kThreadUI);
        std::wstring theme_dir = nbase::win32::GetCurrentModuleDirectory();
        ui::GlobalManager::Startup(theme_dir + L"resources\\", ui::CreateControlCallback(), false);
        std::wcout << L"[TRACE] GlobalManager::Startup ok\n";

        auto* form = new VideoMeetingForm(layered_, drag_log_);
        std::wcout << L"[TRACE] Calling Create()\n";
        // Use WS_POPUP (without WS_THICKFRAME) for custom-chrome windows so Windows 11
        // DWM/Snap does not render an opaque gray non-client/snap box when dragging across
        // heterogeneous display adapters (e.g., Basic Display Driver <-> Intel UHD 770).
        // 8-direction resizing is handled cleanly in VideoMeetingForm::HandleMessage.
        DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        form->Create(nullptr, L"NIM Duilib GPU Video Stage", style, 0, layered_);
        std::wcout << L"[TRACE] Create() ok, hwnd=" << form->GetHWND() << L"\n";
        form->CenterWindow();

        if (self_test_) {
            std::wcout << L"[TRACE] RunSelfTest() begin\n";
            exit_code_ = form->RunSelfTest();
            std::wcout << L"[TRACE] RunSelfTest() done code=" << exit_code_ << L"\n";
            if (form->GetHWND() && ::IsWindow(form->GetHWND())) {
                ::DestroyWindow(form->GetHWND());
            }
            std::wcout << L"[TRACE] DestroyWindow() done\n";
            ::PostQuitMessage(exit_code_);
        } else {
            form->ShowWindow(true);
        }
    }

    void Cleanup() override {
        ui::GlobalManager::Shutdown();
        SetThreadWasQuitProperly(true);
        nbase::ThreadManager::UnregisterThread();
    }

    bool self_test_ = false;
    bool layered_ = true;
    bool popup_style_ = false;
    std::wstring drag_log_;
    int exit_code_ = 0;
};

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, LPWSTR lpCmdLine, int) {
    bool self_test = false;
    bool layered = true;
    bool popup_style = false;
    std::wstring log_path;
    std::wstring drag_log_path;
    if (lpCmdLine) {
        std::wstring cmd(lpCmdLine);
        if (cmd.find(L"--self-test") != std::wstring::npos) self_test = true;
        if (cmd.find(L"--non-layered") != std::wstring::npos) layered = false;
        if (cmd.find(L"--popup-style") != std::wstring::npos) popup_style = true;
        size_t pos = cmd.find(L"--log=");
        if (pos != std::wstring::npos) {
            size_t end = cmd.find(L' ', pos);
            log_path = cmd.substr(pos + 6, end == std::wstring::npos ? std::wstring::npos : end - pos - 6);
        }
        size_t dpos = cmd.find(L"--drag-log=");
        if (dpos != std::wstring::npos) {
            size_t end = cmd.find(L' ', dpos);
            drag_log_path = cmd.substr(dpos + 11, end == std::wstring::npos ? std::wstring::npos : end - dpos - 11);
        }
    }

    if (self_test) {
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
        _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);

        if (!log_path.empty()) {
            FILE* fp_out = nullptr;
            FILE* fp_err = nullptr;
            _wfreopen_s(&fp_out, log_path.c_str(), L"w", stdout);
            _wfreopen_s(&fp_err, (log_path + L".err").c_str(), L"w", stderr);
            setvbuf(stdout, nullptr, _IONBF, 0);
            setvbuf(stderr, nullptr, _IONBF, 0);
        } else if (::AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* fp = nullptr;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            freopen_s(&fp, "CONOUT$", "w", stderr);
        }
    }

    MeetingMainThread thread(self_test, layered, popup_style, drag_log_path);
    thread.RunOnCurrentThreadWithLoop(nbase::MessageLoop::kUIMessageLoop);
    std::wcout.flush();
    std::wcerr.flush();
    return thread.ExitCode();
}
