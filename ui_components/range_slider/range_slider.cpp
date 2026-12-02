#include "stdafx.h"
#include "range_slider.h"

namespace ui
{
namespace
{
int ClampValue(long long nValue, int nMin, int nMax)
{
	return int((std::max)(static_cast<long long>(nMin), (std::min)(nValue, static_cast<long long>(nMax))));
}

int ScaleSize(int value)
{
	return DpiManager::GetInstance()->ScaleInt(value);
}

DWORD ResolveColor(const std::wstring& name, DWORD fallback)
{
	if (name.empty()) return fallback;
	if (name[0] != L'#') return GlobalManager::GetTextColor(name);
	if (name.size() != 7 && name.size() != 9) return fallback;
	wchar_t* end = NULL;
	DWORD value = wcstoul(name.c_str() + 1, &end, 16);
	if (*end != L'\0') return fallback;
	return name.size() == 7 ? (value | 0xff000000) : value;
}
}

RangeSlider::RangeSlider() :
	m_nMin(0), m_nMax(100), m_nLower(INT_MIN), m_nUpper(INT_MAX),
	m_nStep(1), m_nThumbSize(16), m_nTrackHeight(4),
	m_nDragOffset(0), m_nStartLower(0), m_nStartUpper(100),
	m_bUpperActive(false), m_bOverlapping(false)
{
	SetFixedHeight(28);
	SetCursorType(kCursorHand);
	SetReceivePointerMsg(true);
}

void RangeSlider::SetRange(int nMin, int nMax)
{
	m_nMin = nMin;
	m_nMax = (std::max)(nMin, nMax);
	Invalidate();
}

void RangeSlider::SetValues(int nLower, int nUpper)
{
	m_nUpper = ClampValue(nUpper, m_nMin, (std::max)(m_nMin, m_nMax));
	m_nLower = ClampValue(nLower, m_nMin, m_nUpper);
	Invalidate();
}

int RangeSlider::GetLowerValue() const
{
	return ClampValue(m_nLower, m_nMin, GetUpperValue());
}

int RangeSlider::GetUpperValue() const
{
	return ClampValue(m_nUpper, m_nMin, (std::max)(m_nMin, m_nMax));
}

void RangeSlider::SetChangeStep(int nStep)
{
	m_nStep = (std::max)(1, nStep);
}

void RangeSlider::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	// Resolve the bounds when read so the XML attributes can appear in any order.
	if (strName == L"min") m_nMin = _wtoi(strValue.c_str());
	else if (strName == L"max") m_nMax = _wtoi(strValue.c_str());
	else if (strName == L"lower") m_nLower = _wtoi(strValue.c_str());
	else if (strName == L"upper") m_nUpper = _wtoi(strValue.c_str());
	else if (strName == L"step") SetChangeStep(_wtoi(strValue.c_str()));
	else if (strName == L"thumbsize") m_nThumbSize = ClampValue(_wtoi(strValue.c_str()), 1, 32767);
	else if (strName == L"trackheight") m_nTrackHeight = ClampValue(_wtoi(strValue.c_str()), 1, 32767);
	else if (strName == L"trackcolor") m_sTrackColor = strValue;
	else if (strName == L"selectedcolor") m_sSelectedColor = strValue;
	else if (strName == L"thumbcolor") m_sThumbColor = strValue;
	else {
		Control::SetAttribute(strName, strValue);
		return;
	}
	Invalidate();
}

int RangeSlider::GetThumbSize() const
{
	return (std::max)(0, (std::min)(ScaleSize(m_nThumbSize),
		(std::min)(m_rcItem.GetHeight(), m_rcItem.GetWidth())));
}

int RangeSlider::GetThumbCenter(int nValue, int nSize) const
{
	const int nStart = m_rcItem.left + nSize / 2;
	const int nWidth = m_rcItem.GetWidth() - nSize;
	if (nWidth <= 0 || m_nMax <= m_nMin) return nStart;
	const long long nRange = static_cast<long long>(m_nMax) - m_nMin;
	return nStart + int(((static_cast<long long>(nValue) - m_nMin) * nWidth + nRange / 2) / nRange);
}

int RangeSlider::GetValueAt(int x, int nSize) const
{
	const int nWidth = m_rcItem.GetWidth() - nSize;
	const int nOffset = x - m_rcItem.left - nSize / 2;
	if (nWidth <= 0 || m_nMax <= m_nMin) return m_bUpperActive ? GetUpperValue() : GetLowerValue();
	if (nOffset <= 0) return m_nMin;
	if (nOffset >= nWidth) return m_nMax;

	const long long nRange = static_cast<long long>(m_nMax) - m_nMin;
	const long long nOffsetValue = (nRange * nOffset + nWidth / 2) / nWidth;
	const long long nPrevious = nOffsetValue / m_nStep * m_nStep;
	const long long nNext = (std::min)(nRange, nPrevious + m_nStep);
	return int(m_nMin + (nNext - nOffsetValue <= nOffsetValue - nPrevious ? nNext : nPrevious));
}

bool RangeSlider::MoveThumb(int nValue)
{
	const int nUpper = GetUpperValue();
	const int nLower = GetLowerValue();
	if (m_bUpperActive) {
		nValue = ClampValue(nValue, nLower, (std::max)(m_nMin, m_nMax));
		if (nValue == nUpper) return false;
		m_nUpper = nValue;
	}
	else {
		nValue = ClampValue(nValue, m_nMin, nUpper);
		if (nValue == nLower) return false;
		m_nLower = nValue;
	}
	Invalidate();
	return true;
}

void RangeSlider::NotifyRange(EventType type)
{
	if (m_pWindow) m_pWindow->SendNotify(this, type, GetLowerValue(), GetUpperValue());
}

void RangeSlider::HandleMessage(EventArgs& event)
{
	if (event.Type == kEventInternalKillFocus && IsMouseFocused()) {
		SetMouseFocused(false);
		Control::HandleMessage(event);
		if (m_nStartLower != GetLowerValue() || m_nStartUpper != GetUpperValue())
			NotifyRange(kEventValueChange);
		return;
	}
	if (!IsEnabled()) {
		SetMouseFocused(false);
		Control::HandleMessage(event);
		return;
	}
	if (event.Type == kEventKeyDown && IsKeyboardEnabled() && !IsMouseFocused()) {
		const int nValue = m_bUpperActive ? GetUpperValue() : GetLowerValue();
		const long long nOffset = static_cast<long long>(nValue) - m_nMin;
		int nTarget = nValue;
		switch (event.wParam) {
		case VK_SPACE:
			m_bUpperActive = !m_bUpperActive;
			Invalidate();
			return;
		case VK_LEFT: case VK_DOWN:
			if (nOffset > 0) nTarget = int(m_nMin + (nOffset - 1) / m_nStep * m_nStep);
			break;
		case VK_RIGHT: case VK_UP:
			nTarget = ClampValue(m_nMin + (nOffset / m_nStep + 1) * m_nStep, m_nMin, m_nMax);
			break;
		case VK_HOME: nTarget = m_nMin; break;
		case VK_END: nTarget = m_nMax; break;
		default: Control::HandleMessage(event); return;
		}
		if (MoveThumb(nTarget)) NotifyRange(kEventValueChange);
		return;
	}
	const bool bDown = event.Type == kEventMouseButtonDown || event.Type == kEventPointDown ||
		event.Type == kEventInternalDoubleClick;
	const bool bUp = event.Type == kEventMouseButtonUp || event.Type == kEventPointUp;
	const bool bMove = event.Type == kEventMouseMove || event.Type == kEventPointMove;
	if (!IsMouseEnabled() || (!bDown && !(IsMouseFocused() && (bMove || bUp)))) {
		Control::HandleMessage(event);
		return;
	}
	const int x = event.ptMouse.x + GetScrollOffset().x;
	const int nSize = GetThumbSize();
	if (bDown) {
		m_nStartLower = GetLowerValue();
		m_nStartUpper = GetUpperValue();
		const int nLeft = GetThumbCenter(m_nStartLower, nSize);
		const int nRight = GetThumbCenter(m_nStartUpper, nSize);
		const int nLeftDistance = abs(x - nLeft), nRightDistance = abs(x - nRight);
		if (nLeftDistance != nRightDistance) m_bUpperActive = nLeftDistance > nRightDistance;
		m_bOverlapping = nLeft == nRight;
		m_nDragOffset = x - (m_bUpperActive ? nRight : nLeft);
		if (abs(m_nDragOffset) > nSize / 2) m_nDragOffset = 0;
		SetMouseFocused(true);
		Invalidate();
	}
	const int nCenter = x - m_nDragOffset;
	if (m_bOverlapping) {
		const int nStart = GetThumbCenter(m_nStartLower, nSize);
		if (nCenter != nStart) {
			m_bUpperActive = nCenter > nStart;
			m_bOverlapping = false;
		}
	}
	const int nCurrent = m_bUpperActive ? GetUpperValue() : GetLowerValue();
	const bool bChanged = nCenter != GetThumbCenter(nCurrent, nSize) && MoveThumb(GetValueAt(nCenter, nSize));
	if (bUp) {
		SetMouseFocused(false);
		Invalidate();
		if (m_nStartLower != GetLowerValue() || m_nStartUpper != GetUpperValue())
			NotifyRange(kEventValueChange);
	}
	else if (bChanged) NotifyRange(kEventNotify);
}

void RangeSlider::PaintStatusImage(IRenderContext* pRender)
{
	Control::PaintStatusImage(pRender);
	const int nSize = GetThumbSize();
	if (!nSize) return;
	const DWORD dwTrack = ResolveColor(m_sTrackColor, 0xffcddbd3);
	const DWORD dwAccent = IsEnabled() ? ResolveColor(m_sSelectedColor, 0xff186653) : 0xff97a39d;
	const DWORD dwThumb = ResolveColor(m_sThumbColor, 0xffffffff);
	const int nLeft = GetThumbCenter(GetLowerValue(), nSize);
	const int nRight = GetThumbCenter(GetUpperValue(), nSize);
	const int y = m_rcItem.top + m_rcItem.GetHeight() / 2;
	const int h = (std::min)(nSize, ScaleSize(m_nTrackHeight));
	UiRect rcTrack(m_rcItem.left + nSize / 2, y - h / 2, m_rcItem.right - (nSize - nSize / 2), y - h / 2 + h);
	pRender->DrawColor(rcTrack, dwTrack);
	rcTrack.left = nLeft;
	rcTrack.right = nRight;
	if (nRight > nLeft) pRender->DrawColor(rcTrack, dwAccent);
	for (int i = 0; i < 2; ++i) {
		const bool bActive = i == 1;
		const int x = bActive == m_bUpperActive ? nRight : nLeft;
		UiRect rcThumb(x - nSize / 2, y - nSize / 2, x - nSize / 2 + nSize, y - nSize / 2 + nSize);
		pRender->FillEllipse(rcThumb, dwAccent);
		const int nBorder = ScaleSize(bActive && IsFocused() ? 4 : 2);
		if (2 * nBorder < nSize) {
			rcThumb.Deflate(nBorder, nBorder);
			pRender->FillEllipse(rcThumb, dwThumb);
		}
	}
}

}
