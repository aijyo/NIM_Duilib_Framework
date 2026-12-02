#include "base/base.h"
#include "duilib/UIlib.h"
#include "ui_components/flash_player/flash_player.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using Player = nim_comp::FlashPlayer;

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void Pump(DWORD milliseconds) {
    const auto deadline = ::GetTickCount64() + milliseconds;
    do {
        MSG message;
        while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
        const auto now = ::GetTickCount64();
        if (now >= deadline) break;
        ::MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(deadline - now), QS_ALLINPUT);
    } while (true);
}

void AwaitState(Player& player, Player::State expected) {
    const auto deadline = ::GetTickCount64() + 70000;
    while (player.GetPlaybackState() == Player::State::Loading && ::GetTickCount64() < deadline)
        Pump(20);
    if (player.GetPlaybackState() != expected) {
        std::fprintf(stderr, "Expected state %d, got %d: %s\n", int(expected),
                     int(player.GetPlaybackState()), nbase::UTF16ToUTF8(player.GetError()).c_str());
        throw std::runtime_error("Unexpected playback state");
    }
}

class TestWindow : public ui::WindowImplBase {
public:
    explicit TestWindow(bool scroll) : scroll_(scroll) {}
    std::wstring GetWindowClassName() const override { return L"NimDuilibFlashSmoke"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        if (scroll_)
            return LR"(<Window size="600,300" shadowattached="false"><VListBox name="scroll" vscrollbar="true"><ListContainerElement height="240"><FlashPlayer name="player"/></ListContainerElement><ListContainerElement height="1200"/></VListBox></Window>)";
        return LR"(<Window size="600,300" shadowattached="false"><VBox><FlashPlayer name="player" soundbuttonposition="top-right" soundbuttonstyle="icon" soundbuttonsize="40" soundbuttonmargin="10" soundbuttonradius="5" soundbuttonbackground="#2040d0" soundbuttonforeground="#e1f500"/></VBox></Window>)";
    }
private:
    bool scroll_;
};

class Host {
public:
    explicit Host(bool scroll = false) {
        auto* window = new TestWindow(scroll);
        hwnd = window->Create(nullptr, L"Flash smoke", WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, false);
        Check(hwnd != nullptr, "Failed to create test window");
        ::SetWindowPos(hwnd, nullptr, ::GetSystemMetrics(SM_XVIRTUALSCREEN) - 650, 0, 600, 300,
                       SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::UpdateWindow(hwnd);
        player = dynamic_cast<Player*>(window->FindControl(L"player"));
        Check(player != nullptr, "XML did not create FlashPlayer");
    }
    ~Host() { ::DestroyWindow(hwnd); }
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    HWND hwnd = nullptr;
    Player* player = nullptr;
};

struct PixelRegion {
    LONG count = 0, xSum = 0, ySum = 0;
    RECT bounds{};
};

// PrintWindow captures the composited client even outside the virtual screen.
template<class Predicate>
PixelRegion FindPixels(HWND window, Predicate matches) {
    RECT bounds;
    ::GetClientRect(window, &bounds);
    const int width = bounds.right, height = bounds.bottom;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    HDC dc = ::CreateCompatibleDC(nullptr);
    DWORD* pixels = nullptr;
    HBITMAP dib = ::CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    HGDIOBJ previous = ::SelectObject(dc, dib);
    const bool captured = pixels && ::PrintWindow(window, dc, 2 /* PW_RENDERFULLCONTENT */);
    ::GdiFlush();
    PixelRegion region;
    region.bounds = {width, height, 0, 0};
    if (captured) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (matches(pixels[y * width + x] & 0xffffff)) {
                    ++region.count;
                    region.xSum += x;
                    region.ySum += y;
                    region.bounds.left = std::min(region.bounds.left, LONG(x));
                    region.bounds.top = std::min(region.bounds.top, LONG(y));
                    region.bounds.right = std::max(region.bounds.right, LONG(x + 1));
                    region.bounds.bottom = std::max(region.bounds.bottom, LONG(y + 1));
                }
            }
        }
    }
    ::SelectObject(dc, previous);
    ::DeleteObject(dib);
    ::DeleteDC(dc);
    return region;
}

POINT Marker(HWND window) {
    const auto pixels = FindPixels(window, [](DWORD pixel) {
        const int red = (pixel >> 16) & 255, green = (pixel >> 8) & 255, blue = pixel & 255;
        return red > 40 && red > green + 15 && green > blue + 10;
    });
    return pixels.count >= 40 ? POINT{pixels.xSum / pixels.count, pixels.ySum / pixels.count} : POINT{-1, -1};
}

RECT AwaitColor(HWND window, DWORD rgb, int minimum) {
    const auto deadline = ::GetTickCount64() + 6000;
    do {
        Pump(60);
        const auto region = FindPixels(window, [rgb](DWORD color) { return color == rgb; });
        if (region.count >= minimum) return region.bounds;
    } while (::GetTickCount64() < deadline);
    throw std::runtime_error("Configured sound button color was not rendered");
}

void CheckSoundButton(Host& host) {
    const auto original = host.player->GetSoundButtonOptions();
    Check(original.position == L"top-right" && original.style == L"icon" && original.size == 40 &&
          original.margin == 10 && original.radius == 5 && original.background == L"#2040d0" &&
          original.foreground == L"#e1f500", "Sound button XML settings were lost");
    RECT client{};
    ::GetClientRect(host.hwnd, &client);
    const auto first = AwaitColor(host.hwnd, 0x2040d0, 100);
    AwaitColor(host.hwnd, 0xe1f500, 1);
    const double scale = double(first.bottom - first.top) / original.size;
    Check(scale > 0 && abs(first.top - original.margin * scale) <= 2 &&
          abs(client.right - first.right - original.margin * scale) <= 2, "Expected top-right sound button");
    auto edited = original;
    edited.position = L"bottom-left";
    edited.style = L"text";
    edited.size = 52;
    edited.margin = 16;
    edited.radius = 3;
    edited.background = L"#b92d91";
    edited.foreground = L"#2cfff2";
    Check(host.player->SetSoundButtonOptions(edited), "Live sound button configuration was rejected");
    const auto next = AwaitColor(host.hwnd, 0xb92d91, 100);
    AwaitColor(host.hwnd, 0x2cfff2, 1);
    Check(abs(next.left - edited.margin * scale) <= 2 &&
          abs(client.bottom - next.bottom - edited.margin * scale) <= 2 &&
          abs(next.bottom - next.top - edited.size * scale) <= 2 &&
          next.right - next.left > next.bottom - next.top, "Live sound button bounds do not match the settings");
    Check(host.player->SetSoundButtonOptions(original), "Could not restore sound button configuration");
    AwaitColor(host.hwnd, 0x2040d0, 100);
    std::puts("PASS XML and live sound button position, size, style and colors");
}

POINT AwaitMarker(HWND window) {
    const auto deadline = ::GetTickCount64() + 10000;
    do {
        Pump(80);
        const POINT marker = Marker(window);
        if (marker.x >= 0) return marker;
    } while (::GetTickCount64() < deadline);
    throw std::runtime_error("Timed out waiting for the rendered lesson marker");
}

void CheckPausedAndResume(Host& host) {
    Pump(400);
    const POINT paused = AwaitMarker(host.hwnd);
    for (int i = 0; i < 3; ++i) {
        Pump(160);
        const POINT sample = Marker(host.hwnd);
        Check(sample.x == paused.x && sample.y == paused.y, "The lesson moved while paused");
    }
    host.player->Resume();
    const auto deadline = ::GetTickCount64() + 6000;
    while (::GetTickCount64() < deadline) {
        const POINT resumed = AwaitMarker(host.hwnd);
        if (abs(resumed.x - paused.x) + abs(resumed.y - paused.y) >= 8) return;
    }
    throw std::runtime_error("The lesson did not move after Resume");
}

void CheckScrollVisibility(const fs::path& lesson) {
    Host host(true);
    auto* window = host.player->GetWindow();
    window->GetRoot()->SetPos(ui::UiRect(0, 0, 600, 300));
    auto* scroll = dynamic_cast<ui::ScrollableBox*>(window->FindControl(L"scroll"));
    Check(scroll && scroll->GetScrollRange().cy >= 300, "Missing scroll range");
    Check(host.player->LoadFile(lesson.wstring()), "Scrollable lesson not accepted");
    AwaitState(*host.player, Player::State::Ready);
    HWND child = ::FindWindowExW(host.hwnd, nullptr, L"Static", nullptr);
    Check(child && ::IsWindowVisible(child), "Native player did not appear");
    scroll->SetScrollPosY(scroll->GetScrollRange().cy);
    ::SendMessageW(host.hwnd, WM_PAINT, 0, 0);
    Check(host.player->GetPosWithScrollOffset().bottom <= 0 && !::IsWindowVisible(child),
          "Native player still covers the window after scrolling out");
    scroll->SetScrollPosY(0);
    ::SendMessageW(host.hwnd, WM_PAINT, 0, 0);
    Check(::IsWindowVisible(child), "Native player did not return after scrolling in");
}

void Run(const fs::path& scratch) {
    const fs::path lesson = fs::path(nbase::win32::GetCurrentModuleDirectory()) /
        L"resources/themes/default/flash/lesson.swf";
    CheckScrollVisibility(lesson);
    std::puts("PASS native player scroll clipping and re-entry");
    const fs::path course = scratch / L"course #+%";
    const fs::path parent = course / L"parent #+.swf", bad = course / L"invalid.swf";
    fs::create_directories(course / L"assets");
    fs::copy_file(lesson, course / L"assets/lesson.swf");
    // A one-frame AVM1 movie: magenta stage, loadMovieNum("assets/lesson.swf", 1), stop().
    // Only the relative child draws the moving orange marker checked below.
    constexpr char loader[] =
        "FWS\x06\x45\0\0\0\x78\0\x05\xdc\0\0\x0b\xb8\0\0\x18\x01\0"
        "\x43\x02\xaa\0\xaa\x25\x03\x96\x1c\0\0" "assets/lesson.swf\0\0_level1\0"
        "\x9a\x01\0\x40\x07\0\x40\0\0\0";
    std::ofstream(parent, std::ios::binary).write(loader, sizeof(loader) - 1);
    // Synchronous signature checks accept this SWF. Ruffle must reject its compressed stream.
    constexpr char broken[] = "CWS\x06\xff\0\0\0invalid deflate stream";
    std::ofstream(bad, std::ios::binary).write(broken, sizeof(broken) - 1);
    {
        Host closing;
        Check(closing.player->LoadFile(lesson.wstring()), "Early-close request rejected");
        Check(closing.player->GetPlaybackState() == Player::State::Loading, "Expected in-flight creation");
    }
    Pump(450);
    Host host;
    Player& player = *host.player;
    Check(player.GetPlaybackState() == Player::State::Empty, "Expected an empty new player");
    Check(player.LoadFile(lesson.wstring()) && player.LoadFile(bad.wstring()), "Quick replacement rejected");
    AwaitState(player, Player::State::Error);
    Check(!player.GetError().empty(), "Async failure is missing its diagnostic");
    std::puts("PASS early close, quick replacement and async error");
    Check(player.LoadFile(lesson.wstring()), "Direct lesson rejected");
    player.Pause();  // A pause requested during creation must survive the ready notification.
    AwaitState(player, Player::State::Ready);
    CheckSoundButton(host);
    CheckPausedAndResume(host);
    std::puts("PASS direct lesson, early Pause and Resume");
    Check(player.LoadFile(bad.wstring()) && player.LoadFile(parent.wstring()), "Recovery request rejected");
    AwaitState(player, Player::State::Ready);
    Check(player.GetError().empty(), "Old error leaked into recovered state");
    AwaitMarker(host.hwnd);
    player.Pause();
    CheckPausedAndResume(host);
    Check(player.GetPlaybackState() == Player::State::Ready, "Old callback replaced the recovered movie");
    std::puts("PASS error recovery, relative SWF, Pause and Resume");
}
} // namespace

int wmain() {
    if (FAILED(::OleInitialize(nullptr))) return 1;
    const auto scratch = fs::temp_directory_path() / (L"nim-duilib-flash-smoke-" +
            std::to_wstring(::GetCurrentProcessId()) + L"-" + std::to_wstring(::GetTickCount64()));
    std::error_code ec;
    if (!fs::create_directory(scratch, ec)) {
        std::fputs("Failed to create a private test directory.\n", stderr);
        ::OleUninitialize();
        return 1;
    }
    // Keep the test's browser profile independent of any running user application.
    ::SetEnvironmentVariableW(L"WEBVIEW2_USER_DATA_FOLDER", (scratch / L"profile").c_str());
    ui::GlobalManager::Startup(nbase::win32::GetCurrentModuleDirectory() + L"resources\\",
                               Player::CreateControl, false);
    int result = 0;
    try {
        Run(scratch);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Flash smoke: %s\n", error.what());
        result = 1;
    }
    Pump(400);
    ui::GlobalManager::Shutdown();
    ::OleUninitialize();
    // WebView2 may retain its profile briefly after the last controller closes.
    for (int attempt = 0; attempt < 10; ++attempt) {
        fs::remove_all(scratch, ec);
        if (!ec) break;
        ::Sleep(100);
    }
    return result;
}
