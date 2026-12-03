#include "ui_components/wizard/wizard.h"
#include "ui_components/presets/validation_field.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* description)
{
    if (!ok) {
        std::fprintf(stderr, "Wizard: %s\n", description);
        std::exit(1);
    }
}

class WizardWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWizardRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="400,300" shadowattached="false">
          <Class name="wiz_common" width="82"/><Class name="wiz_primary" width="97"/>
          <Wizard name="flow" nextbuttonclass="wiz_primary" buttonclass="wiz_common" finishtext="Create">
            <WizardPage title="Task"><ValidationField name="field" required="true" requiredmessage="Enter a title">
              <RichEdit name="title" multiline="false" height="32"/>
            </ValidationField></WizardPage>
            <WizardPage title="Status"><Button name="state" text="Pending"/></WizardPage>
            <WizardPage title="Confirm"><Label text="Ready"/></WizardPage>
          </Wizard></Window>)";
    }
};
}

void RunWizardTests()
{
    auto host = new WizardWindow;
    HWND hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create native host");
    auto flow = dynamic_cast<ui::Wizard*>(host->FindControl(L"flow"));
    auto title = dynamic_cast<ui::RichEdit*>(host->FindControl(L"title"));
    auto field = dynamic_cast<ui::ValidationField*>(host->FindControl(L"field"));
    Require(flow && title && field && flow->GetCount() == 3, "nested XML pages and editor lookup");
    auto* back = flow->GetBackButton();
    auto* next = flow->GetNextButton();
    int width = 97;
    ui::DpiManager::GetInstance()->ScaleInt(width);
    Require(!back->IsEnabled() && next->GetFixedWidth() == width, "initial navigation and XML class precedence");

    int changes = 0, attempts = 0, cancellations = 0;
    flow->AttachStepChange([&](ui::EventArgs*) { ++changes; return true; });
    flow->SetCancelCallback([&]() { ++cancellations; });
    flow->GetCancelButton()->Activate();
    Require(cancellations == 1 && flow->GetCurrentStep() == 0 && !flow->IsFinished(), "host handles cancellation");
    next->SetFocus();
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    Require(flow->GetCurrentStep() == 0 && !field->GetError().empty() && host->GetFocus() == title,
            "forward validation blocks navigation and focuses the invalid editor");
    title->SetText(L"Review");
    next->Activate();
    Require(flow->GetCurrentStep() == 1 && host->GetFocus() == host->FindControl(L"state"),
            "next step focuses first enabled field");
    back->SetFocus();
    host->SendMessage(WM_KEYDOWN, VK_SPACE);
    Require(flow->GetCurrentStep() == 0 && title->GetText() == L"Review", "back via keyboard preserves draft");
    bool allowed = false;
    flow->SetStepValidator([&](ui::WizardPage* page) { return page != flow->GetItemAt(1) || allowed; });
    Require(flow->Next() && !flow->Next() && flow->GetCurrentStep() == 1, "additional per-step validator");
    allowed = true;
    Require(flow->Next() && next->GetText() == L"Create" && changes == 4, "final action and change notifications");
    flow->SetFinishCallback([&] {
        Require(!flow->Next() && !flow->Back(), "reentrant submission blocked");
        return ++attempts == 2;
    });
    Require(!flow->Next() && !flow->IsFinished() && next->IsEnabled(), "rejected submission can be retried");
    Require(flow->Next() && flow->IsFinished() && !flow->Next() && attempts == 2 && !back->IsEnabled(),
            "accepted submission commits once");
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML wizard pages, native navigation, validation focus, retained drafts and one-time completion");
}
