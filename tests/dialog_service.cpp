#include "ui_components/dialog_service/dialog_service.h"

#include <cstdio>
#include <cstdlib>

namespace
{
void Require(bool valid, const char* reason)
{
	if (!valid) {
		std::fprintf(stderr, "DialogService: %s\n", reason);
		std::exit(1);
	}
}

class DialogTestWindow : public ui::WindowImplBase
{
public:
	std::wstring GetWindowClassName() const override { return L"NimDialogServiceTest"; }
	std::wstring GetSkinFolder() override { return L""; }
	std::wstring GetSkinFile() override
	{
		return LR"(<Window size="440,300" shadowattached="false">
			<Class name="dialog_test_input" height="39"/>
			<Box>
				<Button name="origin" text="Show"/>
				<ContentDialogHost name="legacy"/>
				<DialogService name="dialogs" panelwidth="375" inputclass="dialog_test_input" primarytext="OK"/>
			</Box></Window>)";
	}
};

void Click(ui::Window* window, ui::Control* control)
{
	window->GetRoot()->SetPos(ui::UiRect(0, 0, 440, 300));
	const auto box = control->GetPosWithScrollOffset();
	const POINT point = { (box.left + box.right) / 2, (box.top + box.bottom) / 2 };
	Require(window->FindControl(point) == control, "visible action hit target");
	const LPARAM position = MAKELPARAM(point.x, point.y);
	window->SendMessage(WM_MOUSEMOVE, 0, position);
	window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, position);
	window->SendMessage(WM_LBUTTONUP, 0, position);
}
}

void RunDialogServiceTests()
{
	auto* window = new DialogTestWindow;
	HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
	auto* service = dynamic_cast<ui::DialogService*>(window->FindControl(L"dialogs"));
	ui::Control* origin = window->FindControl(L"origin");
	Require(hwnd && service && origin && service->GetCount() == 0, "XML service starts idle");
	origin->SetFocus();
	auto* legacy = dynamic_cast<ui::ContentDialogHost*>(window->FindControl(L"legacy"));
	int rejected = 0;
	Require(legacy && legacy->Show() && !service->Confirm(L"Wait", L"", [&](bool) { ++rejected; }),
		"existing window-local dialog rejects a new service request");
	Require(legacy->Close() && !rejected, "rejected request has no callback");
	std::string order;
	service->Confirm(L"Confirm", L"Continue?", [&](bool ok) {
		Require(ok, "primary confirms");
		order += 'A';
		service->Confirm(L"Last", L"Last queued item", [&](bool accepted) {
			Require(!accepted, "Escape cancels");
			order += 'D';
		});
	});
	Require(service->GetCount() == 1 && service->IsOpen(), "confirmation allocates only text");
	auto inputId = service->Input(L"Input", L"Title", L"old", [&](bool ok, const std::wstring& value) {
		Require(ok && value == L"new", "input callback receives validated value");
		order += 'B';
	}, [](const std::wstring& value) { return value == L"new" ? L"" : L"Invalid title"; });
	auto progressId = service->Progress(L"Progress", L"Updating tasks", [&](bool ok) {
		Require(ok, "progress completed");
		order += 'C';
	});
	auto skippedId = service->Input(L"Skip", L"", L"private", [&](bool ok, const std::wstring& value) {
		Require(!ok && value.empty(), "queued input cancellation has no submitted text");
		order += 'X';
	});
	Require(service->Cancel(skippedId) && !service->Cancel(skippedId), "queued cancel completes once");
	Require(service->UpdateProgress(progressId, 46) && !service->UpdateProgress(inputId, 80),
		"progress queued before display, other request kinds reject updates");
	Click(window, service->GetPrimaryButton());
	auto* input = dynamic_cast<ui::RichEdit*>(window->GetFocus());
	int height = 39;
	ui::DpiManager::GetInstance()->ScaleInt(height);
	Require(order == "XA" && input && input->GetText() == L"old" && input->GetFixedHeight() == height,
		"queued input focused, window-local class applied");
	Click(window, service->GetPrimaryButton());
	auto* error = dynamic_cast<ui::Label*>(service->GetItemAt(2));
	Require(order == "XA" && window->GetFocus() == input && error && error->IsVisible() &&
		error->GetText() == L"Invalid title", "invalid input retains focus and displays error");
	input->SetText(L"new");
	window->SendMessage(WM_KEYDOWN, VK_RETURN);
	Require(order == "XAB" && !service->GetPrimaryButton()->IsVisible(), "Enter accepts input and opens progress");
	auto* bar = dynamic_cast<ui::Progress*>(service->GetItemAt(service->GetCount() - 1));
	Require(bar && bar->GetValue() == 46 && service->UpdateProgress(progressId, 120) &&
		bar->GetValue() == 100, "progress retained while queued then clamped");
	Require(service->CompleteProgress(progressId) && !service->CompleteProgress(progressId), "complete exactly once");
	window->SendMessage(WM_KEYDOWN, VK_ESCAPE);
	Require(order == "XABCD" && !service->IsOpen() && window->GetFocus() == origin,
		"FIFO including reentrant request and original focus restoration");

	bool cancelled = false;
	progressId = service->Progress(L"Cancel", L"", [&](bool accepted) { cancelled = !accepted; });
	Click(window, service->GetCloseButton());
	Require(cancelled && !service->UpdateProgress(progressId, 1), "cancel button retires progress handle");
	ui::DialogService::RequestId validating = 0;
	int validationCancels = 0;
	validating = service->Input(L"Cancel during validation", L"", L"value",
		[&](bool accepted, const std::wstring&) { if (!accepted) ++validationCancels; },
		[&](const std::wstring&) {
			service->Cancel(validating);
			return L"";
		});
	window->SendMessage(WM_KEYDOWN, VK_RETURN);
	Require(validationCancels == 1 && !service->IsOpen(), "validator can cancel its own request");

	int abandoned = 0;
	service->Confirm(L"Destroy", L"", [&](bool) { ::DestroyWindow(hwnd); });
	service->Progress(L"Never shown", L"", [&](bool) { ++abandoned; });
	service->Close();
	Require(!::IsWindow(hwnd) && abandoned == 0, "owner teardown drops work without callbacks into destructing owner");
	std::puts("PASS: XML dialog service FIFO, reentrancy, input validation, cancellable progress and lifetime");
}
