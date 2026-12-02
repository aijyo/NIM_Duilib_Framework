#include "stdafx.h"
#include "dialog_service.h"
#include "../input_popup.h"

namespace ui
{

DialogService::RequestId DialogService::Confirm(const std::wstring& title, const std::wstring& message,
	Completion completed)
{
	Request request(Kind::Confirm, title, message);
	request.completed = std::move(completed);
	return Enqueue(std::move(request));
}

DialogService::RequestId DialogService::Input(const std::wstring& title, const std::wstring& message,
	const std::wstring& initial, InputCompletion completed, InputValidator validator)
{
	Request request(Kind::Input, title, message);
	request.initial = initial;
	request.inputCompleted = std::move(completed);
	request.validator = std::move(validator);
	return Enqueue(std::move(request));
}

DialogService::RequestId DialogService::Progress(const std::wstring& title, const std::wstring& message,
	Completion completed)
{
	Request request(Kind::Progress, title, message);
	request.completed = std::move(completed);
	return Enqueue(std::move(request));
}

DialogService::RequestId DialogService::Enqueue(Request&& request)
{
	if (m_bDetaching || !GetWindow() || !GetWindow()->GetRoot() || !GetParent() ||
		!GetParent()->IsVisible() || !IsEnabled() || (!m_nActive && !m_bDispatching && !CanShow()))
		return 0;

	const RequestId id = ++m_nLastId;
	request.id = id;
	m_requests.push_back(std::move(request));
	ShowNext();
	return id;
}

DialogService::Queue::iterator DialogService::Find(RequestId id)
{
	return std::find_if(m_requests.begin(), m_requests.end(),
		[id](const Request& request) { return request.id == id; });
}

void DialogService::Prepare(Request& request)
{
	ContentDialogHost::SetAttribute(L"title", request.title);
	if (!m_pMessage) {
		m_pMessage = new Label;
		m_pMessage->SetFixedHeight(DUI_LENGTH_AUTO);
		m_pMessage->SetFixedWidth(DUI_LENGTH_STRETCH);
		m_pMessage->SetSingleLine(false);
		m_pMessage->SetTextStyle(DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		m_pMessage->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
		Add(m_pMessage);
		if (!m_sMessageClass.empty()) m_pMessage->SetClass(m_sMessageClass);
	}
	m_pMessage->SetText(request.message);
	m_pMessage->SetVisible(!request.message.empty());

	const bool input = request.type == Kind::Input;
	const bool progress = request.type == Kind::Progress;
	if (input && !m_pInput) {
		m_pInput = new RichEdit;
		m_pInput->SetFixedHeight(34);
		m_pInput->SetAttribute(L"multiline", L"false");
		m_pInput->SetAttribute(L"margin", L"0,6,0,0");
		m_pInput->SetAttribute(L"padding", L"6,3,6,3");
		m_pInput->SetBorderSize(1);
		m_pInput->SetBorderColor(input_detail::SkinColor(input_detail::kLine));
		m_pInput->SetSelAllOnFocus(true);
		m_pInput->SetNeedReturnMsg(true);
		Add(m_pInput);
		if (!m_sInputClass.empty()) m_pInput->SetClass(m_sInputClass);
		m_pInput->AttachReturn([this](EventArgs*) { Close(ContentDialogResult::Primary); return true; });
		m_pInput->AttachTextChange([this](EventArgs*) {
			if (m_pError) m_pError->SetVisible(false);
			return true;
		});
	}
	if (m_pInput) m_pInput->SetVisible(input);
	if (m_pError) m_pError->SetVisible(false);

	if (progress && !m_pProgress) {
		m_pProgress = new ui::Progress;
		m_pProgress->SetFixedHeight(12);
		m_pProgress->SetAttribute(L"margin", L"0,12,0,0");
		m_pProgress->SetBkColor(input_detail::SkinColor(input_detail::kMist));
		m_pProgress->SetProgressColor(input_detail::SkinColor(input_detail::kAccent));
		m_pProgress->SetKeyboardEnabled(false);
		Add(m_pProgress);
		if (!m_sProgressClass.empty()) m_pProgress->SetClass(m_sProgressClass);
	}
	if (m_pProgress) {
		m_pProgress->SetVisible(progress);
		if (progress) m_pProgress->SetValue(request.percent);
	}
	GetPrimaryButton()->SetVisible(!progress && !GetPrimaryButton()->GetText().empty());
	if (input) {
		// Setting RichEdit text can synchronously cancel this request or remove the service.
		std::wstring initial = std::move(request.initial);
		m_pInput->SetText(initial);
	}
}

void DialogService::ShowNext()
{
	if (m_bDispatching || m_nActive)
		return;
	m_bDispatching = true;
	auto alive = GetWeakFlag();
	while (!m_requests.empty() && !m_nActive) {
		const RequestId id = m_requests.front().id;
		m_nActive = id;
		m_bPreparing = true;
		Prepare(m_requests.front());
		if (alive.expired()) return;
		m_bPreparing = false;
		if (m_nActive != id) continue;
		const bool shown = Show([this, id](ContentDialogResult result) {
			if (m_nActive == id)
				Finish(m_requests.begin(), result == ContentDialogResult::Primary);
		});
		if (alive.expired()) return;
		if (!shown && m_nActive == id) {
			Finish(m_requests.begin(), false);
			if (alive.expired()) return;
		}
	}
	m_bDispatching = false;
}

void DialogService::Finish(Queue::iterator it, bool accepted)
{
	const bool active = it->id == m_nActive;
	Request request = std::move(*it);
	m_requests.erase(it);
	if (active) m_nActive = 0;
	const bool wasDispatching = m_bDispatching;
	m_bDispatching = true;
	auto alive = GetWeakFlag();
	if (request.inputCompleted) {
		std::wstring value;
		if (accepted && active) value = m_pInput->GetText();
		request.inputCompleted(accepted, value);
	} else if (request.completed) {
		request.completed(accepted);
	}
	if (alive.expired()) return;
	m_bDispatching = wasDispatching;
	ShowNext();
}

bool DialogService::Close(ContentDialogResult result)
{
	if (!m_nActive || !IsOpen())
		return ContentDialogHost::Close(result);
	auto& request = m_requests.front();
	if (result == ContentDialogResult::Primary && request.validator) {
		const RequestId id = request.id;
		auto alive = GetWeakFlag();
		auto validate = request.validator;
		const std::wstring error = validate(m_pInput->GetText());
		if (alive.expired() || m_nActive != id) return false;
		if (!error.empty()) {
			if (!m_pError) {
				m_pError = new Label;
				m_pError->SetFixedHeight(DUI_LENGTH_AUTO);
				m_pError->SetFixedWidth(DUI_LENGTH_STRETCH);
				m_pError->SetSingleLine(false);
				m_pError->SetTextStyle(DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
				m_pError->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#a23525"));
				Add(m_pError);
				if (!m_sErrorClass.empty()) m_pError->SetClass(m_sErrorClass);
			}
			m_pError->SetText(error);
			m_pError->SetVisible(true);
			m_pInput->SetFocus();
			return false;
		}
	}
	return ContentDialogHost::Close(result);
}

bool DialogService::UpdateProgress(RequestId id, int percent)
{
	auto it = Find(id);
	if (it == m_requests.end() || it->type != Kind::Progress) return false;
	it->percent = (std::max)(0, (std::min)(100, percent));
	if (id == m_nActive && m_pProgress && m_pProgress->GetValue() != it->percent)
		m_pProgress->SetValue(it->percent);
	return true;
}

bool DialogService::CompleteProgress(RequestId id)
{
	auto it = Find(id);
	if (it == m_requests.end() || it->type != Kind::Progress) return false;
	if (id == m_nActive && !m_bPreparing) return Close(ContentDialogResult::Primary);
	Finish(it, true);
	return true;
}

bool DialogService::Cancel(RequestId id)
{
	auto it = Find(id);
	if (it == m_requests.end()) return false;
	if (id == m_nActive && !m_bPreparing) return Close();
	Finish(it, false);
	return true;
}

void DialogService::SetVisible_(bool visible)
{
	if (!visible) Close();
	else ShowNext();
}

void DialogService::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	Control* part = nullptr;
	if (name == L"messageclass") { m_sMessageClass = value; part = m_pMessage; }
	else if (name == L"inputclass") { m_sInputClass = value; part = m_pInput; }
	else if (name == L"errorclass") { m_sErrorClass = value; part = m_pError; }
	else if (name == L"progressclass") { m_sProgressClass = value; part = m_pProgress; }
	else { ContentDialogHost::SetAttribute(name, value); return; }
	if (part && !value.empty()) part->SetClass(value);
}

void DialogService::Discard()
{
	m_bDetaching = true;
	m_nActive = 0;
	m_requests.clear();
	ContentDialogHost::Close();
}

void DialogService::SetWindow(Window* window, Box* parent, bool init)
{
	if (GetWindow() != window || GetParent() != parent) Discard();
	ContentDialogHost::SetWindow(window, parent, init);
	m_bDetaching = false;
}

void DialogService::SetWindow(Window* window)
{
	if (GetWindow() != window) Discard();
	PlaceHolder::SetWindow(window);
	m_bDetaching = false;
}

} // namespace ui
