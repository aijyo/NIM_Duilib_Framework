#include "webview2.h"
#include <WebView2.h>
#include <wrl.h>
#include <shlwapi.h>
#include <filesystem>
#include <cwchar>

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "ole32.lib")

namespace nim_comp {
namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

// Use disk file URLs so relative images, stylesheets and links keep the document's base URL.
std::wstring ResolveSource(const std::wstring& value, ui::Window& window)
{
    if (_wcsnicmp(value.c_str(), L"https://", 8) == 0 || _wcsnicmp(value.c_str(), L"http://", 7) == 0)
        return value;
    fs::path file(value);
    if (file.is_relative())
        file = fs::path(ui::GlobalManager::GetResourcePath()) / window.GetWindowResourcePath() / file;
    std::error_code error;
    file = fs::absolute(file, error);
    if (error || !fs::is_regular_file(file, error)) return {};
    // The URL may require three escaped characters per UTF-8 byte.
    std::wstring url(16 + 12 * file.native().size(), L'\0');
    DWORD length = static_cast<DWORD>(url.size());
    if (FAILED(::UrlCreateFromPathW(file.c_str(), &url[0], &length, 0))) return {};
    url.resize(length);
    return url;
}
} // namespace

struct WebView2::Browser : std::enable_shared_from_this<Browser>, ui::IUIMessageFilter {
    explicit Browser(WebView2& owner) : owner(owner), lifetime(owner.GetWeakFlag()),
        window(owner.GetWindow()), window_lifetime(window->GetWeakFlag()) {}
    ~Browser() {
        if (!window_lifetime.expired()) window->RemoveMessageFilter(this);
        if (controller) controller->Close();
        if (::IsWindow(host)) ::DestroyWindow(host);
    }
    WebView2& owner;
    std::weak_ptr<nbase::WeakFlag> lifetime;
    ui::Window* window;
    std::weak_ptr<nbase::WeakFlag> window_lifetime;
    HWND host = nullptr;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    ComPtr<ICoreWebView2Controller2> colors;
    std::wstring background_name;
    uint64_t skin_version = 0;
    RECT host_bounds{}, web_bounds{};
    UINT64 navigation_id = 0;
    bool broken = false;
    bool has_document = false;
    bool rejected_source = false;

    // A host callback may replace or destroy the widget and run a nested UI message loop.
    static std::shared_ptr<Browser> Current(const std::weak_ptr<Browser>& weak) {
        auto session = weak.lock();
        return session && !session->lifetime.expired() && session->owner.browser_.get() == session.get()
            ? session : nullptr;
    }

    LRESULT MessageHandler(UINT message, WPARAM, LPARAM, BOOL& handled) override {
        handled = FALSE;
        if ((message != WM_PAINT && message != WM_MOVE) || !controller || !Current(weak_from_this())) return 0;
        // A scrolled-out element no longer receives Paint, but its child HWND still needs hiding.
        if (message == WM_PAINT) owner.SyncBounds();
        if (message == WM_MOVE) controller->NotifyParentWindowPositionChanged();
        return 0;
    }

    void Fail(const wchar_t* message) {
        broken = true;
        owner.Finish(message);
    }

    HRESULT Begin() {
        window->AddMessageFilter(this);
        host = ::CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
            0, 0, 0, 0, window->GetHWND(), nullptr, ::GetModuleHandleW(nullptr), nullptr);
        if (!host) return HRESULT_FROM_WIN32(::GetLastError());
        const fs::path application(nbase::win32::GetCurrentModulePathName());
        const fs::path profile = fs::path(nbase::win32::GetLocalAppDataDir()) / L"NimDuilib" /
            application.filename() / L"WebView2";
        auto weak = weak_from_this();
        return CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [weak](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
                    auto self = Current(weak);
                    if (!self) return S_OK;
                    if (FAILED(hr) || !env || FAILED(self->CreateController(env)))
                        self->Fail(L"无法启动 WebView2。请检查运行时和用户数据目录。");
                    return S_OK;
                }).Get());
    }

    HRESULT CreateController(ICoreWebView2Environment* env) {
        auto weak = weak_from_this();
        return env->CreateCoreWebView2Controller(host,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [weak](HRESULT hr, ICoreWebView2Controller* controller) -> HRESULT {
                    auto self = Current(weak);
                    if (!self) {
                        if (controller) controller->Close();
                        return S_OK;
                    }
                    self->controller = controller;
                    if (FAILED(hr) || !controller || FAILED(self->Configure()))
                        self->Fail(L"无法创建 WebView2 浏览器窗口。");
                    else
                        self->owner.OpenSource();
                    return S_OK;
                }).Get());
    }

    HRESULT Configure() {
        HRESULT hr = controller->get_CoreWebView2(&web);
        if (FAILED(hr)) return hr;
        controller.As(&colors);
        owner.ApplyOptions();
        auto weak = weak_from_this();
        EventRegistrationToken token{};
        hr = web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                auto self = Current(weak);
                if (self && !self->rejected_source) {
                    args->get_NavigationId(&self->navigation_id);
                    self->owner.error_.clear();
                    self->owner.state_ = State::Loading;
                }
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                auto self = Current(weak);
                UINT64 id = 0;
                if (!self || self->broken || self->rejected_source ||
                    FAILED(args->get_NavigationId(&id)) || id != self->navigation_id)
                    return S_OK;
                BOOL ok = FALSE;
                args->get_IsSuccess(&ok);
                self->has_document = ok != FALSE;
                self->owner.Finish(ok ? L"" : L"网页加载失败，请检查地址、文件或网络连接。");
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                auto self = Current(weak);
                if (self && SUCCEEDED(args->get_ProcessFailedKind(&kind)) &&
                    (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                     kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED))
                    self->Fail(L"浏览器进程已退出。请重新加载网页。");
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        return controller->add_MoveFocusRequested(Callback<ICoreWebView2MoveFocusRequestedEventHandler>(
            [weak](ICoreWebView2Controller*, ICoreWebView2MoveFocusRequestedEventArgs* args) -> HRESULT {
                auto self = Current(weak);
                COREWEBVIEW2_MOVE_FOCUS_REASON reason{};
                if (self && SUCCEEDED(args->get_Reason(&reason)) && reason != COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC) {
                    auto* window = self->owner.GetWindow();
                    auto lifetime = self->owner.GetWeakFlag();
                    window->SetFocus(&self->owner);
                    if (!lifetime.expired() && window->SetNextTabControl(reason == COREWEBVIEW2_MOVE_FOCUS_REASON_NEXT))
                        args->put_Handled(TRUE);
                }
                return S_OK;
            }).Get(), &token);
    }
};

WebView2::WebView2() : status_(new ui::Label) {
    status_->SetAttribute(L"width", L"stretch");
    status_->SetAttribute(L"height", L"stretch");
    status_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    status_->SetMouseEnabled(false);
    Add(status_);
    AttachSetFocus([this](ui::EventArgs*) {
        if (browser_ && browser_->controller && state_ == State::Ready)
            browser_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return true;
    });
}

WebView2::~WebView2() { browser_.reset(); }

ui::Control* WebView2::CreateControl(const std::wstring& name) {
    return name == L"WebView2" ? new WebView2 : nullptr;
}

void WebView2::Finish(const std::wstring& error) {
    error_ = error;
    state_ = error.empty() ? State::Ready : State::Error;
    status_->SetText(error);
    status_->SetVisible(!error.empty());
    SyncBounds();
    Invalidate();
    // Handlers may navigate again or destroy this control.
    const auto notify = completed_;
    if (notify) notify(error.empty());
}

bool WebView2::Navigate(const std::wstring& source) {
    if (source.empty()) return false;
    source_ = source;
    error_.clear();
    state_ = State::Loading;
    status_->SetText(L"正在加载网页…");
    status_->SetVisible(!browser_ || !browser_->has_document);
    return Start();
}

bool WebView2::Start() {
    if (!GetWindow() || !GetWindow()->GetHWND() || source_.empty()) return true;
    if (browser_ && browser_->broken) browser_.reset();
    if (browser_) return !browser_->web || OpenSource();
    if (::GetWindowLongPtrW(GetWindow()->GetHWND(), GWL_EXSTYLE) & WS_EX_LAYERED) {
        Finish(L"WebView2 需要普通窗口。创建窗口时请将 isLayeredWindow 设为 false。");
        return false;
    }
    browser_ = std::make_shared<Browser>(*this);
    if (FAILED(browser_->Begin())) {
        browser_->Fail(L"无法启动 WebView2。请安装 Microsoft Edge WebView2 Runtime，并使用 STA 界面线程。");
        return false;
    }
    return true;
}

bool WebView2::OpenSource() {
    const auto url = ResolveSource(source_, *GetWindow());
    browser_->navigation_id = 0;
    browser_->rejected_source = false;
    if (url.empty() || FAILED(browser_->web->Navigate(url.c_str()))) {
        browser_->rejected_source = true;
        browser_->web->Stop();
        Finish(L"无法打开网页。请检查网址或皮肤目录下的 HTML 文件。");
        return false;
    }
    return true;
}

bool WebView2::PostWebMessage(const std::wstring& message) {
    return state_ == State::Ready && browser_ && browser_->web &&
           SUCCEEDED(browser_->web->PostWebMessageAsString(message.c_str()));
}

bool WebView2::Reload() {
    // If a request never reached the browser, retry the original source. Otherwise reload
    // the current document, including an error reached by following an in-page link.
    if (state_ == State::Error && (!browser_ || browser_->broken || !browser_->navigation_id))
        return !source_.empty() && Navigate(source_);
    return browser_ && browser_->web && SUCCEEDED(browser_->web->Reload());
}

bool WebView2::CanGoBack() const {
    BOOL can = FALSE;
    return browser_ && browser_->web && SUCCEEDED(browser_->web->get_CanGoBack(&can)) && can;
}
bool WebView2::CanGoForward() const {
    BOOL can = FALSE;
    return browser_ && browser_->web && SUCCEEDED(browser_->web->get_CanGoForward(&can)) && can;
}
bool WebView2::GoBack() {
    if (!CanGoBack() || FAILED(browser_->web->GoBack())) return false;
    browser_->rejected_source = false;
    return true;
}
bool WebView2::GoForward() {
    if (!CanGoForward() || FAILED(browser_->web->GoForward())) return false;
    browser_->rejected_source = false;
    return true;
}

std::wstring WebView2::GetSource() const {
    LPWSTR text = nullptr;
    if (!browser_ || !browser_->web || FAILED(browser_->web->get_Source(&text))) return {};
    std::wstring result(text ? text : L"");
    ::CoTaskMemFree(text);
    return result;
}

void WebView2::ApplyOptions() {
    if (!browser_ || !browser_->web) return;
    browser_->controller->put_ZoomFactor(zoom_);
    SyncBackground();
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(browser_->web->get_Settings(&settings))) {
        settings->put_AreDefaultContextMenusEnabled(context_menu_);
        settings->put_AreDevToolsEnabled(dev_tools_);
    }
}

void WebView2::SyncBackground() {
    auto& browser = *browser_;
    if (!browser.colors) return;
    const uint64_t version = ui::GlobalManager::GetSkinVersion();
    if (browser.skin_version == version && browser.background_name == m_strBkColor) return;
    const DWORD rgb = m_strBkColor.empty() ? 0xFFFFFF : ui::GlobalManager::GetTextColor(m_strBkColor);
    if (SUCCEEDED(browser.colors->put_DefaultBackgroundColor({255, BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb)}))) {
        browser.skin_version = version;
        browser.background_name = m_strBkColor;
    }
}

void WebView2::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"src") Navigate(value);
    else if (name == L"statusclass") {
        status_class_ = value;
        if (status_->GetWindow() && !value.empty()) status_->SetClass(value);
    } else if (name == L"contextmenu" || name == L"devtools") {
        if (name == L"contextmenu") context_menu_ = value == L"true";
        else dev_tools_ = value == L"true";
        ApplyOptions();
    } else if (name == L"zoom") {
        wchar_t* end = nullptr;
        const double zoom = std::wcstod(value.c_str(), &end);
        if (end != value.c_str() && *end == L'\0' && zoom >= 0.25 && zoom <= 5.) {
            zoom_ = zoom;
            ApplyOptions();
        }
    } else {
        Box::SetAttribute(name, value);
        if (name == L"bkcolor" && browser_) SyncBackground();
    }
}

void WebView2::Init() {
    Box::Init();
    if (!status_class_.empty()) status_->SetClass(status_class_);
    if (state_ == State::Loading && !browser_) Start();
}

void WebView2::SetWindow(ui::Window* window, ui::Box* parent, bool init) {
    if (window != GetWindow()) {
        browser_.reset();
        if (!source_.empty()) state_ = State::Loading;
    }
    Box::SetWindow(window, parent, init);
}

void WebView2::SyncBounds() {
    if (!browser_ || !browser_->controller) return;
    SyncBackground();
    auto& browser = *browser_;
    RECT full = GetPosWithScrollOffset();
    const auto padding = GetLayout()->GetPadding();
    full.left += padding.left;
    full.top += padding.top;
    full.right -= padding.right;
    full.bottom -= padding.bottom;
    RECT clip = full;
    ui::Control* child = this;
    for (auto* parent = GetParent(); parent && !::IsRectEmpty(&clip); child = parent, parent = parent->GetParent()) {
        RECT area = parent->GetPosWithScrollOffset();
        if (auto* scroll = dynamic_cast<ui::ScrollableBox*>(parent); scroll && !child->IsFloat()) {
            const auto inset = scroll->GetLayout()->GetPadding();
            area.left += inset.left;
            area.top += inset.top;
            area.right -= inset.right;
            area.bottom -= inset.bottom;
        }
        ::IntersectRect(&clip, &clip, &area);
    }
    const bool visible = IsVisible() && browser.has_document && state_ != State::Error && !::IsRectEmpty(&clip);
    if (visible) {
        if (!::EqualRect(&clip, &browser.host_bounds)) {
            ::SetWindowPos(browser.host, nullptr, clip.left, clip.top, clip.right - clip.left,
                clip.bottom - clip.top, SWP_NOZORDER | SWP_NOACTIVATE);
            browser.host_bounds = clip;
            browser.controller->NotifyParentWindowPositionChanged();
        }
        ::OffsetRect(&full, -clip.left, -clip.top);
        if (!::EqualRect(&full, &browser.web_bounds)) {
            browser.controller->put_Bounds(full);
            browser.web_bounds = full;
        }
    }
    const bool was_visible = (::GetWindowLongPtrW(browser.host, GWL_STYLE) & WS_VISIBLE) != 0;
    if (visible != was_visible) {
        browser.controller->put_IsVisible(visible);
        ::ShowWindow(browser.host, visible ? SW_SHOWNA : SW_HIDE);
    }
    if ((::IsWindowEnabled(browser.host) != FALSE) != IsEnabled()) ::EnableWindow(browser.host, IsEnabled());
}

UINT WebView2::GetControlFlags() const { return state_ == State::Ready ? Control::GetControlFlags() : Box::GetControlFlags(); }
void WebView2::SetPos(ui::UiRect rect) { Box::SetPos(rect); SyncBounds(); }
void WebView2::Paint(ui::IRenderContext* render, const ui::UiRect& rect) { SyncBounds(); Box::Paint(render, rect); }
void WebView2::SetVisible_(bool visible) { Box::SetVisible_(visible); SyncBounds(); }
void WebView2::SetInternVisible(bool visible) { Box::SetInternVisible(visible); SyncBounds(); }
void WebView2::SetEnabled(bool enabled) { Box::SetEnabled(enabled); SyncBounds(); }

} // namespace nim_comp
