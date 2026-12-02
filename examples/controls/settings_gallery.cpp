#include "stdafx.h"
#include "settings_gallery.h"

namespace {
class SettingsGallery : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"settings_gallery.xml"; }
    std::wstring GetWindowClassName() const override { return L"ControlsSettingsGallery"; }

    LRESULT HandleMessage(UINT msg, WPARAM key, LPARAM data) override
    {
        if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && shortcut_ && !reset_dialog_->IsOpen()) {
            auto* focus = GetFocus();
            if (focus != shortcut_ && !ui::PlaceHolder::IsChild(password_, focus) &&
                shortcut_->MatchesKey(key)) {
                navigation_->SelectItem(2);
                autoplay_->SetFocus();
                return 0;
            }
        }
        return WindowImplBase::HandleMessage(msg, key, data);
    }

    void InitWindow() override
    {
        navigation_ = static_cast<ui::NavigationView*>(FindControl(L"navigation"));
        path_ = static_cast<ui::BreadcrumbBar*>(FindControl(L"path"));
        autoplay_ = static_cast<ui::ToggleSwitch*>(FindControl(L"autoplay"));
        captions_ = static_cast<ui::ToggleSwitch*>(FindControl(L"captions"));
        reset_dialog_ = static_cast<ui::ContentDialogHost*>(FindControl(L"reset_dialog"));
        password_ = static_cast<ui::PasswordBox*>(FindControl(L"course_password"));
        shortcut_ = static_cast<ui::HotKeyBox*>(FindControl(L"playback_shortcut"));
        auto* clear = static_cast<ui::Button*>(FindControl(L"clear_password"));
        password_->AttachTextChange([this, clear](ui::EventArgs*) {
            clear->SetEnabled(password_->GetEditor()->GetTextLength() != 0);
            return true;
        });
        clear->AttachClick([this](ui::EventArgs*) {
            password_->SetText(L"");
            password_->GetEditor()->SetFocus();
            return true;
        });
        path_->SetNavigateCallback([this](const std::wstring& key) {
            if (key == L"workspace") navigation_->SelectItem(0);
            else if (key == L"preferences") navigation_->SelectItem(1);
        });
        navigation_->AttachSelect([this](ui::EventArgs*) {
            UpdatePath();
            return true;
        });
        BindPageButton(L"open_preferences", 1);
        BindPageButton(L"open_playback", 2);
        BindPageButton(L"open_input_settings", 1);
        auto changed = [this](ui::EventArgs*) {
            UpdateSummary();
            return true;
        };
        autoplay_->AttachSelect(changed);
        autoplay_->AttachUnSelect(changed);
        captions_->AttachSelect(changed);
        captions_->AttachUnSelect(changed);
        static_cast<ui::Button*>(FindControl(L"restore"))->AttachClick([this](ui::EventArgs*) {
            reset_dialog_->Show([this](ui::ContentDialogResult result) {
                if (result == ui::ContentDialogResult::Primary) {
                    autoplay_->Selected(false, false);
                    captions_->Selected(true, false);
                    UpdateSummary();
                }
            });
            return true;
        });
        UpdatePath();
        UpdateSummary();
    }

private:
    void BindPageButton(const wchar_t* name, int page)
    {
        static_cast<ui::Button*>(FindControl(name))->AttachClick([this, page](ui::EventArgs*) {
            navigation_->SelectItem(page);
            return true;
        });
    }

    void UpdatePath()
    {
        std::vector<ui::BreadcrumbBar::Item> items = {{L"workspace", L"课程空间"}};
        if (navigation_->GetCurSel() >= 1) items.push_back({L"preferences", L"学习偏好"});
        if (navigation_->GetCurSel() == 2) items.push_back({L"playback", L"播放设置"});
        path_->SetItems(items);
    }

    void UpdateSummary()
    {
        const std::wstring text = std::wstring(L"自动连播") + (autoplay_->IsSelected() ? L"已开启" : L"已关闭")
            + L"  ·  字幕" + (captions_->IsSelected() ? L"已开启" : L"已关闭");
        static_cast<ui::Label*>(FindControl(L"summary"))->SetText(text);
        static_cast<ui::Label*>(FindControl(L"playback_summary"))->SetText(text);
    }

    ui::HotKeyBox* shortcut_ = nullptr;
    ui::PasswordBox* password_ = nullptr;
    ui::ContentDialogHost* reset_dialog_ = nullptr;
    ui::NavigationView* navigation_ = nullptr;
    ui::BreadcrumbBar* path_ = nullptr;
    ui::ToggleSwitch* autoplay_ = nullptr;
    ui::ToggleSwitch* captions_ = nullptr;
};
}

void ShowSettingsGallery(HWND owner)
{
    auto* window = new SettingsGallery;
    auto alive = window->GetWeakFlag();
    if (window->Create(owner, L"导航与设置", WS_OVERLAPPEDWINDOW, 0, false)) {
        window->CenterWindow();
        window->ShowWindow();
    } else if (!alive.expired()) {
        delete window;
    }
}
