#ifndef UI_COMPONENTS_BUSY_INDICATOR_BUSY_INDICATOR_H_
#define UI_COMPONENTS_BUSY_INDICATOR_BUSY_INDICATOR_H_

#pragma once

#include "duilib/UIlib.h"

namespace ui
{

// Place last in a Box that contains the controls covered by the indicator.
class BusyIndicator : public Control, private IUIMessageFilter
{
public:
	BusyIndicator();
	virtual ~BusyIndicator();
	BusyIndicator(const BusyIndicator&) = delete;
	BusyIndicator& operator=(const BusyIndicator&) = delete;

	bool IsBusy() const { return m_bVisible; }
	void SetBusy(bool bBusy) { SetVisible_(bBusy); }
	void SetBlockInput(bool bBlockInput) { SetMouseEnabled(bBlockInput); }
	virtual void SetMouseEnabled(bool bEnable = true) override;
	virtual void SetEnabled(bool bEnable = true) override;
	virtual UINT GetControlFlags() const override { return 0; }
	virtual void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
	virtual void SetWindow(Window* pWindow, Box* pParent, bool bInit = true) override;
	virtual void SetWindow(Window* pWindow) override;
	virtual void SetVisible_(bool bVisible) override;
	virtual void SetInternVisible(bool bVisible) override;

protected:
	virtual void PaintStatusImage(IRenderContext* pRender) override;

private:
	void UpdateActivity();
	void OnAnimationTick();
	UiRect GetRingRect(const UiRect& rcItem) const;
	virtual LRESULT MessageHandler(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) override;

	nbase::WeakCallbackFlag m_animationTimer;
	Window* m_pFilterWindow;
	std::wstring m_sRingColor;
	DWORD m_dwRingColor;
	int m_nRingSize;
	int m_nAngle;
	bool m_bAnimate;
};

}

#endif // UI_COMPONENTS_BUSY_INDICATOR_BUSY_INDICATOR_H_
