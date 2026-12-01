#include "duilib/UIlib.h"
#include <cstdio>

int RunCoreChecks(int argc, wchar_t** argv);
void RunControlChecks();
int RunComponentChecks(const std::wstring& resourcePath);

int wmain(int argc, wchar_t** argv)
{
    const auto resources = ui::GlobalManager::GetCurrentPath() + L"\\bin\\resources\\";
    if (GetFileAttributesW((resources + L"themes\\default\\basic\\basic.xml").c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::fputs("Run regressions.exe from the repository root.\n", stderr);
        return 1;
    }
    if (RunCoreChecks(argc, argv) != 0) return 1;
    RunControlChecks();
    return RunComponentChecks(resources);
}
