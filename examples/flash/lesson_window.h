#pragma once

#include <windows.h>

namespace ui { class WindowImplBase; }

ui::WindowImplBase* CreateFlashLessonPage();

// A null owner makes this the main window of the standalone sample.
HWND ShowFlashLessonWindow(HWND owner);
