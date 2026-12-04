#include "base/base.h"
#include "duilib/UIlib.h"
#include "ui_components/advanced_controls.h"
#include "ui_components/windows_manager/windows_manager.h"
#include "examples/virtualbox/provider.h"
#include <cstdio>

namespace {
class RegistryWindow : public nim_comp::WindowEx {
public:
    std::wstring GetWindowClassName() const override { return L"NimDuilibRegistryRegression"; }
    std::wstring GetWindowId() const override { return L"shared"; }
    std::wstring GetSkinFolder() override { return L"basic"; }
    std::wstring GetSkinFile() override { return L"basic.xml"; }
};

bool CheckWindowRegistry()
{
    auto manager = nim_comp::WindowsManager::GetInstance();
    auto* first = new RegistryWindow;
    HWND firstHandle = first->Create(nullptr, L"", WS_POPUP, 0, false);
    if (!firstHandle) return false;

    auto* second = new RegistryWindow;
    HWND secondHandle = second->Create(nullptr, L"", WS_POPUP, 0, false);
    if (!secondHandle) return false;

    const auto name = second->GetWindowClassName();
    const auto id = second->GetWindowId();
    ::DestroyWindow(firstHandle);
    bool keptSecond = manager->GetWindow(name, id) == second;
    ::DestroyWindow(secondHandle);
    return keptSecond && !manager->GetWindow(name, id);
}

bool CheckProvider()
{
    Provider model;
    int countChanges = 0, renames = 0, first = -1, last = -1;
    model.RegNotifys([&](int start, int end) {
        ++renames;
        first = start;
        last = end;
    }, [&]() { ++countChanges; });
    model.RemoveTask(0);
    model.SetTotal(2);
    model.RemoveTask(-1);
    model.RemoveTask(2);
    model.ChangeTaskName(-1, L"invalid");
    model.ChangeTaskName(2, L"invalid");
    model.ChangeTaskName(0, L"first");
    if (countChanges != 1 || model.GetElementtCount() != 2 ||
        renames != 1 || first != 0 || last != 0) return false;
    model.RemoveTask(1);
    model.RemoveTask(0);
    model.RemoveTask(0);
    return model.GetElementtCount() == 0 && countChanges == 3;
}
}

void RunAdvancedInputTests();
void RunMusicScoreTests();
void RunAdvancedWorkspaceTests();
void RunDataGridTests();
void RunAdvancedLayoutTests();
void RunPresetInputTests();
void RunPresetFeedbackTests();
void RunInteractiveControlTests();
void RunExtendedSearchTests();
void RunExtendedFlyoutRangeTests();
void RunExtendedPropertyTests();
void RunMotionTests();
void RunPagingTests();
void RunSplitButtonTests();
void RunWizardTests();
void RunNavigationDialogTests();
void RunToggleBreadcrumbTests();
void RunBadgeFontIconTests();
void RunTimePickerTests();
void RunAutoSuggestBoxTests();
void RunVirtualizingGridViewTests();
void RunRangeSliderTests();
void RunDialogServiceTests();
void RunDateTimePickerTests();
void RunColorPickerTests();
void RunTagTests();
void RunHotKeyBoxTests();
void RunPasswordBoxTests();
void RunMigrationFormTests();
void RunMigrationPrimitiveTests();
void RunMigrationViewTests();
void RunWpfAccessibilityTests();
void RunWpfBindingTests();
void RunWpfEventTests();
void RunWpfGridTests();
void RunWpfBasicTests();
void RunWpfEditorTests();
int RunComponentChecks(const std::wstring& resourcePath)
{
    if (FAILED(::OleInitialize(nullptr))) return 1;
    ui::GlobalManager::Startup(resourcePath, nim_comp::CreateAdvancedControl, false);
    RunMusicScoreTests();
    RunAdvancedLayoutTests();
    RunDataGridTests();
    RunAdvancedWorkspaceTests();
    RunAdvancedInputTests();
    RunPresetInputTests();
    RunPresetFeedbackTests();
    RunInteractiveControlTests();
    RunExtendedSearchTests();
    RunExtendedFlyoutRangeTests();
    RunExtendedPropertyTests();
    RunMotionTests();
    RunPagingTests();
    RunSplitButtonTests();
    RunWizardTests();
    RunNavigationDialogTests();
    RunToggleBreadcrumbTests();
    RunBadgeFontIconTests();
    RunTimePickerTests();
    RunAutoSuggestBoxTests();
    RunVirtualizingGridViewTests();
    RunRangeSliderTests();
    RunDialogServiceTests();
    RunDateTimePickerTests();
    RunColorPickerTests();
    RunTagTests();
    RunHotKeyBoxTests();
    RunPasswordBoxTests();
    RunMigrationFormTests();
    RunMigrationPrimitiveTests();
    RunMigrationViewTests();
    RunWpfAccessibilityTests();
    RunWpfBindingTests();
    RunWpfEventTests();
    RunWpfGridTests();
    RunWpfBasicTests();
    RunWpfEditorTests();
    bool registry = CheckWindowRegistry();
    ui::GlobalManager::Shutdown();
    ::OleUninitialize();
    bool provider = CheckProvider();
    if (!registry) std::fputs("Window registry regression failed.\n", stderr);
    if (!provider) std::fputs("Virtual tile provider regression failed.\n", stderr);
    return registry && provider ? 0 : 1;
}
