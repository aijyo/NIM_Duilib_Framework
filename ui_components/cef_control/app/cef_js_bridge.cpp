#include "stdafx.h"
#include "cef_js_bridge.h"
#include "ipc_string_define.h"

namespace nim_comp {
namespace {
void SendBridgeMessage(CefRefPtr<CefFrame> frame, CefProcessId target, CefRefPtr<CefProcessMessage> message)
{
#ifdef NIM_CEF_MODERN
	frame->SendProcessMessage(target, message);
#else
	frame->GetBrowser()->SendProcessMessage(target, message);
#endif
}
CefRefPtr<CefV8Value> CallJSON(CefRefPtr<CefV8Context> context, const CefString& method, CefRefPtr<CefV8Value> value)
{
	auto json = context->GetGlobal()->GetValue("JSON");
	auto function = json && json->IsObject() ? json->GetValue(method) : nullptr;
	if (!function || !function->IsFunction() || !value) return nullptr;
	return function->ExecuteFunction(json, { value });
}
}

CefJSBridge::CefJSBridge()
{

}

CefJSBridge::~CefJSBridge()
{

}

bool CefJSBridge::CallCppFunction(const CefString& function_name, const CefString& params, CefRefPtr<CefV8Value> callback)
{
	auto it = render_callback_.find(js_callback_id_);
	if (it == render_callback_.cend())
	{
		CefRefPtr<CefV8Context> context = CefV8Context::GetCurrentContext();
		CefRefPtr<CefProcessMessage> message = CefProcessMessage::Create(kCallCppFunctionMessage);

		message->GetArgumentList()->SetString(0, function_name);
		message->GetArgumentList()->SetString(1, params);
		message->GetArgumentList()->SetInt(2, js_callback_id_);

		render_callback_.emplace(js_callback_id_++, std::make_pair(context, callback));

		// 发送消息到 browser 进程
		SendBridgeMessage(context->GetFrame(), PID_BROWSER, message);

		return true;
	}

	return false;
}

void CefJSBridge::RemoveCallbacksForContext(CefRefPtr<CefV8Context> context)
{
	if (!render_callback_.empty())
	{
		for (auto it = render_callback_.begin(); it != render_callback_.end();)
		{
			if (it->second.first->IsSame(context))
			{
				it = render_callback_.erase(it);
			}
			else
			{
				++it;
			}
		}
	}
}

bool CefJSBridge::ExecuteJSCallbackFunc(int js_callback_id, bool has_error, const CefString& json_result)
{
	auto it = render_callback_.find(js_callback_id);
	if (it == render_callback_.end()) return false;
	auto context = it->second.first;
	auto callback = it->second.second;
	render_callback_.erase(it);
	if (!callback || !context || !context->IsValid() || !context->Enter()) return false;
	auto value = CallJSON(context, "parse", CefV8Value::CreateString(json_result));
	CefV8ValueList args{CefV8Value::CreateBool(has_error || !value), value ? value : CefV8Value::CreateNull()};
	callback->ExecuteFunction(nullptr, args);
	context->Exit();
	return true;
}

bool CefJSBridge::RegisterJSFunc(const CefString& function_name, CefRefPtr<CefV8Value> function, bool replace/* = false*/)
{
	CefRefPtr<CefV8Context> context = CefV8Context::GetCurrentContext();
	CefRefPtr<CefFrame> frame = context->GetFrame();

	auto key = std::make_pair(function_name, frame->GetIdentifier());
	if (replace) {
		render_registered_function_[key] = function;
		return true;
	}
	return render_registered_function_.emplace(key, function).second;
}

void CefJSBridge::UnRegisterJSFunc(const CefString& function_name, CefRefPtr<CefFrame> frame)
{
	render_registered_function_.erase(std::make_pair(function_name, frame->GetIdentifier()));
}

void CefJSBridge::UnRegisterJSFuncWithFrame(CefRefPtr<CefFrame> frame)
{
	const auto id = frame->GetIdentifier();
	for (auto it = render_registered_function_.begin(); it != render_registered_function_.end(); ) {
		if (it->first.second == id)
			it = render_registered_function_.erase(it);
		else
			++it;
	}
}

bool CefJSBridge::ExecuteJSFunc(const CefString& function_name, const CefString& json_params, CefRefPtr<CefFrame> frame, int cpp_callback_id)
{
	if (!frame || !frame->IsValid()) return false;
	CefString result("null");
	auto it = render_registered_function_.find(std::make_pair(function_name, frame->GetIdentifier()));
	if (it != render_registered_function_.end()) {
		auto function = it->second;
		auto context = frame->GetV8Context();
		if (function && context && context->IsValid() && context->Enter()) {
			auto arg = CallJSON(context, "parse", CefV8Value::CreateString(json_params));
			if (arg) {
				auto value = function->ExecuteFunction(nullptr, {arg});
				auto serialized = CallJSON(context, "stringify", value);
				if (serialized && serialized->IsString()) result = serialized->GetStringValue();
			}
			context->Exit();
		}
	}

	// Every delivered request completes, including missing functions and undefined results.
	auto message = CefProcessMessage::Create(kExecuteCppCallbackMessage);
	auto args = message->GetArgumentList();
	args->SetString(0, result);
	args->SetInt(1, cpp_callback_id);
	SendBridgeMessage(frame, PID_BROWSER, message);
	return true;
}

bool CefJSBridge::CallJSFunction(const CefString& js_function_name, const CefString& params, CefRefPtr<CefFrame> frame, CallJsFunctionCallback callback)
{
	if (!frame || !frame->IsValid())
	{
		return false;
	}

	auto it = browser_callback_.find(cpp_callback_id_);
	if (it == browser_callback_.cend())
	{
		browser_callback_.emplace(cpp_callback_id_, PendingJSCall{ frame->GetBrowser()->GetIdentifier(), frame->GetIdentifier(), callback });
		// 发送消息给 render 要求执行一个 js function
		CefRefPtr<CefProcessMessage> message = CefProcessMessage::Create(kCallJsFunctionMessage);
		CefRefPtr<CefListValue> args = message->GetArgumentList();
		args->SetString(0, js_function_name);
		args->SetString(1, params);
		args->SetInt(2, cpp_callback_id_++);
#ifndef NIM_CEF_MODERN
		args->SetString(3, std::to_wstring(frame->GetIdentifier()));
#endif

		SendBridgeMessage(frame, PID_RENDERER, message);

		return true;
	}

	return false;
}

bool CefJSBridge::ExecuteCppCallbackFunc(int cpp_callback_id, const CefString& json_string, CefRefPtr<CefFrame> frame)
{
	auto it = browser_callback_.find(cpp_callback_id);
	if (it != browser_callback_.cend())
	{
#ifdef NIM_CEF_MODERN
		if (!frame || it->second.frame_id != frame->GetIdentifier()) return false;
#endif
		auto callback = it->second.callback;
		if (callback)
		{
			nbase::ThreadManager::PostTask(kThreadUI, [=]() { callback(json_string); });
		}
		
		// 执行完成后从缓存中移除
		browser_callback_.erase(cpp_callback_id);
		return true;
	}

	return false;
}

void CefJSBridge::DiscardPendingCalls(int browser_id, const BridgeFrameId* frame_id)
{
	for (auto it = browser_callback_.begin(); it != browser_callback_.end(); ) {
		if (it->second.browser_id == browser_id && (!frame_id || it->second.frame_id == *frame_id))
			it = browser_callback_.erase(it);
		else
			++it;
	}
}

bool CefJSBridge::RegisterCppFunc(const CefString& function_name, CppFunction function, CefRefPtr<CefBrowser> browser, bool replace /*= false*/)
{
	auto key = std::make_pair(function_name, browser ? browser->GetIdentifier() : -1);
	if (replace) {
		browser_registered_function_[key] = function;
		return true;
	}
	return browser_registered_function_.emplace(key, function).second;
}

void CefJSBridge::UnRegisterCppFunc(const CefString& function_name, CefRefPtr<CefBrowser> browser)
{
	browser_registered_function_.erase(std::make_pair(function_name, browser ? browser->GetIdentifier() : -1));
}

bool CefJSBridge::ExecuteCppFunc(const CefString& function_name, const CefString& params, int js_callback_id, CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame)
{
	auto reply = [frame, js_callback_id](bool error, const std::string& result) {
		auto message = CefProcessMessage::Create(kExecuteJsCallbackMessage);
		auto args = message->GetArgumentList();
		args->SetInt(0, js_callback_id);
		args->SetBool(1, error);
		args->SetString(2, result);
		SendBridgeMessage(frame, PID_RENDERER, message);
	};

	auto it = browser_registered_function_.find(std::make_pair(function_name, browser->GetIdentifier()));
	if (it == browser_registered_function_.end())
		it = browser_registered_function_.find(std::make_pair(function_name, -1));
	if (it == browser_registered_function_.end()) {
		reply(true, R"({"message":"Function does not exist."})");
		return false;
	}

	auto function = it->second;
	function(params.ToString(), reply);
	return true;
}

}
