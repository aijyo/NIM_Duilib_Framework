#pragma once

#include "../presets/feedback.h"

namespace ui
{

// A window-local stack of InfoBars. A duration of zero keeps notices until dismissed.
class NotificationHost : public VBox
{
public:
	NotificationHost();
	void Show(const std::wstring& text, InfoBar::Severity severity = InfoBar::Severity::Info,
		const std::wstring& actionText = L"", std::function<void()> action = {});
	void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
	void Trim(int limit);
	void ScheduleExpiry();

	int m_nMaxVisible;
	int m_nDuration;
	int64_t m_nNextExpiry;
	std::wstring m_sItemClass;
	nbase::WeakCallbackFlag m_timer;
};

} // namespace ui
