#include "ui_components/stdafx.h"
#include "cef_control/app/client_app.h"
#include "cef_control/manager/cef_manager.h"
#include "include/cef_sandbox_win.h"

CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE instance, LPWSTR command_line,
                                    int show, void* sandbox_info,
                                    cef_version_info_t* version) {
    if (!sandbox_info || !version || version->chrome_version_major != CHROME_VERSION_MAJOR)
        return EXIT_FAILURE;

    CefMainArgs args(instance);
    const int child_result = CefExecuteProcess(args, new nim_comp::ClientApp, sandbox_info);
    if (child_result >= 0)
        return child_result;

    nim_comp::CefManager::GetInstance()->SetSandboxInfo(sandbox_info);
    return wWinMain(ui::GlobalManager::GetResourceModule(), nullptr, command_line, show);
}
