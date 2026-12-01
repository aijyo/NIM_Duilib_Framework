#include "stdafx.h"

namespace ui {

	NumberEdit::NumberEdit() : 
		RichEdit(), 
		m_bIntOnly(false),
		m_bAllowNegative(false)
	{
		m_bWantTab = false;
		m_lTwhStyle &= ~ES_MULTILINE;
	}

	bool NumberEdit::IsIntOnly()
	{
		return m_bIntOnly;
	}

	void NumberEdit::SetIntOnly(bool bIntOnly)
	{
		m_bIntOnly = bIntOnly;
	}

	bool NumberEdit::IsAllowNegative()
	{
		return m_bAllowNegative;
	}

	void NumberEdit::SetAllowNegative(bool bAllowNegative)
	{
		m_bAllowNegative = bAllowNegative;
	}

	void NumberEdit::SetText(const std::wstring & strText)
	{
		RichEdit::SetText(FilterNumberText(strText, m_bIntOnly, m_bAllowNegative, L"", 0));
	}

	void NumberEdit::OnChar(EventArgs& event)
	{
		//TAB
		if (::GetKeyState(VK_TAB) < 0) 
		{
			if (m_pWindow != NULL)
				m_pWindow->SendNotify((Control*)this, kEventTab);

			return;
		}

		if (event.wParam != VK_BACK) {
			const WPARAM key = event.wParam;
			if ((key < L'0' || key > L'9') && key != L'.' && key != L'-')
				return;

			size_t insertAt;
			std::wstring remaining = GetUnselectedNumberText(insertAt);
			// A typed decimal needs an existing integer. Pasting may supply a leading zero.
			if (key == L'.' && (remaining.empty() || remaining == L"-"))
				return;
			std::wstring input(1, static_cast<wchar_t>(key));
			if (FilterNumberText(input, m_bIntOnly, m_bAllowNegative, remaining, insertAt).empty())
				return;
		}

		TxSendMessage(WM_CHAR, event.wParam, event.lParam, NULL);
	}

	void NumberEdit::OnKeyDown(EventArgs & event)
	{
		if (!HandleNumberPaste(event, m_bIntOnly, m_bAllowNegative))
			RichEdit::OnKeyDown(event);
	}

	void NumberEdit::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
	{
		if (strName == _T("number")) {}
		else if (strName == _T("wanttab")) {}
		else if (strName == _T("multiline")) {}
		else if (strName == _T("intonly")) SetIntOnly(strValue == _T("true"));
		else if (strName == _T("allownegative")) SetAllowNegative(strValue == _T("true"));
		else RichEdit::SetAttribute(strName, strValue);
	}

} // namespace ui
