#pragma once
#include <windows.h>
#include <functional>
#include <string>

struct TaskWizardDraft {
    std::wstring title;
    std::wstring hours;
    std::wstring status;

    static std::wstring ValidateTitle(const std::wstring& text);
    static std::wstring ValidateHours(const std::wstring& text);
};

void ShowTaskWizard(HWND owner, std::function<bool(const TaskWizardDraft&)> create);
