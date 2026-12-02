#include "stdafx.h"
#include "password_box.h"
#include "../input_popup.h"

namespace ui
{
namespace
{
const wchar_t kShowText[] = L"\u663e\u793a";
const wchar_t kHideText[] = L"\u9690\u85cf";
}

class PasswordBox::Editor : public RichEdit
{
public:
	std::wstring GetValue() const
	{
		if (!m_pTwh) return m_sText;
		const long length = GetTextLength();
		if (length <= 0) return {};
		std::wstring text(length + 1, L'\0');
		GETTEXTEX request = { static_cast<DWORD>(text.size() * sizeof(wchar_t)), GT_DEFAULT, 1200 };
		LRESULT copied = 0;
		TxSendMessage(EM_GETTEXTEX, reinterpret_cast<WPARAM>(&request),
			reinterpret_cast<LPARAM>(&text[0]), &copied);
		text.resize(static_cast<size_t>(copied));
		return text;
	}

	void SetText(const std::wstring& text) override
	{
		if (!m_pTwh) {
			ClearInitialText();
			RichEdit::SetText(text);
			return;
		}
		EmptyUndoBuffer();
		SetSel(0, -1);
		ReplaceSel(text, false);
	}

	~Editor() override { ClearInitialText(); }

	// Revealing changes presentation only. Preserve password-field clipboard
	// behavior for both native edit commands and keyboard accelerators.
	HRESULT TxSendMessage(UINT msg, WPARAM key, LPARAM flags, LRESULT* result) const override
	{
		const bool copyKey = msg == WM_KEYDOWN && (::GetKeyState(VK_CONTROL) < 0) &&
			(key == 'C' || key == 'X' || key == VK_INSERT);
		const bool cutKey = msg == WM_KEYDOWN && key == VK_DELETE && (::GetKeyState(VK_SHIFT) < 0);
		if (msg == WM_COPY || msg == WM_CUT || copyKey || cutKey ||
			(msg == WM_CHAR && (key == 3 || key == 24))) {
			if (result) *result = 0;
			return S_OK;
		}
		return RichEdit::TxSendMessage(msg, key, flags, result);
	}

protected:
	void DoInit() override
	{
		RichEdit::DoInit();
		if (m_pTwh) ClearInitialText();
	}

private:
	void ClearInitialText()
	{
		if (!m_sText.empty()) {
			::SecureZeroMemory(&m_sText[0], m_sText.size() * sizeof(wchar_t));
			std::wstring().swap(m_sText);
		}
	}
};

PasswordBox::PasswordBox() :
	m_pEdit(new Editor), m_pRevealButton(new Button), m_pFilterWindow(nullptr)
{
	input_detail::ConfigureField(m_pEdit, m_pRevealButton, this);
	m_pEdit->SetAttribute(L"password", L"true");
	m_pRevealButton->SetFixedWidth(54);
	m_pRevealButton->SetNoFocus();
	m_pRevealButton->SetKeyboardEnabled(false);
	m_pRevealButton->SetText(kShowText);
	m_pRevealButton->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
	m_pRevealButton->AttachClick([this](EventArgs*) {
		SetRevealed(!IsRevealed());
		return true;
	});
	m_pEdit->AttachSetFocus([this](EventArgs*) {
		SetFilterWindow(GetWindow());
		return true;
	});
	m_pEdit->AttachKillFocus([this](EventArgs*) {
		SetRevealed(false);
		SetFilterWindow(nullptr);
		return true;
	});
	m_pEdit->AttachTextChange([this](EventArgs*) {
		if (GetWindow()) GetWindow()->SendNotify(this, kEventTextChange);
		return true;
	});
}

void PasswordBox::Paint(IRenderContext* render, const UiRect& rect)
{
	input_detail::EnsurePalette();
	HBox::Paint(render, rect);
}

PasswordBox::~PasswordBox()
{
	SetFilterWindow(nullptr);
}

std::wstring PasswordBox::GetText() const { return m_pEdit->GetValue(); }
void PasswordBox::SetText(const std::wstring& text) { m_pEdit->SetText(text); }
RichEdit* PasswordBox::GetEditor() const { return m_pEdit; }
bool PasswordBox::IsRevealed() const { return !m_pEdit->IsPassword(); }

void PasswordBox::SetRevealed(bool revealed)
{
	if (revealed == IsRevealed()) return;
	if (revealed && (!IsEnabled() || !IsVisible() || !GetWindow())) return;
	if (revealed) SetFocus();
	m_pEdit->SetPassword(!revealed);
	m_pRevealButton->SetText(revealed ? kHideText : kShowText);
	m_pEdit->Invalidate();
}

void PasswordBox::SetFocus()
{
	if (IsEnabled() && IsVisible()) m_pEdit->SetFocus();
}

void PasswordBox::SetEnabled(bool enabled)
{
	if (!enabled) SetRevealed(false);
	HBox::SetEnabled(enabled);
}

void PasswordBox::SetVisible(bool visible)
{
	if (!visible) SetRevealed(false);
	HBox::SetVisible(visible);
}

void PasswordBox::SetInternVisible(bool visible)
{
	if (!visible) SetRevealed(false);
	HBox::SetInternVisible(visible);
}

void PasswordBox::SetWindow(Window* window)
{
	if (GetWindow() != window) {
		SetRevealed(false);
		SetFilterWindow(nullptr);
	}
	PlaceHolder::SetWindow(window);
}

void PasswordBox::SetWindow(Window* window, Box* parent, bool init)
{
	if (!parent || GetWindow() != window) {
		SetRevealed(false);
		SetFilterWindow(nullptr);
	}
	HBox::SetWindow(window, parent, init);
}

void PasswordBox::SetFilterWindow(Window* window)
{
	if (m_pFilterWindow == window) return;
	if (m_pFilterWindow) m_pFilterWindow->RemoveMessageFilter(this);
	m_pFilterWindow = window;
	if (window) window->AddMessageFilter(this);
}

LRESULT PasswordBox::MessageHandler(UINT message, WPARAM wParam, LPARAM lParam, BOOL& handled)
{
	if (message == WM_KILLFOCUS || (message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) ||
		(message == WM_SHOWWINDOW && !wParam)) {
		SetRevealed(false);
	}
	else if ((message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) && wParam == VK_F8 &&
		(lParam & (1L << 29)) && IsVisible() && IsEnabled()) {
		if (message == WM_SYSKEYDOWN && !(lParam & (1L << 30))) SetRevealed(!IsRevealed());
		handled = TRUE;
	}
	return 0;
}

void PasswordBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"value") SetText(value);
	else if (name == L"prompttext") m_pEdit->SetAttribute(name, value);
	else if (name == L"maxlength") m_pEdit->SetLimitText(_wtoi(value.c_str()));
	else if (name == L"editclass") {
		input_detail::SetPartClass(m_pEdit, this, value);
		m_pEdit->SetAttribute(L"password", L"true");
		m_pEdit->SetPassword(true);
		m_pRevealButton->SetText(kShowText);
	}
	else if (name == L"buttonclass") {
		input_detail::SetPartClass(m_pRevealButton, this, value);
		m_pRevealButton->SetKeyboardEnabled(false);
	}
	else if (name == L"buttonwidth") m_pRevealButton->SetAttribute(L"width", value);
	else HBox::SetAttribute(name, value);
}
} // namespace ui
