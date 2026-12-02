#include "stdafx.h"
#include "browser_handler.h"
#include "include/cef_frame.h"
#include "cef_control/manager/cef_manager.h"
#include "cef_control/util/util.h"
#include "cef_control/app/ipc_string_define.h"
#include "cef_control/app/cef_js_bridge.h"

#ifdef NIM_CEF_MODERN
#include "include/cef_parser.h"
#include "include/wrapper/cef_stream_resource_handler.h"
#endif

namespace nim_comp
{
namespace {
class CefUiTask final : public CefTask {
public:
	explicit CefUiTask(std::function<void()> task) : task_(std::move(task)) {}
	void Execute() override { task_(); }
private:
	std::function<void()> task_;
	IMPLEMENT_REFCOUNTING(CefUiTask);
};
}

bool BrowserHandler::DeferWindowClose(const StdClosure& resume_close)
{
	if (pending_creations_ == 0 || CefManager::GetInstance()->IsEnableOffsetRender())
		return false;

	// Native creation runs on CEF UI, then posts its result to the application's UI queue.
	// Keep the parent HWND until both queues have processed the outstanding requests.
	return CefPostTask(TID_UI, new CefUiTask([resume_close] {
		nbase::ThreadManager::PostTask(kThreadUI, resume_close);
	}));
}

void BrowserHandler::CreateNativeBrowser(const CefWindowInfo& window_info, const CefBrowserSettings& settings)
{
	TrackBrowserCreation(true);
	CefRefPtr<BrowserHandler> self(this);
	if (!CefPostTask(TID_UI, new CefUiTask([self, window_info, settings] {
		HWND parent = window_info.parent_window;
		if (self->hwnd_.load() == parent && ::IsWindow(parent)) {
#ifdef NIM_CEF_MODERN
			auto browser = CefBrowserHost::CreateBrowserSync(window_info, self, "", settings, nullptr, nullptr);
#else
			auto browser = CefBrowserHost::CreateBrowserSync(window_info, self, "", settings, nullptr);
#endif
			if (browser) return; // OnAfterCreated consumes the reservation.
		}
		nbase::ThreadManager::PostTask(kThreadUI, [self] {
			--self->pending_creations_;
			CefManager::GetInstance()->SubBrowserCount();
		});
	}))) {
		--pending_creations_;
		CefManager::GetInstance()->SubBrowserCount();
	}
}

#ifdef NIM_CEF_MODERN
namespace {
std::string ResourceUrl(const CefString& url)
{
	auto spec = url.ToString();
	return spec.substr(0, spec.find('#'));
}
}

void BrowserHandler::LoadHtml(CefRefPtr<CefFrame> frame, const std::wstring& html, const std::wstring& url)
{
	if (!CefCurrentlyOn(TID_UI)) {
		CefRefPtr<BrowserHandler> self(this);
		CefPostTask(TID_UI, new CefUiTask([self, frame, html, url] { self->LoadHtml(frame, html, url); }));
		return;
	}
	if (!frame || !frame->IsValid()) return;
	auto browser = frame->GetBrowser();
	if (!browser) return;
	const int id = browser->GetIdentifier();
	CefURLParts parts;
	const bool parsed = CefParseURL(url, parts);
	const CefString scheme(&parts.scheme);
	const bool use_base = frame->IsMain() && parsed &&
		(scheme == "http" || scheme == "https" || scheme == "file");
	const CefString canonical(&parts.spec);
	const CefString current = frame->GetURL();
	std::string utf8 = CefString(html).ToString();
	{
		std::lock_guard<std::mutex> guard(html_mutex_);
		auto it = pending_html_.find(id);
		if (it != pending_html_.end()) {
			// An outstanding navigation may not have reached the IO thread yet.
			// Only one request per browser can claim inline content at a time.
			if (!use_base || it->second.claimed || it->second.url != canonical) {
				it->second.has_next = true;
				it->second.next_html = html;
				it->second.next_url = url;
				return;
			}
		}
		if (use_base) {
			// The reader copies the data and requires at least one byte.
			if (utf8.empty()) utf8 = "\xef\xbb\xbf";
			auto stream = CefStreamReader::CreateForData(&utf8[0], utf8.size());
			CefResponse::HeaderMap headers;
			headers.emplace("Content-Type", "text/html; charset=utf-8");
			auto response = new CefStreamResourceHandler(200, "OK", "text/html", headers, stream);
			if (it != pending_html_.end()) {
				it->second.response = response;
				it->second.has_next = false;
				it->second.next_html.clear();
				it->second.next_url.clear();
				return;
			}
			auto& entry = pending_html_[id];
			entry.url = canonical;
			entry.resource_url = ResourceUrl(canonical);
			entry.response = response;
			entry.reload_after_fragment = current != canonical && entry.resource_url == ResourceUrl(current);
		}
	}
	if (!use_base) {
		auto base64 = CefBase64Encode(utf8.data(), utf8.size());
		frame->LoadURL("data:text/html;charset=utf-8;base64," + CefURIEncode(base64, false).ToString());
	} else if (current == canonical) {
		browser->ReloadIgnoreCache();
	} else {
		frame->LoadURL(canonical);
	}
}

CefRefPtr<CefResourceHandler> BrowserHandler::GetResourceHandler(CefRefPtr<CefBrowser> browser,
	CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request)
{
	if (!browser || !frame || !frame->IsMain() || request->GetResourceType() != RT_MAIN_FRAME)
		return nullptr;
	std::lock_guard<std::mutex> guard(html_mutex_);
	auto it = pending_html_.find(browser->GetIdentifier());
	if (it == pending_html_.end() || it->second.claimed || it->second.resource_url != ResourceUrl(request->GetURL())) return nullptr;
	// Hold the entry until this navigation commits; a repeated URL must not
	// consume the next response or fall through to the network.
	it->second.claimed = true;
	return it->second.response;
}

void BrowserHandler::OnFrameDetached(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame)
{
	auto browser_id = browser->GetIdentifier();
	auto frame_id = frame->GetIdentifier();
	CefRefPtr<BrowserHandler> self(this);
	nbase::ThreadManager::PostTask(kThreadUI, [self, browser_id, frame_id] {
		if (self->handle_delegate_)
			self->handle_delegate_->OnBridgeFrameDetached(browser_id, frame_id);
	});
}

void BrowserHandler::CompleteHtmlNavigation(CefRefPtr<CefBrowser> browser, const CefString& url, bool failed)
{
	CefRefPtr<CefResourceHandler> response;
	{
		std::lock_guard<std::mutex> guard(html_mutex_);
		auto it = pending_html_.find(browser->GetIdentifier());
		if (it == pending_html_.end() || it->second.resource_url != ResourceUrl(url) ||
			(!failed && !it->second.claimed)) return;
		response = it->second.response;
	}
	CefRefPtr<BrowserHandler> self(this);
	CefPostTask(TID_UI, new CefUiTask([self, browser, response] { self->FinishHtmlRequest(browser, response); }));
}

void BrowserHandler::FinishHtmlRequest(CefRefPtr<CefBrowser> browser, CefRefPtr<CefResourceHandler> response)
{
	PendingHtml finished;
	{
		std::lock_guard<std::mutex> guard(html_mutex_);
		auto it = pending_html_.find(browser->GetIdentifier());
		if (it == pending_html_.end() || it->second.response != response) return;
		finished = std::move(it->second);
		pending_html_.erase(it);
	}
	if (finished.has_next)
		LoadHtml(browser->GetMainFrame(), finished.next_html, finished.next_url);
}
#endif

BrowserHandler::BrowserHandler()
{
	handle_delegate_ = NULL;
	is_focus_oneditable_field_ = false;
	ZeroMemory(&rect_cef_control_, sizeof(RECT));
}

BrowserHandler::~BrowserHandler()
{
	for (unsigned int i = 0; i < pending_creations_; ++i)
		CefManager::GetInstance()->SubBrowserCount();
}

void BrowserHandler::TrackBrowserCreation(bool accepted)
{
	if (accepted) {
		++pending_creations_;
		CefManager::GetInstance()->AddBrowserCount();
	}
}

void BrowserHandler::SetViewRect(RECT rc)
{
	if (!CefCurrentlyOn(TID_UI)) {
		// 把操作跳转到Cef线程执行
#ifdef NIM_CEF_MODERN
		CefRefPtr<BrowserHandler> self(this);
		CefPostTask(TID_UI, new CefUiTask([self, rc] { self->SetViewRect(rc); }));
#else
		CefPostTask(TID_UI, base::Bind(&BrowserHandler::SetViewRect, this, rc));
#endif
		return;
	}

	rect_cef_control_ = rc;
	// 调用WasResized接口，调用后，BrowserHandler会调用GetViewRect接口来获取浏览器对象新的位置
	if (browser_.get() && browser_->GetHost().get())
		browser_->GetHost()->WasResized();
}

CefRefPtr<CefBrowserHost> BrowserHandler::GetBrowserHost()
{
	if (browser_.get())
	{
		return browser_->GetHost();
	}
	return nullptr;
}

UnregisterCallback BrowserHandler::AddAfterCreateTask(const StdClosure& cb)
{
	return task_list_after_created_.AddCallback(cb);
}

void BrowserHandler::CloseAllBrowser()
{
	class CloseAllBrowserTask : public CefTask
	{
		IMPLEMENT_REFCOUNTING(CloseAllBrowserTask);
	public:
		CloseAllBrowserTask(const std::vector<CefRefPtr<CefBrowser>>& browser_list)
		{
			browser_list_.assign(browser_list.begin(), browser_list.end());
		}
	public:
		void Execute()
		{
			for (auto it : browser_list_)
			{
				if (it != nullptr)
					it->GetHost()->CloseBrowser(true);
			}
		}
	private:
		std::vector<CefRefPtr<CefBrowser>> browser_list_;
	};
	CefPostTask(TID_UI, new CloseAllBrowserTask(browser_list_));
}

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefProcessId source_process,
		CefRefPtr<CefProcessMessage> message)
#else
bool BrowserHandler::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefProcessId source_process, CefRefPtr<CefProcessMessage> message)
#endif
{
	if (source_process != PID_RENDERER) return false;
#ifndef NIM_CEF_MODERN
	auto frame = browser->GetMainFrame();
#endif
	if (!frame) return false;
	// 处理render进程发来的消息
	std::string message_name = message->GetName();
	if (message_name == kFocusedNodeChangedMessage)
	{
		is_focus_oneditable_field_ = message->GetArgumentList()->GetBool(0);
		return true;
	}
	else if (message_name == kCallCppFunctionMessage)
	{
		CefString fun_name	= message->GetArgumentList()->GetString(0);
		CefString param		= message->GetArgumentList()->GetString(1);
		int js_callback_id	= message->GetArgumentList()->GetInt(2);

		CefRefPtr<BrowserHandler> self(this);
		nbase::ThreadManager::PostTask(kThreadUI, [self, fun_name, param, js_callback_id, browser, frame]() {
			if (self->handle_delegate_)
				self->handle_delegate_->OnExecuteCppFunc(fun_name, param, js_callback_id, browser, frame);
		});

		return true;
	}
	else if (message_name == kExecuteCppCallbackMessage)
	{
		CefString param = message->GetArgumentList()->GetString(0);
		int callback_id = message->GetArgumentList()->GetInt(1);

		CefRefPtr<BrowserHandler> self(this);
		nbase::ThreadManager::PostTask(kThreadUI, [self, callback_id, param, frame]() {
			if (self->handle_delegate_)
				self->handle_delegate_->OnExecuteCppCallbackFunc(callback_id, param, frame);
		});
		return true;
	}

	return false;
}

#pragma region CefLifeSpanHandler
// CefLifeSpanHandler methods
#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnBeforePopup(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		int popup_id,
		const CefString& target_url,
		const CefString& target_frame_name,
		CefLifeSpanHandler::WindowOpenDisposition target_disposition,
		bool user_gesture,
		const CefPopupFeatures& popupFeatures,
		CefWindowInfo& windowInfo,
		CefRefPtr<CefClient>& client,
		CefBrowserSettings& settings,
		CefRefPtr<CefDictionaryValue>& extra_info,
		bool* no_javascript_access)
#else
bool BrowserHandler::OnBeforePopup(CefRefPtr<CefBrowser> browser,
	CefRefPtr<CefFrame> frame,
	const CefString& target_url,
	const CefString& target_frame_name,
	CefLifeSpanHandler::WindowOpenDisposition target_disposition,
	bool user_gesture,
	const CefPopupFeatures& popupFeatures,
	CefWindowInfo& windowInfo,
	CefRefPtr<CefClient>& client,
	CefBrowserSettings& settings,
	bool* no_javascript_access)
#endif
{
	// 让新的链接在原浏览器对象中打开
	if (browser_.get() && !target_url.empty())
	{
		if (handle_delegate_)
		{
			// 返回true则继续在控件内打开新链接，false则禁止访问
			bool bRet = handle_delegate_->OnBeforePopup(browser, frame, target_url, target_frame_name, target_disposition, user_gesture, popupFeatures, windowInfo, client, settings, no_javascript_access);
			if (bRet)
				browser_->GetMainFrame()->LoadURL(target_url);
		}
		else
			browser_->GetMainFrame()->LoadURL(target_url);
	}

	// 禁止弹出popup窗口
	return true;
}

void BrowserHandler::OnAfterCreated(CefRefPtr<CefBrowser> browser)
{
	REQUIRE_UI_THREAD();
	CefRefPtr<BrowserHandler> self(this);
	nbase::ThreadManager::PostTask(kThreadUI, [self, browser](){
		if (self->pending_creations_ > 0) {
			--self->pending_creations_;
		} else {
			// DevTools also creates browsers without a CreateBrowser return value.
			CefManager::GetInstance()->AddBrowserCount();
		}
		if (self->detached_) {
			browser->GetHost()->CloseBrowser(true);
			return;
		}
		self->browser_list_.emplace_back(browser);
		if (self->browser_ != nullptr)
			self->browser_->GetHost()->WasHidden(true);
		self->browser_ = browser;

		if (self->handle_delegate_)
		{
			self->handle_delegate_->OnAfterCreated(browser);
		}

		// 有窗模式下，浏览器创建完毕后，让上层更新一下自己的位置；因为在异步状态下，上层更新位置时可能Cef窗口还没有创建出来
		if (!CefManager::GetInstance()->IsEnableOffsetRender() && self->handle_delegate_)
		{
			self->handle_delegate_->UpdateWindowPos();
		}

		self->task_list_after_created_();
		self->task_list_after_created_.Clear();
	});

}

bool BrowserHandler::DoClose(CefRefPtr<CefBrowser> browser)
{
	return false;
}

void BrowserHandler::OnBeforeClose(CefRefPtr<CefBrowser> browser)
{
	DiscardPaint(browser, PET_VIEW);
	DiscardPaint(browser, PET_POPUP);
#ifdef NIM_CEF_MODERN
	{
		std::lock_guard<std::mutex> guard(html_mutex_);
		pending_html_.erase(browser->GetIdentifier());
	}
#endif
	REQUIRE_UI_THREAD();
	CefRefPtr<BrowserHandler> self(this);
	nbase::ThreadManager::PostTask(kThreadUI, [self, browser](){
		CefManager::GetInstance()->SubBrowserCount();
		auto it = std::find_if(self->browser_list_.begin(), self->browser_list_.end(), [&](const CefRefPtr<CefBrowser>& item){
			return item->IsSame(browser);
		});
		if (it != self->browser_list_.end())
		{
			auto closed_browser = *it;
			self->browser_list_.erase(it);
			if (closed_browser->IsSame(self->browser_))
			{
				self->browser_ = self->browser_list_.size() > 0 ? *self->browser_list_.rbegin() : nullptr;
				if (self->browser_ != nullptr)
				{
					self->browser_->GetHost()->WasHidden(false);
					self->browser_->Reload();
				}
			}
		}

		if (self->handle_delegate_)
		{
			self->handle_delegate_->OnBeforeClose(browser);
		}
	});
}
#pragma endregion

#pragma region CefRenderHandler
// CefRenderHandler methods
bool BrowserHandler::GetRootScreenRect(CefRefPtr<CefBrowser> browser, CefRect& rect)
{
	RECT window_rect = { 0 };
	HWND root_window = GetAncestor(hwnd_, GA_ROOT);
	if (::GetWindowRect(root_window, &window_rect))
	{
		rect = CefRect(window_rect.left, window_rect.top, window_rect.right - window_rect.left, window_rect.bottom - window_rect.top);
		return true;
	}
	return false;
}

#ifdef NIM_CEF_MODERN
void BrowserHandler::GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect)
#else
bool BrowserHandler::GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect)
#endif
{
	RECT bounds = rect_cef_control_;
	if (IsRectEmpty(&bounds)) GetClientRect(hwnd_, &bounds);
	rect = CefRect(0, 0, (std::max)(1L, bounds.right - bounds.left),
		(std::max)(1L, bounds.bottom - bounds.top));
#ifndef NIM_CEF_MODERN
	return true;
#endif
}

bool BrowserHandler::GetScreenPoint(CefRefPtr<CefBrowser> browser, int viewX, int viewY, int& screenX, int& screenY)
{
	if (!::IsWindow(hwnd_))
		return false;

	// Convert the point from view coordinates to actual screen coordinates.
	POINT screen_pt = { viewX, viewY };
	ClientToScreen(hwnd_, &screen_pt);
	screenX = screen_pt.x;
	screenY = screen_pt.y;
	return true;
}

bool BrowserHandler::DiscardPaint(CefRefPtr<CefBrowser> browser, PaintElementType type)
{
	std::lock_guard<std::mutex> guard(paint_mutex_);
	return pending_paints_.erase(PaintKey(browser->GetIdentifier(), type)) != 0;
}

void BrowserHandler::OnPopupShow(CefRefPtr<CefBrowser> browser, bool show)
{
	if (!show) DiscardPaint(browser, PET_POPUP);
	CefRefPtr<BrowserHandler> self(this);
	nbase::ThreadManager::PostTask(kThreadUI, [self, browser, show]() {
		if (self->handle_delegate_)
			self->handle_delegate_->OnPopupShow(browser, show);
	});
}

void BrowserHandler::OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect)
{
	// A paint queued before the new geometry must never consume a later popup frame.
	bool repaint = DiscardPaint(browser, PET_POPUP);
	CefRefPtr<BrowserHandler> self(this);
	nbase::ThreadManager::PostTask(kThreadUI, [self, browser, rect]() {
		if (self->handle_delegate_)
			self->handle_delegate_->OnPopupSize(browser, rect);
	});
	if (repaint) browser->GetHost()->Invalidate(PET_POPUP);
}

namespace {
RECT PaintDamage(const CefRenderHandler::RectList& dirtyRects, int width, int height)
{
	RECT bounds = { 0, 0, width, height };
	RECT damage = {};
	for (const auto& rect : dirtyRects) {
		if (rect.width <= 0 || rect.height <= 0 || rect.x < 0 || rect.y < 0 ||
			rect.x > width - rect.width || rect.y > height - rect.height)
			return bounds;
		RECT part = { rect.x, rect.y, rect.x + rect.width, rect.y + rect.height };
		::UnionRect(&damage, &damage, &part);
	}
	return ::IsRectEmpty(&damage) ? bounds : damage;
}
}

void BrowserHandler::OnPaint(CefRefPtr<CefBrowser> browser, PaintElementType type,
	const RectList& dirtyRects, const void* buffer, int width, int height)
{
	if (!buffer || width <= 0 || height <= 0 || width > INT_MAX / 4 / height) return;
	const char* src = static_cast<const char*>(buffer);
	const size_t stride = static_cast<size_t>(width) * 4;
	RECT damage = PaintDamage(dirtyRects, width, height);
	const PaintKey key(browser->GetIdentifier(), type);
	std::lock_guard<std::mutex> guard(paint_mutex_);
	if (detached_) return;
	auto& paint = pending_paints_[key];
	const bool enqueue = paint.sequence == 0;
	if (enqueue || paint.width != width || paint.height != height) {
		// CEF owns the source until OnPaint returns. Keep one complete snapshot per surface.
		paint.pixels.assign(src, stride * height);
		if (!enqueue) ::SetRect(&damage, 0, 0, width, height);
		paint.width = width;
		paint.height = height;
	}
	else {
		const size_t bytes = static_cast<size_t>(damage.right - damage.left) * 4;
		size_t offset = static_cast<size_t>(damage.top) * stride + damage.left * 4;
		if (bytes == stride)
			memcpy(&paint.pixels[offset], src + offset, bytes * (damage.bottom - damage.top));
		else {
			for (LONG y = damage.top; y < damage.bottom; ++y, offset += stride)
				memcpy(&paint.pixels[offset], src + offset, bytes);
		}
		RECT previous = { paint.dirty.x, paint.dirty.y,
			paint.dirty.x + paint.dirty.width, paint.dirty.y + paint.dirty.height };
		::UnionRect(&damage, &damage, &previous);
	}
	paint.dirty.Set(damage.left, damage.top, damage.right - damage.left, damage.bottom - damage.top);
	if (enqueue) {
		const uint64_t sequence = paint.sequence = ++paint_sequence_;
		CefRefPtr<BrowserHandler> self(this);
		if (!nbase::ThreadManager::PostTask(kThreadUI, [self, browser, type, sequence]() {
			self->DeliverPaint(browser, type, sequence);
		}))
			pending_paints_.erase(key);
	}
}

void BrowserHandler::DeliverPaint(CefRefPtr<CefBrowser> browser, PaintElementType type, uint64_t sequence)
{
	PendingPaint paint;
	{
		std::lock_guard<std::mutex> guard(paint_mutex_);
		auto it = pending_paints_.find(PaintKey(browser->GetIdentifier(), type));
		if (it == pending_paints_.end() || it->second.sequence != sequence) return;
		paint = std::move(it->second);
		pending_paints_.erase(it);
	}
	if (handle_delegate_)
		handle_delegate_->OnPaint(browser, type, RectList(1, paint.dirty), &paint.pixels, paint.width, paint.height);
}

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnCursorChange(CefRefPtr<CefBrowser> browser,
		CefCursorHandle cursor,
		cef_cursor_type_t type,
		const CefCursorInfo& custom_cursor_info)
#else
void BrowserHandler::OnCursorChange(CefRefPtr<CefBrowser> browser, CefCursorHandle cursor, CursorType type, const CefCursorInfo& custom_cursor_info)
#endif
{
	SetClassLongPtr(hwnd_, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(cursor));
	SetCursor(cursor);
#ifdef NIM_CEF_MODERN
	return true;
#endif
}
#pragma endregion

#pragma region CefContextMenuHandler
// CefContextMenuHandler methods
void BrowserHandler::OnBeforeContextMenu(CefRefPtr<CefBrowser> browser,
CefRefPtr<CefFrame> frame,
CefRefPtr<CefContextMenuParams> params,
CefRefPtr<CefMenuModel> model)
{
	REQUIRE_UI_THREAD();

	if (handle_delegate_)
	{
		handle_delegate_->OnBeforeContextMenu(browser, frame, params, model);
	}
	else
	{
		// Customize the context menu...
		if ((params->GetTypeFlags() & (CM_TYPEFLAG_PAGE | CM_TYPEFLAG_FRAME)) != 0)
		{
			if (model->GetCount() > 0)
			{
				// 禁止右键菜单
				model->Clear();
			}
		}
	}
}

bool BrowserHandler::RunContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model, CefRefPtr<CefRunContextMenuCallback> callback)
{
	return false;
}

bool BrowserHandler::OnContextMenuCommand(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, int command_id, EventFlags event_flags)
{
	if (handle_delegate_)
		return handle_delegate_->OnContextMenuCommand(browser, frame, params, command_id, event_flags);
	else
		return false;
}

void BrowserHandler::OnContextMenuDismissed(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame)
{

}

#pragma endregion

#pragma region CefDisplayHandler

// CefDisplayHandler methods
void BrowserHandler::OnAddressChange(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url)
{
#ifdef NIM_CEF_MODERN
	// A fragment-only navigation changes the address without requesting the document.
	if (frame->IsMain()) {
		bool reload = false;
		{
			std::lock_guard<std::mutex> guard(html_mutex_);
			auto it = pending_html_.find(browser->GetIdentifier());
			if (it != pending_html_.end() && it->second.reload_after_fragment && it->second.url == url) {
				it->second.reload_after_fragment = false;
				reload = !it->second.claimed;
			}
		}
		if (reload) browser->ReloadIgnoreCache();
	}
#endif
	// Update the URL in the address bar...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnAddressChange, handle_delegate_, browser, frame, url));
}

void BrowserHandler::OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString& title)
{
	// Update the browser window title...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnTitleChange, handle_delegate_, browser, title));
}

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnConsoleMessage(CefRefPtr<CefBrowser> browser,
		cef_log_severity_t level,
		const CefString& message,
		const CefString& source,
		int line)
#else
bool BrowserHandler::OnConsoleMessage(CefRefPtr<CefBrowser> browser, const CefString& message, const CefString& source, int line)
#endif
{
	// Log a console message...
	return true;
}
#pragma endregion

// CefLoadHandler methods
void BrowserHandler::OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack, bool canGoForward)
{
	// Update UI for browser state...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnLoadingStateChange, handle_delegate_, browser, isLoading, canGoBack, canGoForward));
}

#ifdef NIM_CEF_MODERN
void BrowserHandler::OnLoadStart(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		TransitionType transition_type)
#else
void BrowserHandler::OnLoadStart(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame)
#endif
{
	// A frame has started loading content...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnLoadStart, handle_delegate_, browser, frame));
}

void BrowserHandler::OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode)
{
#ifdef NIM_CEF_MODERN
	if (frame->IsMain()) CompleteHtmlNavigation(browser, frame->GetURL(), false);
#endif
	// A frame has finished loading content...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnLoadEnd, handle_delegate_, browser, frame, httpStatusCode));
}

void BrowserHandler::OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode errorCode, const CefString& errorText, const CefString& failedUrl)
{
#ifdef NIM_CEF_MODERN
	if (frame->IsMain()) CompleteHtmlNavigation(browser, failedUrl, true);
#endif
	// A frame has failed to load content...
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnLoadError, handle_delegate_, browser, frame, errorCode, errorText, failedUrl));
}

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnJSDialog(CefRefPtr<CefBrowser> browser,
		const CefString& origin_url,
		JSDialogType dialog_type,
		const CefString& message_text,
		const CefString& default_prompt_text,
		CefRefPtr<CefJSDialogCallback> callback,
		bool& suppress_message)
#else
bool BrowserHandler::OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString& origin_url, const CefString& accept_lang, JSDialogType dialog_type, const CefString& message_text, const CefString& default_prompt_text, CefRefPtr<CefJSDialogCallback> callback, bool& suppress_message)
#endif
{
	// release时阻止弹出js对话框
#ifndef _DEBUG
	suppress_message = true;
#endif

	return false;
}

// CefRequestHandler methods
#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		bool user_gesture,
		bool is_redirect)
#else
bool BrowserHandler::OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool is_redirect)
#endif
{
	if (handle_delegate_)
		return handle_delegate_->OnBeforeBrowse(browser, frame, request, is_redirect);
	
	return false;
}

#ifdef NIM_CEF_MODERN
void BrowserHandler::OnProtocolExecution(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		bool& allow_os_execution)
#else
void BrowserHandler::OnProtocolExecution(CefRefPtr<CefBrowser> browser, const CefString& url, bool& allow_os_execution)
#endif
{
	if (handle_delegate_)
#ifdef NIM_CEF_MODERN
		handle_delegate_->OnProtocolExecution(browser, request->GetURL(), allow_os_execution);
#else
		handle_delegate_->OnProtocolExecution(browser, url, allow_os_execution);
#endif
}

#ifdef NIM_CEF_MODERN
cef_return_value_t BrowserHandler::OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		CefRefPtr<CefCallback> callback)
#else
CefRequestHandler::ReturnValue BrowserHandler::OnBeforeResourceLoad(
	CefRefPtr<CefBrowser> browser,
	CefRefPtr<CefFrame> frame,
	CefRefPtr<CefRequest> request,
	CefRefPtr<CefRequestCallback> callback)
#endif
{
 	if (handle_delegate_)
		return handle_delegate_->OnBeforeResourceLoad(browser, frame, request, callback);

	return RV_CONTINUE;
}

#ifdef NIM_CEF_MODERN
void BrowserHandler::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser,
		TerminationStatus status,
		int error_code,
		const CefString& error_string)
#else
void BrowserHandler::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status)
#endif
{
	if (handle_delegate_)
		nbase::ThreadManager::PostTask(kThreadUI, nbase::Bind(&HandlerDelegate::OnRenderProcessTerminated, handle_delegate_, browser, status));

}

#ifndef NIM_CEF_MODERN
bool BrowserHandler::OnQuotaRequest(CefRefPtr<CefBrowser> browser,
	const CefString& origin_url,
	int64 new_size,
	CefRefPtr<CefRequestCallback> callback)
{
	static const int64 max_size = 1024 * 1024 * 20;  // 20mb.

	// Grant the quota request if the size is reasonable.
	callback->Continue(new_size <= max_size);
	return true;
}
#endif

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnBeforeDownload(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefDownloadItem> download_item,
		const CefString& suggested_name,
		CefRefPtr<CefBeforeDownloadCallback> callback)
#else
void BrowserHandler::OnBeforeDownload(
	CefRefPtr<CefBrowser> browser,
	CefRefPtr<CefDownloadItem> download_item,
	const CefString& suggested_name,
	CefRefPtr<CefBeforeDownloadCallback> callback)
#endif
{
	if (handle_delegate_)
		handle_delegate_->OnBeforeDownload(browser, download_item, suggested_name, callback);
#ifdef NIM_CEF_MODERN
	return handle_delegate_ != nullptr;
#endif
}

void BrowserHandler::OnDownloadUpdated(
	CefRefPtr<CefBrowser> browser,
	CefRefPtr<CefDownloadItem> download_item,
	CefRefPtr<CefDownloadItemCallback> callback)
{
	if (handle_delegate_)
		handle_delegate_->OnDownloadUpdated(browser, download_item, callback);
}

#ifdef NIM_CEF_MODERN
bool BrowserHandler::OnFileDialog(CefRefPtr<CefBrowser> browser,
		FileDialogMode mode,
		const CefString& title,
		const CefString& default_file_path,
		const std::vector<CefString>& accept_filters,
		const std::vector<CefString>& accept_extensions,
		const std::vector<CefString>& accept_descriptions,
		CefRefPtr<CefFileDialogCallback> callback)
#else
bool BrowserHandler::OnFileDialog(
	CefRefPtr<CefBrowser> browser, 
	FileDialogMode mode, 
	const CefString& title, 
	const CefString& default_file_path, 
	const std::vector<CefString>& accept_filters, 
	int selected_accept_filter, 
	CefRefPtr<CefFileDialogCallback> callback)
#endif
{
#ifdef NIM_CEF_MODERN
	const int selected_accept_filter = -1;
#endif
	if (handle_delegate_)
		return handle_delegate_->OnFileDialog(browser, mode, title, default_file_path, accept_filters, selected_accept_filter, callback);
	else
		return false;
}

}