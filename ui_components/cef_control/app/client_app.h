/** @file client_app.h
  * @brief 定义Browser进程的CefApp类，管理Cef模块的生命周期
  * @copyright (c) 2016, NetEase Inc. All rights reserved
  * @author Redrain
  * @date 2016/7/19
*/
#pragma once

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "include/cef_app.h"
#include "cef_control/app/cef_js_bridge.h"

namespace nim_comp
{
class ClientApp : public CefApp,
                  public CefBrowserProcessHandler,
                  public CefRenderProcessHandler
{
public:
	ClientApp();

private:
	// CefApp methods.
	virtual void OnBeforeCommandLineProcessing(const CefString& process_type, CefRefPtr<CefCommandLine> command_line) override;
#ifndef NIM_CEF_MODERN
	virtual void OnRegisterCustomSchemes( CefRefPtr<CefSchemeRegistrar> registrar) override;
#endif
	virtual CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override{ return this; }
	virtual CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override{ return this; }

	// CefBrowserProcessHandler methods.
#ifndef NIM_CEF_MODERN
	virtual void OnContextInitialized() override;
#endif

	// CefRenderProcessHandler methods.
#ifndef NIM_CEF_MODERN
	virtual void OnWebKitInitialized() override;
#endif
#ifndef NIM_CEF_MODERN
	virtual void OnBrowserCreated(CefRefPtr<CefBrowser> browser) override;
#else
	virtual void OnBrowserCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDictionaryValue> extra_info) override;
#endif
	virtual void OnBrowserDestroyed(CefRefPtr<CefBrowser> browser) override;
	virtual CefRefPtr<CefLoadHandler> GetLoadHandler() override;
	virtual void OnContextCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefV8Context> context) override;
	virtual void OnContextReleased(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefV8Context> context) override;
	virtual void OnUncaughtException(
		CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefV8Context> context,
		CefRefPtr<CefV8Exception> exception,
		CefRefPtr<CefV8StackTrace> stackTrace) override;
	virtual void OnFocusedNodeChanged(
		CefRefPtr<CefBrowser> browser,
		CefRefPtr<CefFrame> frame,
		CefRefPtr<CefDOMNode> node) override;
	virtual bool OnProcessMessageReceived(
		CefRefPtr<CefBrowser> browser,
#ifdef NIM_CEF_MODERN
		CefRefPtr<CefFrame> frame,
#endif
		CefProcessId source_process,
		CefRefPtr<CefProcessMessage> message) override;
private:
	std::shared_ptr<CefJSBridge>	render_js_bridge_;
	std::vector<CefString>			cookieable_schemes_;
	// Schemes that will be registered with the global cookie manager. Used in
	bool							last_node_is_editable_;
	// both the browser and renderer process.
	IMPLEMENT_REFCOUNTING(ClientApp);
};
}