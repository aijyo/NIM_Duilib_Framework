#pragma once

#include "duilib/UIlib.h"
#include "../motion/motion.h"

namespace ui
{

// Place last in an overlay Box. XML children are laid out vertically in the panel.
class Drawer : public Box, private IUIMessageFilter
{
public:
	Drawer();
	Drawer(const Drawer&) = delete;
	~Drawer() override;

	bool Open();
	bool Close();
	bool IsOpen() const { return m_bOpen; }

	void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
	void SetPos(UiRect rc) override;
	void SetVisible_(bool bVisible) override;
	void SetInternVisible(bool bVisible) override;
	void SetEnabled(bool bEnabled) override;
	void SetWindow(Window* pWindow) override;
	void SetWindow(Window* pWindow, Box* pParent, bool bInit = true) override;
	Control* FindControl(FINDCONTROLPROC proc, LPVOID pData, UINT flags, CPoint scroll = CPoint()) override;

	bool Add(Control* pControl) override { return m_pPanel->Add(pControl); }
	bool AddAt(Control* pControl, std::size_t index) override { return m_pPanel->AddAt(pControl, index); }
	bool Remove(Control* pControl) override { return RemoveAt(GetItemIndex(pControl)); }
	bool RemoveAt(std::size_t index) override;
	void RemoveAll() override;
	Control* GetItemAt(std::size_t index) const override { return m_pPanel->GetItemAt(index); }
	int GetItemIndex(Control* pControl) const override { return m_pPanel->GetItemIndex(pControl); }
	bool SetItemIndex(Control* pControl, std::size_t index) override { return m_pPanel->SetItemIndex(pControl, index); }
	int GetCount() const override { return m_pPanel->GetCount(); }
	bool IsAutoDestroy() const override { return m_pPanel->IsAutoDestroy(); }
	void SetAutoDestroy(bool bAuto) override { m_pPanel->SetAutoDestroy(bAuto); }
	bool IsDelayedDestroy() const override { return m_pPanel->IsDelayedDestroy(); }
	void SetDelayedDestroy(bool bDelayed) override { m_pPanel->SetDelayedDestroy(bDelayed); }

private:
	LRESULT MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled) override;
	void AnimateTo(double target);
	void FinishClose(bool bRestoreFocus);
	void ArrangePanel();
	void MoveFocus(bool bForward);

	VBox* m_pPanel;
	Window* m_pFilterWindow = nullptr;
	Control* m_pPreviousFocus = nullptr;
	std::weak_ptr<nbase::WeakFlag> m_previousFocusFlag;
	MotionTimeline m_animation;
	std::wstring m_scrimColor;
	double m_progress = 0;
	int m_nPanelWidth = 320;
	int m_nDuration = 160;
	bool m_bLeft = false;
	bool m_bModal = true;
	bool m_bOpen = false;
	bool m_bOpenOnLayout = false;
};

} // namespace ui
