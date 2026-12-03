#include "stdafx.h"
#include "motion_form.h"
#include "studio_controls.h"
#include "ui_components/advanced_controls.h"

namespace {

class MotionForm : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"MotionControls"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"motion.xml"; }

    void InitWindow() override
    {
        auto* editor = static_cast<ui::RichEdit*>(FindControl(L"sample_name"));
        auto* bubble = static_cast<gallery::ValidationBubble*>(FindControl(L"sample_bubble"));
        auto* status = static_cast<ui::Label*>(FindControl(L"sample_status"));
        static_cast<ui::Button*>(FindControl(L"sample_submit"))->AttachClick([editor, bubble, status](ui::EventArgs*) {
            if (nbase::StringTrim(editor->GetText().c_str()).empty()) { editor->SetFocus(); bubble->Show(editor,L"请填写名称"); }
            else { bubble->Dismiss(); status->SetText(L"校验通过"); }
            return true;
        });
        editor->AttachTextChange([bubble,status](ui::EventArgs*) { bubble->Dismiss(); status->SetText(L""); return true; });
        auto* skeleton = static_cast<gallery::CourseSkeleton*>(FindControl(L"sample_skeleton"));
        static_cast<ui::Button*>(FindControl(L"sample_load"))->AttachClick([skeleton](ui::EventArgs*) { skeleton->Load({}); return true; });
        auto* quote = static_cast<ui::Button*>(FindControl(L"sample_quote"));
        static_cast<ui::Button*>(FindControl(L"quote_refresh"))->AttachClick([quote](ui::EventArgs*) { quote->Activate(); return true; });
        gallery::BindFilterFold(this,L"sample_fold",L"sample_panel",42,filter_motion_);
        preview_ = static_cast<ui::MotionBox*>(FindControl(L"preview"));
        auto play = static_cast<ui::Button*>(FindControl(L"play"));
        exit_ = static_cast<ui::Button*>(FindControl(L"exit"));
        stop_ = static_cast<ui::Button*>(FindControl(L"stop"));
        status_ = static_cast<ui::Label*>(FindControl(L"motion_status"));
        auto duration = static_cast<ui::SpinBox*>(FindControl(L"duration"));
        auto enabled = static_cast<ui::CheckBox*>(FindControl(L"motion_enabled"));

        duration->SetValue(preview_->GetDuration(), false);
        enabled->Selected(preview_->IsMotionEnabled());
        BindEffect(L"fade", ui::MotionEffect::Fade);
        BindEffect(L"slide", ui::MotionEffect::Slide);
        BindEffect(L"fade-slide", ui::MotionEffect::FadeSlide);

        preview_->SetCompleteCallback([this]() {
            const bool visible = preview_->IsVisible();
            exit_->SetEnabled(visible);
            stop_->SetEnabled(!visible);
            if (preview_->IsMotionEnabled()) status_->SetText(visible ? L"已入场" : L"已退场");
            else status_->SetText(visible ? L"已直接显示" : L"已直接隐藏");
        });
        play->AttachClick([this](ui::EventArgs*) {
            Play(true);
            return true;
        });
        exit_->AttachClick([this](ui::EventArgs*) {
            Play(false);
            return true;
        });
        stop_->AttachClick([this](ui::EventArgs*) {
            Stop(L"已复位");
            return true;
        });
        duration->AttachValueChange([this, duration](ui::EventArgs*) {
            preview_->SetDuration(duration->GetIntValue());
            return true;
        });
        auto toggle = [this, enabled](ui::EventArgs*) {
            const bool on = enabled->IsSelected();
            const bool wasPlaying = preview_->IsPlaying();
            preview_->SetMotionEnabled(on);
            if (!wasPlaying) status_->SetText(on ? (preview_->IsVisible() ? L"就绪" : L"已退场") : L"已关闭动画");
            return true;
        };
        enabled->AttachSelect(toggle);
        enabled->AttachUnSelect(toggle);
    }

private:
    void BindEffect(const wchar_t* name, ui::MotionEffect effect)
    {
        auto option = static_cast<ui::Option*>(FindControl(name));
        option->Selected(effect == preview_->GetEffect());
        option->AttachSelect([this, effect](ui::EventArgs*) {
            preview_->SetEffect(effect);
            Play(true);
            return true;
        });
    }

    void Play(bool entering)
    {
        stop_->SetEnabled(true);
        exit_->SetEnabled(entering);
        status_->SetText(entering ? L"正在入场" : L"正在退场");
        if (entering) preview_->Play();
        else preview_->PlayOut();
    }

    void Stop(const std::wstring& status)
    {
        preview_->Stop();
        exit_->SetEnabled(true);
        stop_->SetEnabled(false);
        status_->SetText(status);
    }

    ui::MotionTimeline filter_motion_;
    ui::MotionBox* preview_ = nullptr;
    ui::Button* exit_ = nullptr;
    ui::Button* stop_ = nullptr;
    ui::Label* status_ = nullptr;
};
}

ui::WindowImplBase* CreateMotionForm()
{
    return new MotionForm;
}
