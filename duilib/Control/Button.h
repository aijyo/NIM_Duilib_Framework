#ifndef UI_CONTROL_BUTTON_H_
#define UI_CONTROL_BUTTON_H_

#pragma once
#include "../Animation/ButtonAttention.h"

namespace ui
{
template<typename InheritType = Control>
class UILIB_API ButtonTemplate : public LabelTemplate<InheritType>
{
public:
	ButtonTemplate();
	ButtonTemplate(const ButtonTemplate& other);

	// Request one reminder when the button is next painted. Passing true again keeps its current rhythm.
	// Activation, hiding, disabling, or SetAttention(false) dismisses the reminder.
	void SetAttention(bool requested);
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void AlphaPaint(IRenderContext* render, const UiRect& paint) override;
	void SetVisible_(bool visible) override;
	void SetInternVisible(bool visible) override;
	void SetEnabled(bool enabled) override;
	void SetPos(UiRect rect) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;
	void SetWindow(Window* window) override;

	/// 重写父类方法，提供个性化功能，请参考父类声明
	virtual void Activate() override;
	virtual void HandleMessage(EventArgs& event) override;
	virtual UINT GetControlFlags() const override;

	/**
	 * @brief 绑定鼠标点击处理函数
	 * @param[in] callback 要绑定的回调函数
	 * @return 无
	 */
	void AttachClick(const EventCallback& callback)	{ this->OnEvent[kEventClick] += callback;	}
private:
	std::unique_ptr<ButtonAttention> attention_;
};

template<typename InheritType>
UINT ui::ButtonTemplate<InheritType>::GetControlFlags() const
{
	return this->IsKeyboardEnabled() && this->IsEnabled() ? UIFLAG_TABSTOP : UIFLAG_DEFAULT;
}

template<typename InheritType>
ButtonTemplate<InheritType>::ButtonTemplate()
{
	this->m_uTextStyle = DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS | DT_NOCLIP | DT_SINGLELINE;
}

template<typename InheritType>
ButtonTemplate<InheritType>::ButtonTemplate(const ButtonTemplate& other)
	: LabelTemplate<InheritType>(other)
{
	if (other.attention_) attention_.reset(new ButtonAttention);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetAttention(bool requested)
{
	if (requested == static_cast<bool>(attention_)) return;
	if (requested) {
		attention_.reset(new ButtonAttention);
		this->Invalidate();
	} else {
		attention_->Invalidate(*this);
		attention_.reset();
	}
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"attention") SetAttention(value == L"true");
	else __super::SetAttribute(name, value);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::AlphaPaint(IRenderContext* render, const UiRect& paint)
{
	if (attention_) attention_->Paint(*this, render, paint);
	__super::AlphaPaint(render, paint);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetVisible_(bool visible)
{
	if (!visible && attention_ && attention_->HasStarted()) SetAttention(false);
	__super::SetVisible_(visible);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetInternVisible(bool visible)
{
	if (!visible && attention_ && attention_->HasStarted()) SetAttention(false);
	__super::SetInternVisible(visible);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetEnabled(bool enabled)
{
	if (!enabled && attention_ && attention_->HasStarted()) SetAttention(false);
	__super::SetEnabled(enabled);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetPos(UiRect rect)
{
	// Repaint both positions if layout moves a visible halo between frames.
	if (attention_) attention_->Invalidate(*this, &rect);
	__super::SetPos(rect);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetWindow(Window* window, Box* parent, bool init)
{
	if (this->GetWindow() && this->GetWindow() != window) SetAttention(false);
	__super::SetWindow(window, parent, init);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::SetWindow(Window* window)
{
	if (this->GetWindow() && this->GetWindow() != window) SetAttention(false);
	PlaceHolder::SetWindow(window);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::HandleMessage(EventArgs& event)
{
	if (!this->IsMouseEnabled() && event.Type > kEventMouseBegin && event.Type < kEventMouseEnd) {
		if (this->m_pParent != NULL) this->m_pParent->HandleMessageTemplate(event);
		else __super::HandleMessage(event);
		return;
	}
	if (event.Type == kEventKeyDown)
	{
		if (this->IsKeyboardEnabled()) {
			if (event.chKey == VK_SPACE || event.chKey == VK_RETURN) {
				Activate();
				return;
			}
		}
	}
	if (event.Type == kEventInternalMenu)
	{
		if (this->IsContextMenuUsed()) {
			this->m_pWindow->SendNotify(this, kEventMouseMenu, event.wParam, event.lParam);
		}
		return;
	}

	__super::HandleMessage(event);
}

template<typename InheritType>
void ButtonTemplate<InheritType>::Activate()
{
	if (!this->IsActivatable()) return;
	SetAttention(false);
	if (this->m_pWindow != NULL) this->m_pWindow->SendNotify(this, kEventClick);
}

typedef ButtonTemplate<Control> Button;
typedef ButtonTemplate<Box> ButtonBox;

}	// namespace ui

#endif // UI_CONTROL_BUTTON_H_