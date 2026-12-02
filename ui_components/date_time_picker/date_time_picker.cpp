#include "stdafx.h"
#include "date_time_picker.h"
#include "../date_picker/date_picker.h"
#include "../time_picker/time_picker.h"
#include "../spin_box/spin_box.h"
#include "../input_popup.h"

namespace ui
{
namespace
{
bool Normalize(const std::wstring& text, std::wstring& result)
{
	if (text.empty()) {
		result.clear();
		return true;
	}
	if ((text.size() != 16 && text.size() != 19) || text[10] != L' ' ||
		!Calendar::IsValidDate(text.substr(0, 10)) || !TimePicker::IsValidTime(text.substr(11)))
		return false;

	result = text;
	if (result.size() == 16)
		result += L":00";
	return true;
}

Button* MakeButton(const wchar_t* name, const wchar_t* text)
{
	auto* button = new Button;
	button->SetName(name);
	button->SetText(text);
	button->SetFixedWidth(60);
	button->SetFixedHeight(30);
	button->SetVerAlignType(kVerAlignCenter);
	button->SetBorderRound(CSize(5, 5));
	button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
	button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
	return button;
}
}

DateTimePicker::DateTimePicker() :
	m_pEdit(new RichEdit),
	m_pButton(new input_detail::ChevronButton(input_detail::ChevronButton::Down))
{
	input_detail::ConfigureField(m_pEdit, m_pButton, this);
	m_pEdit->SetPromptText(L"yyyy-MM-dd HH:mm:ss");
	m_pEdit->SetNeedReturnMsg(true);
	m_pEdit->AttachReturn([this](EventArgs*) { CommitEdit(); return true; });
	m_pEdit->AttachKillFocus([this](EventArgs*) {
		if (!IsDropDownOpen()) CommitEdit();
		return true;
	});
	m_pEdit->AttachAllEvents([this](EventArgs* event) {
		if (event->Type == kEventKeyDown && event->wParam == VK_F4) {
			OpenDropDown();
			return false;
		}
		if (event->Type == kEventKeyDown && event->wParam == VK_ESCAPE) {
			m_pEdit->SetText(m_sValue);
			return false;
		}
		return true;
	});
	m_pButton->AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
}

DateTimePicker::~DateTimePicker()
{
	m_pFlyout.reset();
}

bool DateTimePicker::InBounds(const std::wstring& value) const
{
	return value.empty() || ((m_sMinimum.empty() || value >= m_sMinimum) &&
		(m_sMaximum.empty() || value <= m_sMaximum));
}

bool DateTimePicker::NormalizeValue(const std::wstring& value, std::wstring& normalized) const
{
	return Normalize(value, normalized) && InBounds(normalized);
}

bool DateTimePicker::SetValue(const std::wstring& value, bool notify)
{
	std::wstring normalized;
	if (!NormalizeValue(value, normalized))
		return false;

	const bool changed = m_sValue != normalized;
	m_sValue.swap(normalized);
	m_pEdit->SetText(m_sValue);
	const auto alive = GetWeakFlag();
	CloseDropDown();
	if (!alive.expired() && changed && notify && GetWindow())
		GetWindow()->SendNotify(this, kEventValueChange);
	return true;
}

bool DateTimePicker::SetRange(const std::wstring& minimum, const std::wstring& maximum)
{
	std::wstring lower, upper;
	if (!Normalize(minimum, lower) || !Normalize(maximum, upper) ||
		(!lower.empty() && !upper.empty() && lower > upper))
		return false;
	m_sMinimum.swap(lower);
	m_sMaximum.swap(upper);
	if (m_pCalendar)
		m_pCalendar->SetRange(m_sMinimum.substr(0, 10), m_sMaximum.substr(0, 10));
	if (!m_sValue.empty() && m_sValue < m_sMinimum)
		return SetValue(m_sMinimum, false);
	if (!m_sMaximum.empty() && m_sValue > m_sMaximum)
		return SetValue(m_sMaximum, false);
	CloseDropDown();
	return true;
}

bool DateTimePicker::CommitEdit()
{
	if (SetValue(m_pEdit->GetText()))
		return true;
	m_pEdit->SetText(m_sValue);
	return false;
}

void DateTimePicker::CreatePanel()
{
	m_pFlyout.reset(new Flyout);
	m_pFlyout->SetPopupSize(328, 346);
	auto* panel = m_pFlyout->GetContent();
	panel->SetAttribute(L"padding", L"10,6,10,6");

	m_pCalendar = new Calendar;
	m_pCalendar->SetName(L"datetime_calendar");
	m_pCalendar->SetRange(m_sMinimum.substr(0, 10), m_sMaximum.substr(0, 10));
	if (!m_sCalendarClass.empty())
		input_detail::SetPartClass(m_pCalendar, this, m_sCalendarClass);
	m_pCalendar->SetFixedWidth(DUI_LENGTH_STRETCH);
	m_pCalendar->SetFixedHeight(DUI_LENGTH_STRETCH);
	m_pCalendar->SetBorderSize(0);
	panel->Add(m_pCalendar);

	auto* time = new HBox;
	time->SetFixedHeight(32);
	time->GetLayout()->SetChildMargin(5);
	const wchar_t* names[] = { L"datetime_hour", L"datetime_minute", L"datetime_second" };
	const wchar_t* suffixes[] = { L"时", L"分", L"秒" };
	for (size_t i = 0; i < _countof(m_time); ++i) {
		auto* spin = new SpinBox;
		spin->SetName(names[i]);
		spin->SetFixedHeight(DUI_LENGTH_STRETCH);
		spin->SetSuffix(suffixes[i]);
		spin->SetRange(0, i == 0 ? 23 : 59);
		spin->SetWrap(true);
		time->Add(spin);
		m_time[i] = spin;
	}
	panel->Add(time);

	m_pError = new Label;
	m_pError->SetFixedWidth(DUI_LENGTH_STRETCH);
	m_pError->SetFixedHeight(22);
	m_pError->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	m_pError->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#974133"));
	panel->Add(m_pError);

	auto* footer = new HBox;
	footer->SetFixedHeight(32);
	auto* clear = MakeButton(L"datetime_clear", L"清空");
	auto* cancel = MakeButton(L"datetime_cancel", L"取消");
	auto* apply = MakeButton(L"datetime_apply", L"确定");
	apply->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kWhite));
	apply->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
	apply->SetStateColor(kControlStateHot, input_detail::SkinColor(L"#115340"));
	clear->AttachClick([this](EventArgs*) {
		m_pCalendar->SetValue(L"", false);
		m_pError->SetText(L"");
		return true;
	});
	cancel->AttachClick([this](EventArgs*) { CloseDropDown(); return true; });
	apply->AttachClick([this](EventArgs*) { ApplyDraft(); return true; });
	footer->Add(clear);
	footer->Add(new Control);
	footer->Add(cancel);
	footer->Add(apply);
	panel->Add(footer);
}

void DateTimePicker::ResetDraft()
{
	// Seed the calendar with the current local time if no timestamp is committed.
	std::wstring draft;
	if (!Normalize(m_pEdit->GetText(), draft) || !InBounds(draft))
		draft = m_sValue;
	m_pEdit->SetText(m_sValue);
	if (draft.empty()) {
		SYSTEMTIME now;
		::GetLocalTime(&now);
		draft = nbase::StringPrintf(L"%04d-%02d-%02d %02d:%02d:%02d",
			now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
		if (draft < m_sMinimum) draft = m_sMinimum;
		if (!m_sMaximum.empty() && draft > m_sMaximum) draft = m_sMaximum;
	}
	m_pCalendar->SetValue(draft.substr(0, 10), false);
	for (size_t i = 0; i < _countof(m_time); ++i)
		m_time[i]->SetValue(_wtoi(draft.c_str() + 11 + i * 3), false);
	m_pError->SetText(L"");
}

void DateTimePicker::ApplyDraft()
{
	std::wstring value = m_pCalendar->GetValue();
	if (!value.empty()) {
		for (auto* part : m_time)
			part->CommitEdit(false);
		value += nbase::StringPrintf(L" %02d:%02d:%02d", m_time[0]->GetIntValue(),
			m_time[1]->GetIntValue(), m_time[2]->GetIntValue());
		if (!InBounds(value)) {
			m_pError->SetText(value < m_sMinimum ? L"最早可选 " + m_sMinimum : L"最晚可选 " + m_sMaximum);
			return;
		}
	}
	SetValue(value);
}

void DateTimePicker::OpenDropDown()
{
	if (IsDropDownOpen() || !IsVisible() || !IsEnabled() || !GetWindow())
		return;
	if (!m_pFlyout)
		CreatePanel();
	ResetDraft();
	if (m_pFlyout->ShowAt(this)) m_pCalendar->FocusDate();
}

bool DateTimePicker::IsDropDownOpen() const { return m_pFlyout && m_pFlyout->IsOpen(); }
HWND DateTimePicker::GetPopupHWND() const { return m_pFlyout ? m_pFlyout->GetPopupHWND() : nullptr; }
void DateTimePicker::CloseDropDown() { if (m_pFlyout) m_pFlyout->Close(); }

void DateTimePicker::SetVisible_(bool visible)
{
	if (!visible) CloseDropDown();
	HBox::SetVisible_(visible);
}

void DateTimePicker::SetInternVisible(bool visible)
{
	if (!visible) CloseDropDown();
	HBox::SetInternVisible(visible);
}

void DateTimePicker::SetEnabled(bool enabled)
{
	if (!enabled) CloseDropDown();
	HBox::SetEnabled(enabled);
}

void DateTimePicker::SetWindow(Window* window, Box* parent, bool init)
{
	if (window != GetWindow() || parent != GetParent())
		CloseDropDown();
	HBox::SetWindow(window, parent, init);
}

void DateTimePicker::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"value") SetValue(value, false);
	else if (name == L"mindatetime") SetRange(value, m_sMaximum);
	else if (name == L"maxdatetime") SetRange(m_sMinimum, value);
	else if (name == L"calendarclass") {
		m_sCalendarClass = value;
		if (m_pCalendar) input_detail::SetPartClass(m_pCalendar, this, value);
	}
	else if (name == L"editclass") input_detail::SetPartClass(m_pEdit, this, value);
	else if (name == L"buttonclass") input_detail::SetPartClass(m_pButton, this, value);
	else if (name == L"font" || name == L"promptcolor" || name == L"normaltextcolor" ||
		name == L"prompttext" || name == L"prompttextid")
		m_pEdit->SetAttribute(name, value);
	else HBox::SetAttribute(name, value);
}

} // namespace ui
