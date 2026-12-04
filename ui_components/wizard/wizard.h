#pragma once
#include "duilib/UIlib.h"

namespace ui {

class Wizard;

class WizardPage : public VBox {
public:
    void SetTitle(const std::wstring& title);
    const std::wstring& GetTitle() const { return title_; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    friend class Wizard;
    Wizard* owner_ = nullptr;
    std::wstring title_;
};

class Wizard : public VBox {
public:
    Wizard();
    Wizard(const Wizard&) = delete;
    ~Wizard() override;
    // Zero-based. Returns -1 for a wizard without pages.
    int GetCurrentStep() const { return GetItemIndex(current_); }
    bool IsFinished() const { return finished_; }
    bool Next();
    bool Back();
    void SetStepValidator(std::function<bool(WizardPage*)> validator) { validator_ = std::move(validator); }
    // Return false to leave the last step open for another submission.
    void SetFinishCallback(std::function<bool()> finish) { finish_ = std::move(finish); }
    void SetCancelCallback(std::function<void()> cancel);
    void AttachStepChange(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }
    Button* GetBackButton() const { return back_; }
    AttentionButton* GetNextButton() const { return next_; }
    Button* GetCancelButton() const { return cancel_; }

    bool Add(Control* child) override { return AddAt(child, GetCount()); }
    bool AddAt(Control* child, std::size_t index) override;
    bool Remove(Control* child) override { return RemoveAt(GetItemIndex(child)); }
    bool RemoveAt(std::size_t index) override;
    void RemoveAll() override;
    int GetCount() const override { return pages_->GetCount(); }
    WizardPage* GetItemAt(std::size_t index) const override;
    int GetItemIndex(Control* child) const override { return pages_->GetItemIndex(child); }
    bool SetItemIndex(Control* child, std::size_t index) override;
    bool IsAutoDestroy() const override { return pages_->IsAutoDestroy(); }
    void SetAutoDestroy(bool enabled) override { pages_->SetAutoDestroy(enabled); }
    bool IsDelayedDestroy() const override { return pages_->IsDelayedDestroy(); }
    void SetDelayedDestroy(bool enabled) override { pages_->SetDelayedDestroy(enabled); }
    void SetEnabled(bool enabled) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    friend class WizardPage;
    void Refresh();
    void ShowStep(WizardPage* page);
    void ReleasePage(WizardPage* page);
    void ApplyButtonClasses();
    HBox* header_;
    Box* pages_;
    HBox* footer_;
    Button *cancel_, *back_;
    AttentionButton* next_;
    WizardPage* current_ = nullptr;
    bool arrow_steps_ = false;
    bool busy_ = false;
    bool finished_ = false;
    std::wstring next_text_, finish_text_, step_class_, button_class_, back_class_, next_class_, cancel_class_;
    std::function<bool(WizardPage*)> validator_;
    std::function<bool()> finish_;
    std::function<void()> on_cancel_;
};

} // namespace ui
