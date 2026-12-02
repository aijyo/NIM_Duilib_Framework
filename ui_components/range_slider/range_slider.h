#ifndef UI_COMPONENTS_RANGE_SLIDER_RANGE_SLIDER_H_
#define UI_COMPONENTS_RANGE_SLIDER_RANGE_SLIDER_H_

#pragma once

#include "duilib/UIlib.h"

namespace ui
{

class RangeSlider : public Control
{
public:
	RangeSlider();
	void SetRange(int nMin, int nMax);
	void SetValues(int nLower, int nUpper);
	int GetLowerValue() const;
	int GetUpperValue() const;
	void SetChangeStep(int nStep);

	// During a drag, notify previews as values change. Commit once on release.
	void AttachRangeChanging(const EventCallback& callback) { OnEvent[kEventNotify] += callback; }
	void AttachValueChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

	virtual void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
	virtual void HandleMessage(EventArgs& event) override;

protected:
	virtual void PaintStatusImage(IRenderContext* pRender) override;

private:
	int GetThumbSize() const;
	int GetThumbCenter(int nValue, int nSize) const;
	int GetValueAt(int x, int nSize) const;
	bool MoveThumb(int nValue);
	void NotifyRange(EventType type);

	int m_nMin, m_nMax;
	int m_nLower, m_nUpper;
	int m_nStep, m_nThumbSize, m_nTrackHeight;
	int m_nDragOffset, m_nStartLower, m_nStartUpper;
	bool m_bUpperActive, m_bOverlapping;
	std::wstring m_sTrackColor, m_sSelectedColor, m_sThumbColor;
};

}

#endif // UI_COMPONENTS_RANGE_SLIDER_RANGE_SLIDER_H_
