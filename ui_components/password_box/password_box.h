#ifndef UI_COMPONENTS_PASSWORD_BOX_PASSWORD_BOX_H_
#define UI_COMPONENTS_PASSWORD_BOX_PASSWORD_BOX_H_

#include "duilib/UIlib.h"

namespace ui
{
class PasswordBox : public HBox, private IUIMessageFilter
{
public:
	PasswordBox();
	~PasswordBox() override;
	PasswordBox(const PasswordBox&) = delete;
	PasswordBox& operator=(const PasswordBox&) = delete;

	std::wstring GetText() const;
	void SetText(const std::wstring& text);
	RichEdit* GetEditor() const;
	Button* GetRevealButton() const { return m_pRevealButton; }
	bool IsRevealed() const;
	void SetRevealed(bool revealed);
	void AttachTextChange(const EventCallback& callback) { OnEvent[kEventTextChange] += callback; }

	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void Paint(IRenderContext* render, const UiRect& rect) override;
	void SetFocus() override;
	UINT GetControlFlags() const override { return UIFLAG_DEFAULT; }
	void SetEnabled(bool enabled) override;
	void SetVisible(bool visible) override;
	void SetInternVisible(bool visible) override;
	void SetWindow(Window* window) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;

private:
	class Editor;
	void SetFilterWindow(Window* window);
	LRESULT MessageHandler(UINT message, WPARAM wParam, LPARAM lParam, BOOL& handled) override;
	Editor* m_pEdit;
	Button* m_pRevealButton;
	Window* m_pFilterWindow;
};
} // namespace ui

#endif // UI_COMPONENTS_PASSWORD_BOX_PASSWORD_BOX_H_
