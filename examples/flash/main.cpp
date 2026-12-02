#include "base/base.h"
#include "duilib/UIlib.h"
#include "lesson_window.h"

namespace {

class LessonThread : public nbase::FrameworkThread
{
public:
    LessonThread() : FrameworkThread("FlashLessonUI") {}

private:
    void Init() override
    {
        nbase::ThreadManager::RegisterThread(0);
        const auto resources = nbase::win32::GetCurrentModuleDirectory() + L"resources\\";
        ui::GlobalManager::Startup(resources, ui::CreateControlCallback(), false);
        if (!ShowFlashLessonWindow(nullptr))
            ::PostQuitMessage(1);
    }

    void Cleanup() override
    {
        ui::GlobalManager::Shutdown();
        SetThreadWasQuitProperly(true);
        nbase::ThreadManager::UnregisterThread();
    }
};

}  // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
    if (FAILED(::OleInitialize(nullptr)))
        return 1;
    LessonThread().RunOnCurrentThreadWithLoop(nbase::MessageLoop::kUIMessageLoop);
    ::OleUninitialize();
    return 0;
}
