#include "lab_window.h"

#include <algorithm>
#include <objbase.h>
#include <shellapi.h>

namespace labui {

class UiThread final : public nbase::FrameworkThread {
 public:
  explicit UiThread(LaunchOptions options)
      : nbase::FrameworkThread("OwtLabUI"), options_(std::move(options)) {}

 private:
  void Init() override {
    nbase::ThreadManager::RegisterThread(0);
    const auto resources =
        nbase::win32::GetCurrentModuleDirectory() + L"resources\\";
    ui::GlobalManager::Startup(resources, ui::CreateControlCallback(), true);
    const auto auto_start = options_.start;
    const auto listen = options_.endpoint.role == lab::Role::Listen;
    auto* window = new LabWindow(std::move(options_));
    window->Create(nullptr, L"OWT P2P 媒体实验台", WS_OVERLAPPEDWINDOW, 0);
    window->CenterWindow();
    {
      RECT bounds{};
      MONITORINFO monitor{sizeof(monitor)};
      const auto hwnd = window->GetHWND();
      if (GetWindowRect(hwnd, &bounds) &&
          GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                          &monitor)) {
        const RECT work = monitor.rcWork;
        const int width =
            std::min(bounds.right - bounds.left, work.right - work.left);
        const int height =
            std::min(bounds.bottom - bounds.top, work.bottom - work.top);
        const int gap = auto_start ? (work.right - work.left >= 2 * width + 12
                                          ? width / 2 + 4
                                          : 32)
                                   : 0;
        const int centered = work.left + (work.right - work.left - width) / 2;
        const int x = std::clamp<int>(centered + (listen ? -gap : gap),
                                      work.left, work.right - width);
        const int y = work.top + (work.bottom - work.top - height) / 2;
        SetWindowPos(hwnd, nullptr, x, y, width, height,
                     SWP_NOZORDER | SWP_NOACTIVATE);
      }
    }
    window->ShowWindow(true);
  }
  void Cleanup() override {
    ui::GlobalManager::Shutdown();
    SetThreadWasQuitProperly(true);
    nbase::ThreadManager::UnregisterThread();
  }
  LaunchOptions options_;
};

}  // namespace labui

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  labui::LaunchOptions options;
  std::wstring error;
  if (!labui::ParseOptions(options, error)) {
    MessageBoxW(nullptr, error.c_str(), L"OWT P2P 启动参数", MB_ICONWARNING);
    return 2;
  }
  const auto ole = OleInitialize(nullptr);
  {
    labui::UiThread thread(std::move(options));
    thread.RunOnCurrentThreadWithLoop(nbase::MessageLoop::kUIMessageLoop);
  }
  if (SUCCEEDED(ole)) OleUninitialize();
  return 0;
}
