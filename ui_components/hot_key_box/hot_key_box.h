#ifndef UI_COMPONENTS_HOT_KEY_BOX_H_
#define UI_COMPONENTS_HOT_KEY_BOX_H_

#pragma once
#include "duilib/UIlib.h"

namespace ui
{

class HotKeyBox : public Label, private IUIMessageFilter
{
public:
	HotKeyBox();
	~HotKeyBox() override;
	HotKeyBox(const HotKeyBox&) = delete;
	HotKeyBox& operator=(const HotKeyBox&) = delete;

	const std::wstring& GetValue() const { return m_sValue; }
	UINT GetVirtualKey() const { return m_uKey; }
	UINT GetModifiers() const { return m_uModifiers; }
	bool MatchesKey(WPARAM virtualKey) const;
	static bool NormalizeValue(const std::wstring& text, std::wstring& canonical);
	static bool NormalizeValue(const std::wstring& text, std::wstring& canonical, bool allowMouse);
	bool SetValue(const std::wstring& value, bool notify = false);
	// Uppercase application settings format (e.g. CTRL+SHIFT+XBUTTON2, NUMPAD3).
	std::wstring GetStorageValue() const;
	bool SetStorageValue(const std::wstring& value, bool notify = false);
	void SetCaptureMouse(bool enabled) { m_bCaptureMouse = enabled; }
	bool IsCaptureMouse() const { return m_bCaptureMouse; }
	void Clear(bool notify = true);
	void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }

	void SetEnabled(bool enabled = true) override;
	void SetKeyboardEnabled(bool enabled = true) override;
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void Paint(IRenderContext* render, const UiRect& rect) override;
	void SetWindow(Window* window) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;

protected:
	void HandleMessage(EventArgs& event) override;
	void PaintBorder(IRenderContext* render) override;

private:
	void Commit(UINT key, UINT modifiers, bool notify);
	void UpdateRecording();
	void StopRecording();
	LRESULT MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled) override;

	Window* m_pFilterWindow = nullptr;
	UINT m_uKey = 0, m_uModifiers = 0, m_uPressed = 0;
	bool m_bPreview = false, m_bCaptureMouse = false;
	std::wstring m_sValue, m_sPrompt, m_sFocusColor;
};

} // namespace ui
#endif // UI_COMPONENTS_HOT_KEY_BOX_H_
