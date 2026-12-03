#include "base/base.h"
#include "duilib/UIlib.h"
#include "ui_components/flash_player/flash_player.h"
#include "lesson_window.h"

#include <commdlg.h>

#pragma comment(lib, "comdlg32.lib")

namespace {

class LessonWindow : public ui::WindowImplBase
{
public:
    explicit LessonWindow(bool standalone) : standalone_(standalone) {}

    std::wstring GetSkinFolder() override { return L"flash"; }
    std::wstring GetSkinFile() override { return L"flash.xml"; }
    std::wstring GetWindowClassName() const override { return L"FlashLessonWindow"; }

    ui::Control* CreateControl(const std::wstring& type) override
    {
        return nim_comp::FlashPlayer::CreateControl(type);
    }

    void InitWindow() override
    {
        player_ = static_cast<nim_comp::FlashPlayer*>(FindControl(L"player"));
        static_cast<ui::Button*>(FindControl(L"open"))->AttachClick([this](ui::EventArgs*) {
            wchar_t path[32768] = {};
            OPENFILENAMEW dialog = {};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = GetHWND();
            const auto& translate = ui::MutiLanSupport::GetInstance()->GetDisplayTranslator();
            const std::wstring title = translate ? translate(L"打开 Flash 课件") : L"打开 Flash 课件";
            std::wstring filter = translate ? translate(L"Flash 课件 (*.swf)") : L"Flash 课件 (*.swf)";
            filter.push_back(0);
            filter.append(L"*.swf");
            filter.push_back(0);
            dialog.lpstrTitle = title.c_str();
            dialog.lpstrFilter = filter.c_str();
            dialog.lpstrFile = path;
            dialog.nMaxFile = _countof(path);
            dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
            if (::GetOpenFileNameW(&dialog))
                Load(path);
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"sample"))->AttachClick([this](ui::EventArgs*) {
            Load(sample_path_);
            return true;
        });
        sample_path_ = ui::GlobalManager::GetResourcePath() + L"flash\\lesson.swf";
        Load(sample_path_);
    }

    LRESULT OnDestroy(UINT message, WPARAM wparam, LPARAM lparam, BOOL& handled) override
    {
        if (standalone_)
            ::PostQuitMessage(0);
        return WindowImplBase::OnDestroy(message, wparam, lparam, handled);
    }

private:
    void Load(const std::wstring& path)
    {
        auto* title = static_cast<ui::Label*>(FindControl(L"lesson_title"));
        auto* hint = static_cast<ui::Label*>(FindControl(L"lesson_hint"));
        const bool sample = _wcsicmp(path.c_str(), sample_path_.c_str()) == 0;
        const auto slash = path.find_last_of(L"\\/");
        const auto file = slash == std::wstring::npos ? path : path.substr(slash + 1);
        title->SetText(sample ? L"沿三角形走一圈" : file);
        title->SetToolTipText(path);
        hint->SetVisible(sample);
        player_->LoadFile(path);
    }

    const bool standalone_;
    nim_comp::FlashPlayer* player_ = nullptr;
    std::wstring sample_path_;
};

}  // namespace

ui::WindowImplBase* CreateFlashLessonPage()
{
    return new LessonWindow(false);
}

HWND ShowFlashLessonWindow(HWND owner)
{
    auto* window = new LessonWindow(owner == nullptr);
    const auto lifetime = window->GetWeakFlag();
    const HWND hwnd = window->Create(owner, L"Flash 课件播放器", WS_OVERLAPPEDWINDOW, 0, false);
    if (!hwnd) {
        // The framework deletes the C++ window if WM_NCDESTROY has already run.
        if (!lifetime.expired())
            delete window;
        return nullptr;
    }
    window->CenterWindow();
    window->ShowWindow();
    return hwnd;
}
