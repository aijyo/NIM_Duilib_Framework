#ifndef UI_COMPONENTS_COLOR_PICKER_COLOR_PICKER_H_
#define UI_COMPONENTS_COLOR_PICKER_COLOR_PICKER_H_
#pragma once

#include "duilib/UIlib.h"

namespace ui
{

class ColorPicker : public Button
{
public:
	ColorPicker();
	~ColorPicker() override;
	ColorPicker(const ColorPicker&) = delete;

	DWORD GetColor() const { return m_dwColor; }
	void SetColor(DWORD color, bool notify = false);
	static bool ParseColor(const std::wstring& text, DWORD& color);
	static std::wstring FormatColor(DWORD color);
	void AttachValueChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

	bool Open();
	void Close();
	HWND GetPopupHWND() const;
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void SetVisible_(bool visible) override;
	void SetInternVisible(bool visible) override;
	void SetEnabled(bool enabled) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;
	using Button::SetWindow;

protected:
	void PaintText(IRenderContext* render) override;

private:
	struct Popup;
	void BuildPopup();
	void SetDraft(DWORD color, bool updateText);
	void Confirm();
	DWORD m_dwColor;
	std::wstring m_sPalette, m_sPopupClass, m_sButtonClass;
	std::unique_ptr<Popup> m_popup;
};

}

#endif
