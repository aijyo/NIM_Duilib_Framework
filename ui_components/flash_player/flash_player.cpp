#include "flash_player.h"
#include "player_page.h"

#include <WebView2.h>
#include <wrl.h>
#include <shlwapi.h>
#include <cwchar>
#include <filesystem>
#include <fstream>

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "ole32.lib")

namespace nim_comp {
namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
constexpr wchar_t kPlayerOrigin[] = L"https://player.nim-flash.invalid/";
fs::path AppDirectory() { return nbase::win32::GetCurrentModuleDirectory(); }

struct WebString {
    LPWSTR data = nullptr;
    ~WebString() { ::CoTaskMemFree(data); }
    std::wstring text() const { return data ? data : L""; }
};

// Give different course folders separate browser caches, even for identically named movies.
std::wstring CourseKey(const std::wstring& directory)
{
    uint64_t hash = 14695981039346656037ULL;
    for (wchar_t c : directory) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    wchar_t result[17] = {};
    swprintf_s(result, L"%016llx", static_cast<unsigned long long>(hash));
    return result;
}

std::wstring EncodeUrlComponent(const std::wstring& value)
{
    const wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring encoded;
    for (unsigned char c : nbase::UTF16ToUTF8(value)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += wchar_t(c);
        } else {
            encoded += L'%';
            encoded += digits[c >> 4];
            encoded += digits[c & 15];
        }
    }
    return encoded;
}

bool IsHexColor(const std::wstring& color)
{
    if ((color.size() != 4 && color.size() != 7) || color.front() != L'#') return false;
    return color.find_first_not_of(L"0123456789abcdefABCDEF", 1) == std::wstring::npos;
}

int ReadButtonDimension(const std::wstring& value)
{
    if (value.empty() || value.find_first_not_of(L"0123456789") != std::wstring::npos) return -1;
    const long n = std::wcstol(value.c_str(), nullptr, 10);
    return n <= 256 ? static_cast<int>(n) : -1;
}
} // namespace

// Every file request owns a controller and its callbacks. Replacing a request invalidates
// callbacks before they can display an old course or change the new request's state.
struct FlashPlayer::Browser : std::enable_shared_from_this<Browser>, ui::IUIMessageFilter {
    explicit Browser(FlashPlayer& owner) : owner(owner), lifetime(owner.GetWeakFlag()),
        window(owner.GetWindow()), window_lifetime(window->GetWeakFlag()) {}
    ~Browser() {
        if (!window_lifetime.expired()) window->RemoveMessageFilter(this);
        if (controller) controller->Close();
        if (host && ::IsWindow(host)) ::DestroyWindow(host);
    }
    FlashPlayer& owner;
    std::weak_ptr<nbase::WeakFlag> lifetime;
    ui::Window* window;
    std::weak_ptr<nbase::WeakFlag> window_lifetime;
    HWND host = nullptr;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    std::wstring courseHost, page;
    RECT hostBounds{}, webBounds{};

    LRESULT MessageHandler(UINT message, WPARAM, LPARAM, BOOL& handled) override {
        handled = FALSE;
        if (message == WM_PAINT && controller && !lifetime.expired() && owner.browser_.get() == this)
            owner.SyncBounds();
        return 0;
    }

    HRESULT Begin() {
        // An offscreen control receives no Paint after its ancestor scrolls.
        window->AddMessageFilter(this);
        HWND parent = window->GetHWND();
        host = ::CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                  0, 0, 0, 0, parent, nullptr, ::GetModuleHandle(nullptr), nullptr);
        if (!host) return HRESULT_FROM_WIN32(::GetLastError());
        const auto profile = fs::path(nbase::win32::GetLocalAppDataDir()) / L"NimDuilib-FlashPlayer";
        auto weak = weak_from_this();
        return CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [weak](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                auto self = weak.lock();
                if (!self) return S_OK;
                if (SUCCEEDED(result) && env) result = self->CreateController(env);
                if (FAILED(result) || !env) self->owner.ShowError(L"无法启动 WebView2，请检查运行时及用户数据目录。");
                return S_OK;
            }).Get());
    }

    HRESULT CreateController(ICoreWebView2Environment* env) {
        environment = env;
        auto weak = weak_from_this();
        return env->CreateCoreWebView2Controller(host,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [weak](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                auto self = weak.lock();
                if (!self) {
                    if (controller) controller->Close();
                    return S_OK;
                }
                if (SUCCEEDED(result) && controller) {
                    self->controller = controller;
                    result = self->Configure();
                }
                if (FAILED(result) || !controller) self->owner.ShowError(L"无法初始化 Flash 播放页面，请检查 WebView2 运行时。");
                return S_OK;
            }).Get());
    }

    HRESULT Reply(ICoreWebView2WebResourceRequestedEventArgs* args, IStream* content,
                  int status, const wchar_t* reason, const wchar_t* type) {
        ComPtr<ICoreWebView2WebResourceResponse> response;
        const auto headers = std::wstring(L"Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Type: ") + type;
        HRESULT hr = environment->CreateWebResourceResponse(content, status, reason, headers.c_str(), &response);
        return FAILED(hr) ? hr : args->put_Response(response.Get());
    }

    HRESULT OnRequest(ICoreWebView2WebResourceRequestedEventArgs* args) {
        ComPtr<ICoreWebView2WebResourceRequest> request;
        WebString uri;
        HRESULT hr = args->get_Request(&request);
        if (FAILED(hr) || FAILED(hr = request->get_Uri(&uri.data))) return hr;
        const auto url = uri.text();
        if (url.substr(0, url.find(L'#')) == page.substr(0, page.find(L'#'))) {
            ComPtr<IStream> html;
            html.Attach(::SHCreateMemStream(reinterpret_cast<const BYTE*>(kFlashPlayerPage), sizeof(kFlashPlayerPage) - 1));
            return html ? Reply(args, html.Get(), 200, L"OK", L"text/html; charset=utf-8") : E_OUTOFMEMORY;
        }
        if (url.compare(0, wcslen(kPlayerOrigin), kPlayerOrigin) == 0) {
            const auto name = url.substr(wcslen(kPlayerOrigin));
            // Runtime assets in the pinned self-hosted package are flat ASCII filenames.
            const bool valid = !name.empty() && name.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::wstring::npos;
            const auto ext = fs::path(name).extension();
            ComPtr<IStream> stream;
            if (valid && (ext == L".js" || ext == L".wasm") && SUCCEEDED(::SHCreateStreamOnFileEx(
                (AppDirectory() / L"ruffle" / name).c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &stream)))
                return Reply(args, stream.Get(), 200, L"OK", ext == L".wasm" ? L"application/wasm" : L"text/javascript");
            return Reply(args, nullptr, 404, L"Not Found", L"text/plain");
        }
        const auto courseOrigin = L"https://" + courseHost + L"/";
        if (url.compare(0, courseOrigin.size(), courseOrigin) == 0 ||
            url.compare(0, 5, L"blob:") == 0 || url.compare(0, 5, L"data:") == 0) return S_OK;
        return Reply(args, nullptr, 403, L"Forbidden", L"text/plain");
    }

    HRESULT Configure() {
        HRESULT hr = controller->get_CoreWebView2(&web);
        ComPtr<ICoreWebView2_3> mapping;
        if (FAILED(hr) || FAILED(hr = web.As(&mapping))) return hr;
        fs::path movie(owner.file_);
        const auto key = CourseKey(movie.parent_path().wstring());
        courseHost = key + L".course.nim-flash.invalid";
        page = std::wstring(kPlayerOrigin) + L"view.html?course=" + key;
        if (!owner.flash_vars_.empty()) page += L"&vars=" + EncodeUrlComponent(owner.flash_vars_);
        page += L"#" + EncodeUrlComponent(movie.filename().wstring());
        hr = mapping->SetVirtualHostNameToFolderMapping(courseHost.c_str(), movie.parent_path().c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        if (FAILED(hr)) return hr;
        ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(web->get_Settings(&settings))) {
            settings->put_AreHostObjectsAllowed(FALSE);
            settings->put_AreDefaultScriptDialogsEnabled(FALSE);
            settings->put_AreDefaultContextMenusEnabled(FALSE);
            settings->put_AreDevToolsEnabled(FALSE);
        }
        auto weak = weak_from_this();
        EventRegistrationToken token{};
        hr = web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        if (FAILED(hr)) return hr;
        hr = web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                auto self = weak.lock();
                return self ? self->OnRequest(args) : S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                WebString uri;
                auto self = weak.lock();
                args->get_Uri(&uri.data);
                return args->put_Cancel(!self || uri.text() != self->page);
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { return args->put_Handled(TRUE); }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) {
                return args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                auto self = weak.lock();
                WebString source, message;
                if (!self || FAILED(args->get_Source(&source.data)) || source.text() != self->page ||
                    FAILED(args->TryGetWebMessageAsString(&message.data))) return S_OK;
                const auto text = message.text();
                if (text == L"ready") {
                    self->owner.state_ = State::Ready;
                    self->owner.ApplySoundButtonOptions();
                    self->owner.SyncBounds();
                    if (self->owner.paused_) self->web->PostWebMessageAsString(L"pause");
                } else if (text.compare(0, 6, L"error:") == 0) {
                    self->owner.ShowError(L"无法播放该课件。\n" + text.substr(6, 300));
                }
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                BOOL ok = FALSE;
                COREWEBVIEW2_WEB_ERROR_STATUS reason{};
                args->get_IsSuccess(&ok);
                args->get_WebErrorStatus(&reason);
                auto self = weak.lock();
                if (self && !ok && reason != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED)
                    self->owner.ShowError(L"无法打开本地播放器页面。");
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        hr = web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                auto self = weak.lock();
                if (self && SUCCEEDED(args->get_ProcessFailedKind(&kind)) &&
                    (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                     kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED))
                    self->owner.ShowError(L"播放进程已退出，请重新打开课件。");
                return S_OK;
            }).Get(), &token);
        if (FAILED(hr)) return hr;
        owner.SyncBounds();
        return web->Navigate(page.c_str());
    }
};

FlashPlayer::FlashPlayer() : status_(new ui::Label) {
    status_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_WORDBREAK | DT_NOPREFIX);
    status_->SetText(L"请选择 SWF 课件。");
    Add(status_);
}

FlashPlayer::~FlashPlayer() { browser_.reset(); }

ui::Control* FlashPlayer::CreateControl(const std::wstring& name) {
    return name == L"FlashPlayer" ? new FlashPlayer : nullptr;
}

bool FlashPlayer::LoadFile(const std::wstring& path) {
    browser_.reset();
    file_.clear();
    error_.clear();
    paused_ = false;
    fs::path movie = fs::path(path);
    if (movie.is_relative()) movie = AppDirectory() / movie;
    std::error_code ec;
    movie = fs::weakly_canonical(movie, ec);
    if (path.empty() || ec || _wcsicmp(movie.extension().c_str(), L".swf") != 0 ||
        !fs::is_regular_file(movie, ec)) {
        ShowError(L"找不到指定的 SWF 课件，请检查文件路径。");
        return false;
    }
    char header[8]{};
    std::ifstream input(movie, std::ios::binary);
    if (!input.read(header, sizeof(header)) ||
        (header[0] != 'F' && header[0] != 'C' && header[0] != 'Z') || header[1] != 'W' || header[2] != 'S') {
        ShowError(L"无法读取有效的 SWF 文件头。");
        return false;
    }
    file_ = movie.wstring();
    state_ = State::Loading;
    status_->SetText(L"正在加载课件…");
    if (GetWindow() && GetWindow()->GetHWND()) Start();
    return state_ != State::Error;
}

void FlashPlayer::Start() {
    if (browser_ || file_.empty() || !GetWindow() || !GetWindow()->GetHWND()) return;
    if (::GetWindowLongPtr(GetWindow()->GetHWND(), GWL_EXSTYLE) & WS_EX_LAYERED) {
        ShowError(L"Flash 播放器需要普通窗口。请在创建窗口时将 isLayeredWindow 设置为 false。");
        return;
    }
    std::error_code ec;
    if (!fs::is_regular_file(AppDirectory() / L"ruffle" / L"ruffle.js", ec)) {
        ShowError(L"缺少 Ruffle 播放器，请将完整的 ruffle 文件夹放在应用程序旁。");
        return;
    }
    error_.clear();
    state_ = State::Loading;
    status_->SetText(L"正在加载课件…");
    browser_ = std::make_shared<Browser>(*this);
    if (FAILED(browser_->Begin()))
        ShowError(L"无法启动 Microsoft Edge WebView2。请安装运行时，并在 STA 界面线程创建控件。");
}

void FlashPlayer::ShowError(const std::wstring& message) {
    state_ = State::Error;
    error_ = message;
    status_->SetText(message);
    SyncBounds();
    Invalidate();
}

void FlashPlayer::Pause() {
    paused_ = true;
    if (state_ == State::Ready && browser_->web) browser_->web->PostWebMessageAsString(L"pause");
}

void FlashPlayer::Resume() {
    paused_ = false;
    if (state_ == State::Ready && browser_->web) browser_->web->PostWebMessageAsString(L"resume");
}

bool FlashPlayer::SetSoundButtonOptions(const SoundButtonOptions& options) {
    const auto& p = options.position;
    if (p != L"top-left" && p != L"top-right" && p != L"bottom-left" && p != L"bottom-right" && p != L"center")
        return false;
    if ((options.style != L"icon" && options.style != L"text") ||
        !IsHexColor(options.background) || !IsHexColor(options.foreground) ||
        options.size < 20 || options.size > 128 || options.margin < 0 || options.margin > 256 ||
        options.radius < 0 || options.radius > 128) return false;
    sound_button_ = options;
    ApplySoundButtonOptions();
    return true;
}

void FlashPlayer::ApplySoundButtonOptions() {
    if (state_ != State::Ready || !browser_ || !browser_->web) return;
    const auto& opts = sound_button_;
    // These strings are validated enum names and hex colors, so they need no JSON escaping.
    const std::wstring json = L"{\"type\":\"soundButton\",\"position\":\"" + opts.position +
        L"\",\"style\":\"" + opts.style + L"\",\"background\":\"" + opts.background +
        L"\",\"foreground\":\"" + opts.foreground + L"\",\"size\":" + std::to_wstring(opts.size) +
        L",\"margin\":" + std::to_wstring(opts.margin) + L",\"radius\":" + std::to_wstring(opts.radius) + L"}";
    browser_->web->PostWebMessageAsJson(json.c_str());
}

void FlashPlayer::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"src") LoadFile(value);
    else if (name == L"flashvars") SetFlashVars(value);
    else if (name.compare(0, 11, L"soundbutton") == 0) {
        SoundButtonOptions options = sound_button_;
        if (name == L"soundbuttonposition") options.position = value;
        else if (name == L"soundbuttonstyle") options.style = value;
        else if (name == L"soundbuttonbackground") options.background = value;
        else if (name == L"soundbuttonforeground") options.foreground = value;
        else if (name == L"soundbuttonsize") options.size = ReadButtonDimension(value);
        else if (name == L"soundbuttonmargin") options.margin = ReadButtonDimension(value);
        else if (name == L"soundbuttonradius") options.radius = ReadButtonDimension(value);
        else { Box::SetAttribute(name, value); return; }
        SetSoundButtonOptions(options);
    }
    else Box::SetAttribute(name, value);
}

void FlashPlayer::Init() {
    Box::Init();
    if (state_ == State::Loading) Start();
}

void FlashPlayer::SetWindow(ui::Window* window, ui::Box* parent, bool init) {
    if (window != GetWindow() && browser_) {
        browser_.reset();
        if (!file_.empty()) state_ = State::Loading;
    }
    Box::SetWindow(window, parent, init);
}

void FlashPlayer::SyncBounds() {
    if (!browser_ || !browser_->host) return;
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
    const bool visible = IsVisible() && state_ != State::Error && browser.controller && !::IsRectEmpty(&clip);
    if (visible) {
        if (!::EqualRect(&clip, &browser.hostBounds)) {
            ::SetWindowPos(browser.host, nullptr, clip.left, clip.top, clip.right - clip.left,
                           clip.bottom - clip.top, SWP_NOZORDER | SWP_NOACTIVATE);
            browser.hostBounds = clip;
        }
        ::OffsetRect(&full, -clip.left, -clip.top);
        if (!::EqualRect(&full, &browser.webBounds)) {
            browser.controller->put_Bounds(full);
            browser.webBounds = full;
        }
    }
    const bool wasVisible = (::GetWindowLongPtr(browser.host, GWL_STYLE) & WS_VISIBLE) != 0;
    if (visible != wasVisible) {
        browser.controller->put_IsVisible(visible);
        ::ShowWindow(browser.host, visible ? SW_SHOWNA : SW_HIDE);
    }
    if ((::IsWindowEnabled(browser.host) != FALSE) != IsEnabled()) ::EnableWindow(browser.host, IsEnabled());
}

void FlashPlayer::SetPos(ui::UiRect rect) { Box::SetPos(rect); SyncBounds(); }
void FlashPlayer::Paint(ui::IRenderContext* render, const ui::UiRect& rect) { SyncBounds(); Box::Paint(render, rect); }
void FlashPlayer::SetVisible_(bool visible) { Box::SetVisible_(visible); SyncBounds(); }
void FlashPlayer::SetInternVisible(bool visible) { Box::SetInternVisible(visible); SyncBounds(); }
void FlashPlayer::SetEnabled(bool enabled) { Box::SetEnabled(enabled); SyncBounds(); }

} // namespace nim_comp
