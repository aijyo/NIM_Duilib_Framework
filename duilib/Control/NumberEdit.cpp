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

		if (event.wParam < '0' || event.wParam > '9') //输入的是非数字
		{
			if (event.wParam == 46) //输入的是小数点
			{
				if (m_bIntOnly) //如果仅支持整数
				{
					return;
				}
				else
				{
					if (GetTextLength() == 0) 
					{
						return;
					}
					else if (GetText().find('.') != -1) 
					{
						return;
					}
					else if ((GetTextLength() == 1) && (GetText().find('-') == 0)) 
					{
						return;
					}
				}
			}
			else if (event.wParam == 45) //输入的是减号
			{
				if (!m_bAllowNegative) //如果不允许负数
				{
					return;
				}
				else
				{
					if (GetTextLength() > 0) 
					{
						return;
					}
					else if (GetText().find('-') != -1) 
					{
						return;
					}
				}
			}
			else
			{
				return;
			}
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
