#ifndef UI_COMPONENTS_DATE_TIME_PICKER_H_
#define UI_COMPONENTS_DATE_TIME_PICKER_H_

#pragma once

#include "duilib/UIlib.h"
#include <memory>

namespace ui
{

class Calendar;
class Flyout;
class SpinBox;

// Local wall time. The canonical value is yyyy-MM-dd HH:mm:ss, or empty.
class DateTimePicker : public HBox
{
public:
	DateTimePicker();
	~DateTimePicker() override;
	DateTimePicker(const DateTimePicker&) = delete;
	DateTimePicker& operator=(const DateTimePicker&) = delete;

	const std::wstring& GetValue() const { return m_sValue; }
	bool SetValue(const std::wstring& value, bool notify = true);
	bool SetRange(const std::wstring& minimum, const std::wstring& maximum);
	RichEdit* GetEditor() const { return m_pEdit; }
	bool CommitEdit();
	bool NormalizeValue(const std::wstring& value, std::wstring& normalized) const;
	void OpenDropDown();
	void CloseDropDown();
	bool IsDropDownOpen() const;
	HWND GetPopupHWND() const;
	void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;
	void SetVisible_(bool visible) override;
	void SetInternVisible(bool visible) override;
	void SetEnabled(bool enabled) override;
	void SetWindow(Window* window, Box* parent, bool init = true) override;
	using HBox::SetWindow;

private:
	void CreatePanel();
	void ResetDraft();
	void ApplyDraft();
	bool InBounds(const std::wstring& value) const;

	RichEdit* m_pEdit;
	Button* m_pButton;
	std::unique_ptr<Flyout> m_pFlyout;
	Calendar* m_pCalendar = nullptr;
	SpinBox* m_time[3] = {};
	Label* m_pError = nullptr;
	std::wstring m_sValue, m_sMinimum, m_sMaximum, m_sCalendarClass;
};

} // namespace ui
#endif
