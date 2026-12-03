#include "stdafx.h"
#include "task_wizard.h"
#include "gallery_resources.h"
#include "ui_components/advanced_controls.h"
#include <cmath>

std::wstring TaskWizardDraft::ValidateTitle(const std::wstring& text)
{
    const auto value = nbase::StringTrim(text.c_str());
    if (value.empty()) return L"任务名称不能为空";
    if (value.size() > 24) return L"任务名称最多 24 个字符";
    return {};
}

std::wstring TaskWizardDraft::ValidateHours(const std::wstring& text)
{
    const auto value = nbase::StringTrim(text.c_str());
    wchar_t* end = nullptr;
    const double hours = std::wcstod(value.c_str(), &end);
    if (end == value.c_str() || *end || !std::isfinite(hours)) return L"请输入有效工时数字";
    if (hours < 0.5 || hours > 100) return L"工时需在 0.5 到 100 之间";
    return {};
}

namespace {
class TaskWizardForm : public ui::WindowImplBase {
public:
    explicit TaskWizardForm(std::function<bool(const TaskWizardDraft&)> create)
        : create_(std::move(create)) {}

    std::wstring GetWindowClassName() const override { return L"TaskWizardControls"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"task_wizard.xml"; }

    LRESULT HandleMessage(UINT msg, WPARAM w, LPARAM l) override {
        if(msg==ui::GlobalManager::GetSkinChangedMessage()) ::SetWindowTextW(m_hWnd,gallery::Caption(L"新建任务").c_str());
        return WindowImplBase::HandleMessage(msg,w,l);
    }

    void InitWindow() override
    {
        auto wizard = static_cast<ui::Wizard*>(FindControl(L"task_wizard"));
        auto nameField = static_cast<ui::ValidationField*>(FindControl(L"task_title_field"));
        title_ = nameField->GetEditor();
        auto hoursField = static_cast<ui::ValidationField*>(FindControl(L"task_hours_field"));
        hours_ = hoursField->GetEditor();
        nameField->SetValidator(TaskWizardDraft::ValidateTitle);
        hoursField->SetValidator(TaskWizardDraft::ValidateHours);
        // Only the transition from incomplete to ready calls attention to Next. Typing more
        // valid characters, advancing to Status, and the final Create action stay quiet.
        auto* next = wizard->GetNextButton();
        const auto updateReminder = [this, wizard, next](ui::EventArgs*) {
            const bool ready = wizard->GetCurrentStep() == 0 &&
                TaskWizardDraft::ValidateTitle(title_->GetText()).empty() &&
                TaskWizardDraft::ValidateHours(hours_->GetText()).empty();
            next->SetAttention(ready);
            return true;
        };
        title_->AttachTextChange(updateReminder);
        hours_->AttachTextChange(updateReminder);
        for (const auto name : {L"task_pending", L"task_active", L"task_completed", L"task_paused"})
            options_.push_back(static_cast<ui::Option*>(FindControl(name)));
        auto saveError = static_cast<ui::Label*>(FindControl(L"task_save_error"));
        wizard->AttachStepChange([this, wizard, saveError](ui::EventArgs*) {
            wizard->GetNextButton()->SetAttention(false);
            saveError->SetVisible_(false);
            if (wizard->GetCurrentStep() == 2) {
                auto task = Draft();
                static_cast<ui::Label*>(FindControl(L"task_confirm_title"))->SetText(task.title);
                static_cast<ui::Label*>(FindControl(L"task_confirm_hours"))->SetText(task.hours + L" 小时");
                static_cast<ui::Label*>(FindControl(L"task_confirm_status"))->SetText(task.status);
            }
            return true;
        });
        wizard->SetFinishCallback([this, saveError]() {
            auto weak = GetWeakFlag();
            const auto create = create_;
            const bool saved = create && create(Draft());
            if (!weak.expired()) {
                if (saved) Close(IDOK);
                else saveError->SetVisible_(true);
            }
            return saved;
        });
        wizard->SetCancelCallback([this]() { Close(IDCANCEL); });
        updateReminder(nullptr);
        title_->SetFocus();
    }

private:
    TaskWizardDraft Draft() const
    {
        TaskWizardDraft draft;
        draft.title = nbase::StringTrim(title_->GetText().c_str());
        draft.hours = nbase::StringPrintf(L"%.1f", std::wcstod(hours_->GetText().c_str(), nullptr));
        for (auto option : options_) {
            if (option->IsSelected()) { draft.status = option->GetText(); break; }
        }
        return draft;
    }

    std::function<bool(const TaskWizardDraft&)> create_;
    ui::RichEdit *title_ = nullptr, *hours_ = nullptr;
    std::vector<ui::Option*> options_;
};
}

void ShowTaskWizard(HWND owner, std::function<bool(const TaskWizardDraft&)> create)
{
    auto window = new TaskWizardForm(std::move(create));
    if (window->Create(owner, gallery::Caption(L"新建任务").c_str(), WS_OVERLAPPEDWINDOW, 0)) {
        window->CenterWindow();
        window->ShowWindow();
    }
}
