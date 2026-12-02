#include "stdafx.h"
#include "busy_indicator.h"
#include <gdiplus.h>

namespace ui
{

BusyIndicator::BusyIndicator() :
	m_pFilterWindow(nullptr),
	m_dwRingColor(0xff186653),
	m_nRingSize(28),
	m_nAngle(0),
	m_bAnimate(true)
{
	SetNoFocus();
	SetVisible_(false);
}

BusyIndicator::~BusyIndicator()
{
	if (m_pFilterWindow)
		m_pFilterWindow->RemoveMessageFilter(this);
}

void BusyIndicator::SetMouseEnabled(bool bEnable)
{
	Control::SetMouseEnabled(bEnable);
	UpdateActivity();
}

void BusyIndicator::SetEnabled(bool bEnable)
{
	Control::SetEnabled(bEnable);
	UpdateActivity();
}

void BusyIndicator::UpdateActivity()
{
	Window* pWindow = IsVisible() && IsEnabled() && IsMouseEnabled() && GetParent() ? GetWindow() : nullptr;
	if (pWindow != m_pFilterWindow) {
		if (m_pFilterWindow)
			m_pFilterWindow->RemoveMessageFilter(this);
		m_pFilterWindow = pWindow;
		if (m_pFilterWindow)
			m_pFilterWindow->AddMessageFilter(this);
	}
	if (!IsVisible() || !GetWindow())
		m_animationTimer.Cancel();
}

void BusyIndicator::SetWindow(Window* pWindow, Box* pParent, bool bInit)
{
	Control::SetWindow(pWindow, pParent, bInit);
	UpdateActivity();
}

void BusyIndicator::SetWindow(Window* pWindow)
{
	Control::SetWindow(pWindow);
	UpdateActivity();
}

void BusyIndicator::SetVisible_(bool bVisible)
{
	if (m_bVisible == bVisible)
		return;
	Control::SetVisible_(bVisible);
	if (bVisible) {
		BOOL bAnimation = TRUE;
		m_bAnimate = !::SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &bAnimation, 0) || bAnimation;
	} else {
		m_nAngle = 0;
	}
	UpdateActivity();
}

void BusyIndicator::SetInternVisible(bool bVisible)
{
	Control::SetInternVisible(bVisible);
	UpdateActivity();
}

LRESULT BusyIndicator::MessageHandler(UINT uMsg, WPARAM wParam, LPARAM, BOOL& bHandled)
{
	// The normal hit test covers pointer input. Preserve keyboard navigation out of the region.
	bHandled = (uMsg == WM_CHAR || uMsg == WM_KEYDOWN || uMsg == WM_KEYUP) &&
		wParam != VK_TAB && IsChild(GetParent(), m_pFilterWindow->GetFocus());
	return 0;
}

UiRect BusyIndicator::GetRingRect(const UiRect& rcItem) const
{
	int nSide = m_nRingSize;
	DpiManager::GetInstance()->ScaleInt(nSide);
	nSide = (std::min)(nSide, (std::min)(rcItem.GetWidth(), rcItem.GetHeight()));
	int x = rcItem.left + (rcItem.GetWidth() - nSide) / 2;
	int y = rcItem.top + (rcItem.GetHeight() - nSide) / 2;
	return UiRect(x, y, x + nSide, y + nSide);
}

void BusyIndicator::OnAnimationTick()
{
	HWND hWnd = GetWindow()->GetHWND();
	if (!::IsWindowVisible(hWnd) || ::IsIconic(hWnd)) {
		m_animationTimer.Cancel();
		return;
	}
	m_nAngle = (m_nAngle + 24) % 360;
	SetCacheDirty(true);
	GetWindow()->Invalidate(GetRingRect(GetPosWithScrollOffset()));
}

void BusyIndicator::PaintStatusImage(IRenderContext* pRender)
{
	Control::PaintStatusImage(pRender);
	const UiRect rcRing = GetRingRect(m_rcItem);
	if (rcRing.GetWidth() < 2)
		return;
	if (m_bAnimate && GetWindow() && !m_animationTimer.HasUsed()) {
		TimerManager::GetInstance()->AddCancelableTimer(m_animationTimer.GetWeakFlag(),
			[this]() { OnAnimationTick(); }, 60, TimerManager::REPEAT_FOREVER);
	}
	const DWORD dwColor = m_sRingColor.empty() ? m_dwRingColor : GlobalManager::GetTextColor(m_sRingColor);
	const Gdiplus::REAL width = (std::max)(1.0f, rcRing.GetWidth() / 9.0f);
	const Gdiplus::REAL side = rcRing.GetWidth() - width;
	Gdiplus::Graphics graphics(pRender->GetDC());
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	Gdiplus::Pen pen(dwColor, width);
	graphics.DrawArc(&pen, rcRing.left + width / 2, rcRing.top + width / 2, side, side,
		static_cast<Gdiplus::REAL>(m_nAngle - 90), 270.0f);
}

void BusyIndicator::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	if (strName == L"busy") SetBusy(strValue == L"true");
	else if (strName == L"blockinput") SetBlockInput(strValue == L"true");
	else if (strName == L"ringcolor") {
		if (!strValue.empty() && strValue.front() == L'#') {
			if ((strValue.size() != 7 && strValue.size() != 9) ||
				strValue.find_first_not_of(L"0123456789abcdefABCDEF", 1) != std::wstring::npos)
				return;
			m_dwRingColor = wcstoul(strValue.c_str() + 1, nullptr, 16);
			if (strValue.size() == 7)
				m_dwRingColor |= 0xff000000;
			m_sRingColor.clear();
		} else {
			m_sRingColor = strValue;
			m_dwRingColor = 0xff186653;
		}
		Invalidate();
	} else if (strName == L"ringsize") {
		m_nRingSize = (std::max)(2, (std::min)(4096, _ttoi(strValue.c_str())));
		Invalidate();
	} else Control::SetAttribute(strName, strValue);
}

}
