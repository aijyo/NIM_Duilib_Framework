#ifndef UI_COMPONENTS_TAG_TAG_H_
#define UI_COMPONENTS_TAG_TAG_H_

#pragma once
#include "duilib/UIlib.h"

namespace ui
{

class Tag : public CheckBoxBox
{
public:
	Tag();
	Tag(const Tag&) = delete;
	void SetClosable(bool closable);
	bool IsClosable() const { return m_bClosable; }
	void SetSelectable(bool selectable) { m_bSelectable = selectable; }
	bool IsSelectable() const { return m_bSelectable; }
	void Close();
	void AttachClose(const EventCallback& callback) { OnEvent[kEventNotify] += callback; }

	void Activate() override;
	void HandleMessage(EventArgs& event) override;
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	CSize EstimateSize(CSize available) override;
	void Paint(IRenderContext* render, const UiRect& rect) override;

private:
	Button* m_pClose = nullptr;
	bool m_bClosable = false;
	bool m_bSelectable = false;
	std::wstring m_sCloseClass;
};

} // namespace ui
#endif
