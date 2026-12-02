#include "stdafx.h"
#include "drawer.h"
#include "../input_popup.h"
#include <cmath>

namespace ui
{
namespace
{
bool IsInside(Control* pControl, const Drawer* pDrawer)
{
	for (; pControl; pControl = pControl->GetParent()) {
		if (pControl == pDrawer)
			return true;
	}
	return false;
}

struct TabSearch
{
	Control* pCurrent;
	bool bForward;
	Control* pFirst = nullptr;
	Control* pLast = nullptr;
	bool bPassedCurrent = false;

	TabSearch(Control* pFocus, bool forward) : pCurrent(pFocus), bForward(forward) {}
};

Control* CALLBACK FindTabStop(Control* pControl, LPVOID pData)
{
	TabSearch& search = *static_cast<TabSearch*>(pData);
	if (pControl == search.pCurrent) {
		search.bPassedCurrent = true;
		if (!search.bForward && search.pLast)
			return search.pLast;
	}
	if (!(pControl->GetControlFlags() & UIFLAG_TABSTOP) || !pControl->IsKeyboardEnabled() ||
		typeid(*pControl) == typeid(Control) || typeid(*pControl) == typeid(Label))
		return nullptr;

	if (!search.pFirst)
		search.pFirst = pControl;
	search.pLast = pControl;
	if (search.bForward && search.bPassedCurrent && pControl != search.pCurrent)
		return pControl;
	return nullptr;
}
}

Drawer::Drawer() : m_pPanel(new VBox), m_scrimColor(input_detail::SkinColor(L"#69000000"))
{
	SetBkColor(m_scrimColor);
	m_pPanel->SetBkColor(input_detail::SkinColor(L"#ffffff"));
	Box::Add(m_pPanel);
	Box::SetVisible_(false);
}

Drawer::~Drawer()
{
	m_animation.Cancel();
	if (m_pFilterWindow)
		m_pFilterWindow->RemoveMessageFilter(this);
	if (!IsAutoDestroy())
		RemoveAll();
}

bool Drawer::RemoveAt(std::size_t index)
{
	Control* pChild = GetItemAt(index);
	if (!pChild)
		return false;
	if (!IsAutoDestroy()) {
		pChild->SetWindow(nullptr, nullptr, false);
		pChild->SetInternVisible(true);
	}
	return m_pPanel->RemoveAt(index);
}

void Drawer::RemoveAll()
{
	if (!IsAutoDestroy()) {
		for (int i = 0; i < GetCount(); ++i) {
			Control* pChild = GetItemAt(i);
			pChild->SetWindow(nullptr, nullptr, false);
			pChild->SetInternVisible(true);
		}
	}
	m_pPanel->RemoveAll();
}

bool Drawer::Open()
{
	Window* pWindow = GetWindow();
	if (m_bOpen || !pWindow || !pWindow->GetRoot() || !GetParent() ||
		!GetParent()->IsVisible() || !IsEnabled())
		return false;

	m_bOpenOnLayout = false;
	m_bOpen = true;
	if (!m_pFilterWindow) {
		m_pPreviousFocus = pWindow->GetFocus();
		if (m_pPreviousFocus)
			m_previousFocusFlag = m_pPreviousFocus->GetWeakFlag();
		m_pFilterWindow = pWindow;
		pWindow->AddMessageFilter(this);
		Box::SetVisible_(true);
	}
	AnimateTo(1);
	MoveFocus(true);
	return true;
}

bool Drawer::Close()
{
	if (!m_bOpen)
		return false;
	m_bOpen = false;
	AnimateTo(0);
	return true;
}

void Drawer::FinishClose(bool bRestoreFocus)
{
	m_animation.Cancel();
	m_progress = 0;
	m_bOpen = false;
	m_bOpenOnLayout = false;
	Window* pWindow = m_pFilterWindow;
	if (pWindow) {
		pWindow->RemoveMessageFilter(this);
		m_pFilterWindow = nullptr;
	}
	Control* pPrevious = m_pPreviousFocus;
	auto previousFlag = m_previousFocusFlag;
	m_pPreviousFocus = nullptr;
	m_previousFocusFlag.reset();

	// A modeless drawer may have already given focus back to the page.
	bRestoreFocus = bRestoreFocus && pWindow && IsInside(pWindow->GetFocus(), this);
	auto self = GetWeakFlag();
	Box::SetVisible_(false);
	if (bRestoreFocus && !self.expired() && !m_bOpen && !previousFlag.expired() &&
		pPrevious->GetWindow() == pWindow && pPrevious->IsVisible() && pPrevious->IsEnabled())
		pPrevious->SetFocus();
}

void Drawer::AnimateTo(double target)
{
	const double start = m_progress;
	BOOL enabled = TRUE;
	::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
	int duration = enabled ? static_cast<int>(m_nDuration * std::abs(target - start)) : 0;
	m_animation.Play(duration, MotionEasing::EaseOut, [this, start, target](double t) {
		m_progress = start + (target - start) * t;
		ArrangePanel();
	}, [this]() {
		if (!m_bOpen)
			FinishClose(true);
	});
}

void Drawer::ArrangePanel()
{
	UiRect rc = GetPos();
	int width = (std::min)(input_detail::Scaled(m_nPanelWidth), rc.GetWidth());
	int revealed = static_cast<int>(std::lround(width * m_progress));
	if (m_bLeft) {
		rc.right = rc.left + revealed;
		rc.left = rc.right - width;
	} else {
		rc.left = rc.right - revealed;
		rc.right = rc.left + width;
	}
	m_pPanel->SetPos(rc);
}

void Drawer::SetPos(UiRect rc)
{
	Control::SetPos(rc);
	ArrangePanel();
	if (m_bOpenOnLayout)
		Open();
}

Control* Drawer::FindControl(FINDCONTROLPROC proc, LPVOID pData, UINT flags, CPoint scroll)
{
	if (!m_bModal && (flags & UIFIND_HITTEST) &&
		!m_pPanel->GetPos().IsPointIn(*static_cast<POINT*>(pData)))
		return nullptr;
	return Box::FindControl(proc, pData, flags, scroll);
}

void Drawer::MoveFocus(bool bForward)
{
	TabSearch search(GetWindow()->GetFocus(), bForward);
	Control* pNext = m_pPanel->FindControl(FindTabStop, &search,
		UIFIND_VISIBLE | UIFIND_ENABLED | UIFIND_ME_FIRST);
	if (!pNext)
		pNext = bForward ? search.pFirst : search.pLast;
	(pNext ? pNext : this)->SetFocus();
}

LRESULT Drawer::MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled)
{
	handled = FALSE;
	if (msg == WM_KEYDOWN && key == VK_ESCAPE &&
		(m_bModal || IsInside(GetWindow()->GetFocus(), this))) {
		handled = TRUE;
		Close();
	} else if (m_bModal && msg == WM_KEYDOWN && key == VK_TAB) {
		handled = TRUE;
		MoveFocus(::GetKeyState(VK_SHIFT) >= 0);
	} else if (m_bModal && (msg == WM_CHAR || msg == WM_KEYUP) && key == VK_TAB) {
		handled = TRUE;
	} else if (m_bModal && (msg == WM_LBUTTONDOWN || msg == WM_MOUSEWHEEL)) {
		POINT pt = {static_cast<short>(LOWORD(data)), static_cast<short>(HIWORD(data))};
		if (msg == WM_MOUSEWHEEL)
			::ScreenToClient(GetWindow()->GetHWND(), &pt);
		if (GetPos().IsPointIn(pt) && !m_pPanel->GetPos().IsPointIn(pt)) {
			handled = TRUE;
			if (msg == WM_LBUTTONDOWN)
				Close();
		}
	}
	return 0;
}

void Drawer::SetVisible_(bool bVisible)
{
	if (!bVisible) {
		FinishClose(true);
	} else if (!m_bOpen && !Open()) {
		// The XML builder sets attributes before attaching the root to its window.
		m_bOpenOnLayout = true;
		Box::SetVisible_(true);
	}
}

void Drawer::SetInternVisible(bool bVisible)
{
	if (!bVisible && m_pFilterWindow)
		FinishClose(true);
	Box::SetInternVisible(bVisible);
}

void Drawer::SetEnabled(bool bEnabled)
{
	if (!bEnabled && m_pFilterWindow)
		FinishClose(true);
	Box::SetEnabled(bEnabled);
}

void Drawer::SetWindow(Window* pWindow)
{
	if (m_pFilterWindow && pWindow != m_pFilterWindow)
		FinishClose(false);
	PlaceHolder::SetWindow(pWindow);
}

void Drawer::SetWindow(Window* pWindow, Box* pParent, bool bInit)
{
	if (m_pFilterWindow && (pWindow != m_pFilterWindow || pParent != GetParent()))
		FinishClose(false);
	Box::SetWindow(pWindow, pParent, bInit);
}

void Drawer::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	if (strName == L"placement") {
		m_bLeft = strValue == L"left";
		Arrange();
	} else if (strName == L"panelwidth") {
		m_nPanelWidth = (std::max)(1, _wtoi(strValue.c_str()));
		Arrange();
	} else if (strName == L"panelclass") {
		input_detail::SetPartClass(m_pPanel, this, strValue);
	} else if (strName == L"duration") {
		m_nDuration = (std::max)(0, _wtoi(strValue.c_str()));
	} else if (strName == L"scrimcolor") {
		m_scrimColor = input_detail::SkinColor(strValue);
		if (m_bModal)
			SetBkColor(m_scrimColor);
	} else if (strName == L"modal") {
		m_bModal = strValue == L"true";
		SetBkColor(m_bModal ? m_scrimColor : L"");
	} else if (strName == L"open") {
		if (strValue == L"true") SetVisible_(true);
		else if (m_bOpen) Close();
		else if (m_bOpenOnLayout) SetVisible_(false);
	} else {
		Box::SetAttribute(strName, strValue);
	}
}

} // namespace ui
