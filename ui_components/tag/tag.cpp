#include "stdafx.h"
#include "tag.h"
#include "../input_popup.h"

namespace ui
{

Tag::Tag()
{
	SetFixedHeight(26);
	SetFixedWidth(DUI_LENGTH_AUTO);
	SetAttribute(L"valign", L"center");
	SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	SetTextPadding(UiRect(6, 0, 6, 0));
	SetBorderRound(CSize(5, 5));
	SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
	SetSelectedStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
	SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
	SetSelectedTextColor(input_detail::SkinColor(input_detail::kWhite));
}

CSize Tag::EstimateSize(CSize available)
{
	CSize size = Control::EstimateSize(available);
	if (m_bClosable && GetFixedWidth() == DUI_LENGTH_AUTO)
		size.cx = (std::max)(size.cx, m_rcTextPadding.left + m_rcTextPadding.right);
	return size;
}

void Tag::Paint(IRenderContext* render, const UiRect& rect)
{
	input_detail::EnsurePalette();
	CheckBoxBox::Paint(render, rect);
}

void Tag::SetClosable(bool closable)
{
	if (m_bClosable == closable) return;
	m_bClosable = closable;
	if (closable && !m_pClose) {
		m_pClose = new Button;
		m_pClose->SetFixedWidth(18);
		m_pClose->SetFixedHeight(DUI_LENGTH_STRETCH);
		m_pClose->SetAttribute(L"halign", L"right");
		m_pClose->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		m_pClose->SetText(L"×");
		m_pClose->SetToolTipText(L"移除标签");
		m_pClose->SetCursorType(kCursorHand);
		m_pClose->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
		m_pClose->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kLine));
		m_pClose->SetBorderRound(CSize(4, 4));
		m_pClose->SetKeyboardEnabled(false); // Delete closes a focused tag.
		Add(m_pClose);
		if (!m_sCloseClass.empty()) input_detail::SetPartClass(m_pClose, this, m_sCloseClass);
		m_pClose->AttachClick([this](EventArgs*) { Close(); return true; });
	}
	m_rcTextPadding.right += (closable ? 1 : -1) * m_pClose->GetFixedWidth();
	m_pClose->SetVisible(closable);
	ArrangeAncestor();
	Invalidate();
}

void Tag::Close()
{
	if (!m_bClosable || !IsActivatable()) return;
	const auto alive = GetWeakFlag();
	SetVisible_(false);
	if (!alive.expired() && GetWindow()) GetWindow()->SendNotify(this, kEventNotify);
}

void Tag::Activate()
{
	if (m_bSelectable) CheckBoxBox::Activate();
	else ButtonBox::Activate();
}

void Tag::HandleMessage(EventArgs& event)
{
	if (event.Type == kEventKeyDown && event.wParam == VK_DELETE && m_bClosable && IsKeyboardEnabled()) {
		Close();
		return;
	}
	CheckBoxBox::HandleMessage(event);
}

void Tag::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"closable") SetClosable(value == L"true");
	else if (name == L"selectable") SetSelectable(value == L"true");
	else if (name == L"closebuttonclass") {
		m_sCloseClass = value;
		if (m_pClose) {
			const int previousWidth = m_pClose->GetFixedWidth();
			input_detail::SetPartClass(m_pClose, this, value);
			if (m_bClosable) m_rcTextPadding.right += m_pClose->GetFixedWidth() - previousWidth;
			ArrangeAncestor();
		}
	} else {
		CheckBoxBox::SetAttribute(name, value);
		if (name == L"textpadding" && m_bClosable)
			m_rcTextPadding.right += m_pClose->GetFixedWidth();
	}
}

} // namespace ui
