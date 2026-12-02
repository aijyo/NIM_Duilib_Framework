/** @file browser_handler.h
  * @brief 实现CefClient接口，处理Cef浏览器对象发出的各个事件和消息，并与上层控件进行数据交互
  * @copyright (c) 2016, NetEase Inc. All rights reserved
  * @author Redrain
  * @date 2016/7/19
*/
#pragma once
#include "include/cef_client.h"
#include "include/cef_browser.h"
#include "cef_control/util/auto_unregister.h"
#include "cef_control/app/cef_js_bridge.h"

namespace nim_comp
{
#ifdef NIM_CEF_MODERN
using ResourceLoadCallback = CefCallback;
#else
using ResourceLoadCallback = CefRequestCallback;
#endif
// BrowserHandler implements CefClient and a number of other interfaces.
class BrowserHandler : 
	public nbase::SupportWeakCallback,
	public CefClient,
	public CefLifeSpanHandler,
	public CefRenderHandler,
	public CefContextMenuHandler,
	public CefDisplayHandler,
	public CefDragHandler,
#ifdef NIM_CEF_MODERN
	public CefFrameHandler,
	public CefResourceRequestHandler,
#else
	public CefGeolocationHandler,
#endif
	public CefJSDialogHandler,
	public CefKeyboardHandler,	
	public CefLoadHandler,
	public CefRequestHandler,
	public CefDownloadHandler,
	public CefDialogHandler
{
public:
	BrowserHandler();
	~BrowserHandler();
	// Called on the application UI thread immediately after CreateBrowser returns.
	void TrackBrowserCreation(bool accepted);

	/** @class HandlerDelegate
	 * @brief BrowserHandler的消息委托类接口，BrowserHandler类会处理多数Cef浏览器对象的事件
	 *		 其中一些需要与上层交互的事件接口封装到此类中，BrowserHandler把这些事件传递到委托接口中
	 *		 可以根据需求来扩展此接口
	 */
	class HandlerDelegate : public virtual nbase::SupportWeakCallback
	{
	public:

		// 在非UI线程中被调用
		virtual void OnPaint(CefRefPtr<CefBrowser> browser,
			CefRenderHandler::PaintElementType type,
			const CefRenderHandler::RectList& dirtyRects,
			const std::string* buffer,
			int width,
			int height) = 0;

		virtual void OnPopupShow(CefRefPtr<CefBrowser> browser, bool show) = 0;

		virtual void OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect) = 0;

		virtual void UpdateWindowPos() = 0;

		// 在非UI线程中被调用
		virtual void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model) = 0;

		// 在非UI线程中被调用
		virtual bool OnContextMenuCommand(CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefFrame> frame,
			CefRefPtr<CefContextMenuParams> params,
			int command_id,
			EventFlags event_flags) = 0;

		virtual void OnAddressChange(CefRefPtr<CefBrowser> browser,	CefRefPtr<CefFrame> frame, const CefString& url) = 0;

		virtual void OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString& title) = 0;

		virtual void OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack, bool canGoForward) = 0;

		virtual void OnLoadStart(CefRefPtr<CefBrowser> browser,	CefRefPtr<CefFrame> frame) = 0;

		virtual void OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) = 0;

		virtual void OnLoadError(CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefFrame> frame,
			ErrorCode errorCode,
			const CefString& errorText,
			const CefString& failedUrl) = 0;

		// 在非UI线程中被调用
		virtual bool OnBeforePopup(CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefFrame> frame,
			const CefString& target_url,
			const CefString& target_frame_name,
			CefLifeSpanHandler::WindowOpenDisposition target_disposition,
			bool user_gesture,
			const CefPopupFeatures& popupFeatures,
			CefWindowInfo& windowInfo,
			CefRefPtr<CefClient>& client,
			CefBrowserSettings& settings,
			bool* no_javascript_access) = 0;

		virtual bool OnAfterCreated(CefRefPtr<CefBrowser> browser) = 0;

		virtual void OnBeforeClose(CefRefPtr<CefBrowser> browser) = 0;

		// 在非UI线程中被调用
		virtual bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool is_redirect) = 0;
		virtual void OnProtocolExecution(CefRefPtr<CefBrowser> browser, const CefString& url, bool& allow_os_execution) = 0;

		// 在非UI线程中被调用
		virtual cef_return_value_t OnBeforeResourceLoad(
			CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefFrame> frame,
			CefRefPtr<CefRequest> request,
			CefRefPtr<ResourceLoadCallback> callback) = 0;

		virtual void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status) = 0;

		// 文件下载相关
		virtual void OnBeforeDownload(
			CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefDownloadItem> download_item,
			const CefString& suggested_name,
			CefRefPtr<CefBeforeDownloadCallback> callback) = 0;

		virtual void OnDownloadUpdated(
			CefRefPtr<CefBrowser> browser,
			CefRefPtr<CefDownloadItem> download_item,
			CefRefPtr<CefDownloadItemCallback> callback) = 0;

		// 打开文件 Dialog
		virtual bool OnFileDialog(
			CefRefPtr<CefBrowser> browser,
			FileDialogMode mode,
			const CefString& title,
			const CefString& default_file_path,
			const std::vector<CefString>& accept_filters,
			int selected_accept_filter,
			CefRefPtr<CefFileDialogCallback> callback) = 0;

		// 封装一些 JS 与 C++ 交互的功能
		virtual bool OnExecuteCppFunc(const CefString& function_name, const CefString& params, int js_callback_id, CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame) = 0;

#ifdef NIM_CEF_MODERN
		virtual void OnBridgeFrameDetached(int browser_id, const CefString& frame_id) {}
#endif
		virtual bool OnExecuteCppCallbackFunc(int cpp_callback_id, const CefString& json_string, CefRefPtr<CefFrame> frame) = 0;
	};

public:

	// 设置Cef浏览器对象所属的窗体的句柄
	void SetHostWindow(HWND hwnd){ hwnd_ = hwnd; }

	// 设置委托类指针，浏览器对象的一些事件会交给此指针对象来处理
	// 当指针所指的对象不需要处理事件时，应该给参数传入NULL
	void SetHandlerDelegate(HandlerDelegate *handler) {
		std::lock_guard<std::mutex> guard(paint_mutex_);
		detached_ = handler == nullptr;
		handle_delegate_ = handler;
		if (detached_)
			pending_paints_.clear();
	}

	// 设置Cef渲染内容的大小
	void SetViewRect(RECT rc);

	// 当前Web页面中获取焦点的元素是否可编辑
	bool IsCurFieldEditable(){ return is_focus_oneditable_field_; }

	CefRefPtr<CefBrowser> GetBrowser(){ return browser_; }

	CefRefPtr<CefBrowserHost> GetBrowserHost();

	// 添加一个任务到队列中，当Browser对象创建成功后，会依次触发任务
	// 比如创建Browser后调用LoadUrl加载网页，但是这时Browser很可能还没有创建成功，就把LoadUrl任务添加到队列
	 UnregisterCallback AddAfterCreateTask(const StdClosure& cb);

	void CloseAllBrowser();
	void CreateNativeBrowser(const CefWindowInfo& window_info, const CefBrowserSettings& settings);
	bool DeferWindowClose(const StdClosure& resume_close);
#ifdef NIM_CEF_MODERN
	CefRefPtr<CefFrameHandler> GetFrameHandler() override { return this; }
	void OnFrameDetached(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame) override;
	void LoadHtml(CefRefPtr<CefFrame> frame, const std::wstring& html, const std::wstring& url);
	CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request) override;
#endif
public:
	
	// CefClient methods. Important to return |this| for the handler callbacks.
	virtual CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override {	return this; }
	virtual CefRefPtr<CefRenderHandler>  GetRenderHandler() override { return this; }
	virtual CefRefPtr<CefDisplayHandler> GetDisplayHandler() override{ return this; }
	virtual CefRefPtr<CefDragHandler> GetDragHandler() override{ return this; }
#ifndef NIM_CEF_MODERN
	virtual CefRefPtr<CefGeolocationHandler> GetGeolocationHandler() override{ return this; }
#endif
	virtual CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() { return this; }
	virtual CefRefPtr<CefKeyboardHandler> GetKeyboardHandler() override{ return this; }
	virtual CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override{ return this; }
	virtual CefRefPtr<CefLoadHandler> GetLoadHandler() override{ return this; }
	virtual CefRefPtr<CefRequestHandler> GetRequestHandler() override{ return this; }
	virtual CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return this; }
	virtual CefRefPtr<CefDialogHandler> GetDialogHandler() override { return this; }
#ifdef NIM_CEF_MODERN
	virtual bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefProcessId source_process,
		CefRefPtr<CefProcessMessage> message) override;
#else
	virtual bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefProcessId source_process, CefRefPtr<CefProcessMessage> message)	override;
#endif

	// CefLifeSpanHandler methods
#ifdef NIM_CEF_MODERN
	virtual bool OnBeforePopup(CefRefPtr<CefBrowser> browser,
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
		bool* no_javascript_access) override;
#else
	virtual bool OnBeforePopup(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		const CefString& target_url,
		const CefString& target_frame_name,
		CefLifeSpanHandler::WindowOpenDisposition target_disposition,
		bool user_gesture,
		const CefPopupFeatures& popupFeatures,
		CefWindowInfo& windowInfo,
		CefRefPtr<CefClient>& client,
		CefBrowserSettings& settings,
		bool* no_javascript_access) override;
#endif

	virtual void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;

	virtual bool DoClose(CefRefPtr<CefBrowser> browser) override;

	virtual void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;

	// CefRenderHandler methods
	virtual bool GetRootScreenRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override;

#ifdef NIM_CEF_MODERN
	virtual void GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override;
#else
	virtual bool GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override;
#endif

	virtual bool GetScreenPoint(CefRefPtr<CefBrowser> browser, int viewX, int viewY, int& screenX, int& screenY) override;

	virtual void OnPopupShow(CefRefPtr<CefBrowser> browser, bool show) override;

	virtual void OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect) override;

	virtual void OnPaint(CefRefPtr<CefBrowser> browser,	PaintElementType type, const RectList& dirtyRects, const void* buffer, int width, int height) override;

#ifdef NIM_CEF_MODERN
	virtual bool OnCursorChange(CefRefPtr<CefBrowser> browser,
		CefCursorHandle cursor,
		cef_cursor_type_t type,
		const CefCursorInfo& custom_cursor_info) override;
#else
	virtual void OnCursorChange(CefRefPtr<CefBrowser> browser, CefCursorHandle cursor, CursorType type,	const CefCursorInfo& custom_cursor_info) override;
#endif

	// CefContextMenuHandler methods
	virtual void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model) override;

	virtual bool RunContextMenu(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefContextMenuParams> params,
		CefRefPtr<CefMenuModel> model,
		CefRefPtr<CefRunContextMenuCallback> callback)  override;

	virtual bool OnContextMenuCommand(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefContextMenuParams> params,
		int command_id,
		EventFlags event_flags) override;

	virtual void OnContextMenuDismissed(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame) override;

	// CefDisplayHandler methods
	virtual void OnAddressChange(CefRefPtr<CefBrowser> browser,	CefRefPtr<CefFrame> frame, const CefString& url) override;

	virtual void OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString& title) override;

#ifdef NIM_CEF_MODERN
	virtual bool OnConsoleMessage(CefRefPtr<CefBrowser> browser,
		cef_log_severity_t level,
		const CefString& message,
		const CefString& source,
		int line) override;
#else
	virtual bool OnConsoleMessage(CefRefPtr<CefBrowser> browser, const CefString& message, const CefString& source, int line) override;
#endif

	// CefLoadHandler methods
	virtual void OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack, bool canGoForward) override;

#ifdef NIM_CEF_MODERN
	virtual void OnLoadStart(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		TransitionType transition_type) override;
#else
	virtual void OnLoadStart(CefRefPtr<CefBrowser> browser,	CefRefPtr<CefFrame> frame) override;
#endif

	virtual void OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) override;

	virtual void OnLoadError(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		ErrorCode errorCode,
		const CefString& errorText,
		const CefString& failedUrl) override;

	// CefJSDialogHandler methods
#ifdef NIM_CEF_MODERN
	virtual bool OnJSDialog(CefRefPtr<CefBrowser> browser,
		const CefString& origin_url,
		JSDialogType dialog_type,
		const CefString& message_text,
		const CefString& default_prompt_text,
		CefRefPtr<CefJSDialogCallback> callback,
		bool& suppress_message) override;
#else
	virtual bool OnJSDialog(CefRefPtr<CefBrowser> browser,
		const CefString& origin_url,
		const CefString& accept_lang,
		JSDialogType dialog_type,
		const CefString& message_text,
		const CefString& default_prompt_text,
		CefRefPtr<CefJSDialogCallback> callback,
		bool& suppress_message) override;
#endif

	// CefRequestHandler methods
#ifdef NIM_CEF_MODERN
	virtual bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		bool user_gesture,
		bool is_redirect) override;
#else
	bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		bool is_redirect) override;
#endif

#ifdef NIM_CEF_MODERN
	virtual void OnProtocolExecution(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		bool& allow_os_execution) override;
#else
	virtual void OnProtocolExecution(CefRefPtr<CefBrowser> browser,
		const CefString& url,
		bool& allow_os_execution);
#endif

#ifdef NIM_CEF_MODERN
	virtual cef_return_value_t OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		CefRefPtr<CefCallback> callback) override;
#else
	cef_return_value_t OnBeforeResourceLoad(
		CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefRequest> request,
		CefRefPtr<CefRequestCallback> callback) override;
#endif

#ifndef NIM_CEF_MODERN
	bool OnQuotaRequest(CefRefPtr<CefBrowser> browser,
		const CefString& origin_url,
		int64 new_size,
		CefRefPtr<CefRequestCallback> callback) override;
#else
	virtual CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
		CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, bool, bool,
		const CefString&, bool&) override { return this; }
#endif

#ifdef NIM_CEF_MODERN
	virtual void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser,
		TerminationStatus status,
		int error_code,
		const CefString& error_string) override;
#else
	void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser,
		TerminationStatus status) override;
#endif

	// CefDownloadHandler methods
#ifdef NIM_CEF_MODERN
	virtual bool OnBeforeDownload(CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefDownloadItem> download_item,
		const CefString& suggested_name,
		CefRefPtr<CefBeforeDownloadCallback> callback) override;
#else
	virtual void OnBeforeDownload(
		CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefDownloadItem> download_item,
		const CefString& suggested_name,
		CefRefPtr<CefBeforeDownloadCallback> callback) override;
#endif

	virtual void OnDownloadUpdated(
		CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefDownloadItem> download_item,
		CefRefPtr<CefDownloadItemCallback> callback) override;

	// CefDialogHandler methods
#ifdef NIM_CEF_MODERN
	virtual bool OnFileDialog(CefRefPtr<CefBrowser> browser,
		FileDialogMode mode,
		const CefString& title,
		const CefString& default_file_path,
		const std::vector<CefString>& accept_filters,
		const std::vector<CefString>& accept_extensions,
		const std::vector<CefString>& accept_descriptions,
		CefRefPtr<CefFileDialogCallback> callback) override;
#else
	virtual bool OnFileDialog(CefRefPtr<CefBrowser> browser,
		FileDialogMode mode,
		const CefString& title,
		const CefString& default_file_path,
		const std::vector<CefString>& accept_filters,
		int selected_accept_filter,
		CefRefPtr<CefFileDialogCallback> callback) override;
#endif

protected:
	typedef std::pair<int, PaintElementType> PaintKey;
	struct PendingPaint {
		std::string pixels;
		CefRect dirty;
		int width = 0;
		int height = 0;
		uint64_t sequence = 0;
	};
	std::mutex paint_mutex_;
	std::map<PaintKey, PendingPaint> pending_paints_;
	uint64_t paint_sequence_ = 0;
	void DeliverPaint(CefRefPtr<CefBrowser> browser, PaintElementType type, uint64_t sequence);
	bool DiscardPaint(CefRefPtr<CefBrowser> browser, PaintElementType type);
#ifdef NIM_CEF_MODERN
	std::mutex html_mutex_;
	struct PendingHtml {
		CefString url;
		CefString resource_url;
		CefRefPtr<CefResourceHandler> response;
		bool claimed = false;
		bool reload_after_fragment = false;
		bool has_next = false;
		std::wstring next_html;
		std::wstring next_url;
	};
	std::map<int, PendingHtml> pending_html_;
	void CompleteHtmlNavigation(CefRefPtr<CefBrowser> browser, const CefString& url, bool failed);
	void FinishHtmlRequest(CefRefPtr<CefBrowser> browser, CefRefPtr<CefResourceHandler> response);
#endif
	CefRefPtr<CefBrowser>	browser_;
	std::vector<CefRefPtr<CefBrowser>> browser_list_;
	unsigned int pending_creations_ = 0;
	bool detached_ = false;
	std::atomic<HWND> hwnd_{nullptr};
	HandlerDelegate*		handle_delegate_;
	RECT					rect_cef_control_;

	bool					is_focus_oneditable_field_;
	UnregistedCallbackList<StdClosure>	task_list_after_created_;

	IMPLEMENT_REFCOUNTING(BrowserHandler);
};
}