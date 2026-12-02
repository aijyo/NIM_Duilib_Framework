#ifndef UI_COMPONENTS_DIALOG_SERVICE_DIALOG_SERVICE_H_
#define UI_COMPONENTS_DIALOG_SERVICE_DIALOG_SERVICE_H_

#pragma once
#include "../content_dialog/content_dialog.h"
#include <list>

namespace ui
{

// Declare one service as the last child of the window's overlay Box.
// All calls and callbacks run on the UI thread. Destruction discards pending requests.
class DialogService : public ContentDialogHost
{
public:
	using RequestId = uint64_t;
	using Completion = std::function<void(bool)>;
	using InputCompletion = std::function<void(bool, const std::wstring&)>;
	using InputValidator = std::function<std::wstring(const std::wstring&)>;

	// A nonzero ID identifies this request until it completes or is cancelled.
	RequestId Confirm(const std::wstring& title, const std::wstring& message, Completion completed);
	RequestId Input(const std::wstring& title, const std::wstring& message,
		const std::wstring& initial, InputCompletion completed, InputValidator validator = {});
	RequestId Progress(const std::wstring& title, const std::wstring& message, Completion completed);
	bool UpdateProgress(RequestId id, int percent);
	bool CompleteProgress(RequestId id);
	bool Cancel(RequestId id);

	void SetVisible_(bool visible) override;
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;
	void SetWindow(Window* window) override;
	bool Close(ContentDialogResult result = ContentDialogResult::Close) override;

private:
	using ContentDialogHost::Show;
	enum class Kind { Confirm, Input, Progress };
	struct Request
	{
		Request(Kind type, const std::wstring& title, const std::wstring& message)
			: type(type), title(title), message(message) {}
		Kind type;
		std::wstring title, message, initial;
		Completion completed;
		InputCompletion inputCompleted;
		InputValidator validator;
		RequestId id = 0;
		int percent = 0;
	};
	using Queue = std::list<Request>;
	Queue::iterator Find(RequestId id);
	RequestId Enqueue(Request&& request);
	void ShowNext();
	void Prepare(Request& request);
	void Finish(Queue::iterator it, bool accepted);
	void Discard();

	Queue m_requests;
	RequestId m_nLastId = 0;
	RequestId m_nActive = 0;
	bool m_bPreparing = false;
	bool m_bDispatching = false;
	bool m_bDetaching = false;
	Label* m_pMessage = nullptr;
	RichEdit* m_pInput = nullptr;
	Label* m_pError = nullptr;
	ui::Progress* m_pProgress = nullptr;
	std::wstring m_sMessageClass, m_sInputClass, m_sErrorClass, m_sProgressClass;
};

} // namespace ui
#endif // UI_COMPONENTS_DIALOG_SERVICE_DIALOG_SERVICE_H_
