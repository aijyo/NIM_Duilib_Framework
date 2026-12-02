#include "base/base.h"
#include "duilib/UIlib.h"
#undef min
#undef max
#include "ui_components/ui_cef_control.h"
#include "ui_components/public_define.h"
#include <cstdio>
#include <filesystem>
#include <shellapi.h>
#include <shlwapi.h>

namespace {
constexpr wchar_t kPageUrl[] = L"http://127.0.0.1:49205/nim-smoke/page.html";
constexpr int kTimeout = 80;

struct SmokeRun {
    bool native = false;
    bool earlyClose = false;
    std::string html;
    int result = 1;

    void Fail(const char* reason) {
        std::fprintf(stderr, "CEF smoke (%s): %s\n", native ? "native" : "OSR", reason);
        result = 1;
    }
};

// Submit a burst before the application loop can consume any paint callbacks.
class PaintProbe : public nim_comp::CefControl {
public:
    void OnPaint(CefRefPtr<CefBrowser>, CefRenderHandler::PaintElementType type,
        const CefRenderHandler::RectList& dirty, const std::string* bytes, int width, int height) override {
        auto& frame = type == PET_VIEW ? view : popup;
        ++frame.count;
        frame.pixels = *bytes;
        frame.damage = dirty;
        frame.width = width;
        frame.height = height;
    }

    struct Frame {
        int count = 0;
        int width = 0;
        int height = 0;
        std::string pixels;
        CefRenderHandler::RectList damage;
    };
    Frame view, popup;
};

void CheckPaintQueue(CefRefPtr<CefBrowser> browser, std::function<void(bool)> complete) {
    auto probe = std::make_shared<PaintProbe>();
    CefRefPtr<nim_comp::BrowserHandler> handler(new nim_comp::BrowserHandler);
    handler->SetHandlerDelegate(probe.get());
    std::string view(6 * 4 * 4, 'v');
    std::string popup(2 * 3 * 4, 'p');
    handler->OnPaint(browser, PET_VIEW, {CefRect(1, 1, 1, 1)}, view.data(), 6, 4);
    handler->OnPaint(browser, PET_POPUP, {}, popup.data(), 2, 3);
    for (int i = 0; i < 100; ++i) {
        view[(2 * 6 + 4) * 4] = static_cast<char>(i);
        handler->OnPaint(browser, PET_VIEW, {CefRect(4, 2, 1, 1)}, view.data(), 6, 4);
    }
    // Same byte count, different geometry: both storage and the accumulated damage must reset.
    popup.assign(3 * 2 * 4, 'r');
    handler->OnPaint(browser, PET_POPUP, {CefRect(0, 0, 1, 1)}, popup.data(), 3, 2);
    nbase::ThreadManager::PostTask(nim_comp::kThreadUI, [handler, probe, browser, view, popup, complete]() {
        const bool ok = probe->view.count == 1 && probe->view.pixels == view &&
            probe->view.damage == CefRenderHandler::RectList(1, CefRect(1, 1, 4, 2)) &&
            probe->popup.count == 1 && probe->popup.pixels == popup &&
            probe->popup.width == 3 && probe->popup.height == 2 &&
            probe->popup.damage == CefRenderHandler::RectList(1, CefRect(0, 0, 3, 2));
        handler->OnPaint(browser, PET_VIEW, {}, view.data(), 6, 4);
        handler->SetHandlerDelegate(nullptr);
        nbase::ThreadManager::PostTask(nim_comp::kThreadUI, [probe, ok, complete]() {
            complete(ok && probe->view.count == 1);
        });
    });
}

class SmokeWindow : public ui::WindowImplBase {
public:
    explicit SmokeWindow(SmokeRun& run) : run_(run) {}
    std::wstring GetWindowClassName() const override { return L"NimDuilibCefSmoke"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window size=\"320,180\" shadowattached=\"false\"><VBox><CefControl name=\"page\"/></VBox></Window>";
    }
    ui::Control* CreateControl(const std::wstring& name) override {
        if (name != L"CefControl") return nullptr;
        if (run_.native) return new nim_comp::CefNativeControl;
        return new nim_comp::CefControl;
    }

    void InitWindow() override {
        page_ = dynamic_cast<nim_comp::CefControlBase*>(FindControl(L"page"));
        if (!page_) {
            Finish("XML did not instantiate a CEF control");
            return;
        }
        if (run_.earlyClose) {
            // Browser creation was accepted but its UI-thread completion task cannot run
            // while this callback is on the stack. Destroy the control in that interval.
            auto parent = page_->GetParent();
            parent->SetDelayedDestroy(false);
            bool pending = nim_comp::CefManager::GetInstance()->GetBrowserCount() == 1;
            bool removed = parent->Remove(page_);
            std::fprintf(stderr, "early close: tracked=%d, removed=%d\n", pending, removed);
            page_ = nullptr;
            Finish(pending && removed ? nullptr : "browser creation was not tracked before removal");
            return;
        }
        page_->AttachAfterCreated(ToWeakCallback([this](CefRefPtr<CefBrowser> browser) {
            browser_ = browser;
            if (browser_->GetHost()->IsWindowRenderingDisabled() == run_.native)
                Finish("CEF rendering mode differs from the requested control");
            if (!run_.native) {
                CheckPaintQueue(browser, ToWeakCallback([this](bool ok) {
                    paintQueueVerified_ = ok;
                    if (!ok) Finish("offscreen paint coalescing, resize, or teardown failed");
                }));
            }
        }));
        page_->AttachLoadEnd(ToWeakCallback([this](int status) {
            const auto url = page_->GetURL();
            std::fprintf(stderr, "load end: %d %s\n", status, url.ToString().c_str());
            if (closing_ || url.ToWString() != kPageUrl) return;
            if (status != 200) { Finish("local HTML response was not HTTP 200"); return; }
            loaded_ = true;
        }));
        page_->AttachTitleChange(ToWeakCallback([this](const std::wstring& title) {
            std::fprintf(stderr, "page title: %s\n", nbase::UTF16ToUTF8(title).c_str());
            if (title == L"Smoke fixture ready") finalTitle_ = true;
            if (title == L"Replacement ready" && phase_ == Phase::Replacing) BeginFileNavigation();
            if (title == L"File image ready" && phase_ == Phase::FileImage) {
                phase_ = Phase::FileFragment;
                page_->LoadString(LR"(<script>document.title = location.hash === '#second' &&
                    document.baseURI === location.href ? 'File fragment ready' : 'Invalid file URL';</script>)",
                    fileUrl_ + L"#second");
            }
            if (title == L"File fragment ready" && phase_ == Phase::FileFragment) Finish(nullptr);
            if (title == L"Invalid file URL" || title == L"Image failed") Finish("file base or relative image failed");
        }));
        page_->AttachLoadError(ToWeakCallback([this](CefLoadHandler::ErrorCode error, const CefString&, const CefString& url) {
            if (!closing_ && error != ERR_ABORTED && url.ToWString() == kPageUrl) Finish("failed to load the in-memory page");
        }));
        page_->AttachBeforeCLose(ToWeakCallback([this](CefRefPtr<CefBrowser>) {
            if (!closing_ || nim_comp::CefManager::GetInstance()->GetBrowserCount() != 0)
                run_.Fail("browser closed unexpectedly or browser count did not drain");
            browser_ = nullptr;
            closed_ = true;
            ::PostMessage(GetHWND(), WM_CLOSE, 0, 0);
        }));
        page_->LoadString(L"<title>Superseded</title>", kPageUrl);
        page_->LoadString(run_.html, kPageUrl);
        Poll();
    }

    LRESULT OnClose(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled) override {
        // Alloy windowed rendering asks the top-level owner to destroy its HWND
        // before OnBeforeClose. Forward that WM_CLOSE when close is in progress.
        if (browser_ && !closing_) {
            Finish("host window closed during the test");
            handled = TRUE;
            return 0;
        }
        return ui::WindowImplBase::OnClose(msg, wParam, lParam, handled);
    }
    void OnFinalMessage(HWND hwnd) override {
        if (!closing_ || (!run_.native && !run_.earlyClose && !closed_))
            run_.Fail("host destroyed before the OSR browser closed");
        auto manager = nim_comp::CefManager::GetInstance();
        std::fprintf(stderr, "host destroyed, %d browser(s) or pending creation(s)\n", manager->GetBrowserCount());
        manager->PostQuitMessage(0);
        ui::WindowImplBase::OnFinalMessage(hwnd);
    }

private:
    enum class Phase { Initial, Replacing, FileImage, FileFragment };

    void BeginFileNavigation() {
        // No file backs this document. The adjacent theme image must still load from disk.
        phase_ = Phase::FileImage;
        std::wstring path = nbase::win32::GetCurrentModuleDirectory() + L"inline smoke page.html";
        DWORD size = static_cast<DWORD>(path.size() * 3 + 16);
        std::vector<wchar_t> url(size);
        if (FAILED(::UrlCreateFromPathW(path.c_str(), url.data(), &size, 0))) {
            Finish("could not convert the local fixture path to a file URL");
            return;
        }
        fileUrl_ = url.data();
        page_->LoadString(LR"(<img src="resources/themes/default/virtualbox/icon.png"
            onerror="document.title='Image failed'"
            onload="document.title = location.protocol === 'file:' && location.hash === '#first' &&
                this.naturalWidth > 0 ? 'File image ready' : 'Invalid file URL'">)", fileUrl_ + L"#first");
    }

    void BeginRoundTrip() {
        bool registered = page_->RegisterCppFunc(L"increment", ToWeakCallback(
            [this](const std::string& arg, nim_comp::ReportResultFunction reply) {
                const bool valid = arg == R"({"value":41})";
                reply(!valid, R"({"value":42})");
                if (!valid) Finish("JS passed an unexpected argument to C++");
            }));
        registered = registered && page_->RegisterCppFunc(L"confirmReply", ToWeakCallback(
            [this](const std::string& arg, nim_comp::ReportResultFunction reply) {
                jsConfirmed_ = arg == R"({"ok":true})";
                reply(false, "{}");
                if (!jsConfirmed_) Finish("JS received an incorrect success or error reply from C++");
            }));
        if (!registered) { Finish("failed to register C++ functions"); return; }
        if (!page_->CallJSFunction(L"unregisteredJsFunction", L"{}", ToWeakCallback([this](const std::string& value) {
            missingJsConfirmed_ = value == "null";
            if (!missingJsConfirmed_) Finish("an unregistered JS function did not return JSON null");
        }))) { Finish("failed to dispatch the unregistered JS call"); return; }
        if (!page_->CallJSFunction(L"inspectPage", LR"({"seed":41})", ToWeakCallback([this](const std::string& value) {
            pageConfirmed_ = value == R"({"ok":true})";
            if (!pageConfirmed_) Finish("JS returned an incorrect page, base URL, or CSS result");
        }))) Finish("failed to dispatch the C++ call to JS");
    }

    bool HasRendered() {
        const auto rect = page_->GetPos();
        if (rect.GetWidth() < 2 || rect.GetHeight() < 2) return false;
        if (run_.native) {
            HWND child = page_->GetCefHandle();
            RECT client = {};
            return ::IsChild(GetHWND(), child) && ::GetClientRect(child, &client) &&
                client.right > 0 && client.bottom > 0;
        }
        // Paint through the public Duilib control; check pixels delivered by CEF.
        auto target = ui::GlobalManager::CreateRenderContext();
        target->Resize(rect.right, rect.bottom);
        page_->Paint(target.get(), rect);
        return ::GetPixel(target->GetDC(), rect.left + rect.GetWidth()/2, rect.top + rect.GetHeight()/2) == RGB(33,146,83);
    }

    void Poll() {
        if (closing_) return;
        if (!started_ && loaded_ && finalTitle_) {
            started_ = true;
            BeginRoundTrip();
        }
        if (phase_ == Phase::Initial && pageConfirmed_ && jsConfirmed_ && missingJsConfirmed_ &&
            (run_.native || paintQueueVerified_) && HasRendered()) {
            // Also exercise repeated loads once the first document has committed.
            phase_ = Phase::Replacing;
            page_->LoadString(L"<title>Intermediate</title>", kPageUrl);
            page_->LoadString(L"<title>Replacement ready</title>", kPageUrl);
        }
        if (GetTickCount() - start_ > 45000) {
            std::fprintf(stderr, "load=%d, final_title=%d, cpp_to_js=%d, js_to_cpp=%d, missing_js=%d, navigation_phase=%d\n",
                loaded_, finalTitle_, pageConfirmed_, jsConfirmed_, missingJsConfirmed_, static_cast<int>(phase_));
            Finish("timed out waiting for page load, bridge replies, or rendering");
            return;
        }
        nbase::ThreadManager::PostDelayedTask(ToWeakCallback([this] { Poll(); }), nbase::TimeDelta::FromMilliseconds(75));
    }

    void Finish(const char* error) {
        if (closing_) return;
        closing_ = true;
        if (error) run_.Fail(error);
        else run_.result = 0;
        if (browser_) browser_->GetHost()->CloseBrowser(true);
        else ::PostMessage(GetHWND(), WM_CLOSE, 0, 0);
    }

    SmokeRun& run_;
    nim_comp::CefControlBase* page_ = nullptr;
    CefRefPtr<CefBrowser> browser_;
    DWORD start_ = GetTickCount();
    bool loaded_ = false;
    bool finalTitle_ = false;
    bool started_ = false;
    bool pageConfirmed_ = false;
    bool paintQueueVerified_ = false;
    bool jsConfirmed_ = false;
    bool missingJsConfirmed_ = false;
    Phase phase_ = Phase::Initial;
    std::wstring fileUrl_;
    bool closing_ = false;
    bool closed_ = false;
};

class SmokeThread : public nbase::FrameworkThread {
public:
    explicit SmokeThread(SmokeRun& run) : FrameworkThread("CefSmokeUI"), run_(run) {}
private:
    void Init() override {
        nbase::ThreadManager::RegisterThread(nim_comp::kThreadUI);
        ui::GlobalManager::Startup(nbase::win32::GetCurrentModuleDirectory() + L"resources\\", {}, false);
        auto window = new SmokeWindow(run_);
        if (!window->Create(nullptr, L"CEF smoke", WS_POPUP, 0, !run_.native)) {
            run_.Fail("could not create the host window");
            ::PostQuitMessage(1);
            return;
        }
        window->ShowWindow(true, false);
    }
    void Cleanup() override {
        if (!ui::GlobalManager::OpenResZip(MAKEINTRESOURCE(101), RT_RCDATA, ""))
            run_.Fail("resource 101 missing from the bootstrap client DLL");
        ui::GlobalManager::Shutdown();
        SetThreadWasQuitProperly(true);
        nbase::ThreadManager::UnregisterThread();
    }
    SmokeRun& run_;
};

// Also bound startup and CefShutdown, which run outside the Duilib message loop.
VOID CALLBACK Watchdog(PVOID, BOOLEAN) {
    std::fputs("CEF smoke timed out during startup, browser close, or shutdown\n", stderr);
    ::TerminateProcess(::GetCurrentProcess(), kTimeout);
}
}

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    SmokeRun run;
    int argc = 0;
    auto args = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (!args) return 2;
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(args[i]) == L"--native") run.native = true;
        if (std::wstring(args[i]) == L"--early-close") run.earlyClose = true;
    }
    ::LocalFree(args);
    const std::wstring module = nbase::win32::GetCurrentModuleDirectory();
    if (!nbase::ReadFileToString(module + L"smoke.html", run.html) || run.html.empty()) {
        run.Fail("smoke.html is missing beside the executable"); return 2;
    }
    if (FAILED(::OleInitialize(nullptr))) return 2;

    HANDLE watchdog = nullptr;
    if (!::CreateTimerQueueTimer(&watchdog, nullptr, Watchdog, nullptr, 65000, 0, WT_EXECUTEONLYONCE)) {
        ::OleUninitialize(); return 2;
    }
    // Isolate the two CTest modes from each other's Chromium profile.
    auto profile = std::filesystem::path(module) / (run.native ? L"cef-smoke-native" : L"cef-smoke-osr");
    std::error_code ec;
    std::filesystem::create_directories(profile, ec);
    CefSettings settings;
    auto manager = nim_comp::CefManager::GetInstance();
    if (ec || !manager->Initialize(profile.wstring() + L"\\", settings, !run.native)) {
        run.Fail("CEF initialization failed");
    } else {
        SmokeThread thread(run);
        thread.RunOnCurrentThreadWithLoop(nbase::MessageLoop::kUIMessageLoop);
        if (manager->GetBrowserCount() != 0) run.Fail("browser count did not reach zero before shutdown");
        std::fputs("UI loop exited; shutting down CEF\n", stderr);
        manager->UnInitialize();
    }
    ::DeleteTimerQueueTimer(nullptr, watchdog, INVALID_HANDLE_VALUE);
    ::OleUninitialize();
    return run.result;
}
