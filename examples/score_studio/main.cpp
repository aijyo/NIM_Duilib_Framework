#include "studio_window.h"
#include "ui_components/advanced_controls.h"
#include "base/win32/path_util.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
    if (FAILED(::OleInitialize(nullptr))) return 1;
    ui::GlobalManager::Startup(nbase::win32::GetCurrentModuleDirectory() + L"resources\\", nim_comp::CreateAdvancedControl, false);
    auto window = score_studio::CreateScoreStudio();
    int result = 1;
    if (window->Create(nullptr, L"简线合一", WS_OVERLAPPEDWINDOW, 0, false)) {
        window->CenterWindow();
        window->ShowWindow();
        MSG msg = {};
        while (::GetMessage(&msg, nullptr, 0, 0) > 0) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
        }
        result = static_cast<int>(msg.wParam);
    }
    ui::GlobalManager::Shutdown();
    ::OleUninitialize();
    return result;
}
