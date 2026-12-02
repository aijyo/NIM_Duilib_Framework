#include "stdafx.h"
#include "notification_host.h"
#include <chrono>

namespace ui
{
namespace
{
	class NotificationItem : public InfoBar
	{
	public:
		int64_t expires = 0;
		std::function<void()> action;
	};

	int64_t NowMilliseconds()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
	}
}

NotificationHost::NotificationHost() :
	m_nMaxVisible(3),
	m_nDuration(4500),
	m_nNextExpiry(0)
{
	SetFixedWidth(320);
	SetFixedHeight(DUI_LENGTH_AUTO);
	SetMouseEnabled(false);
	SetAttribute(L"halign", L"right");
	SetAttribute(L"childmargin", L"6");
}

void NotificationHost::Trim(int limit)
{
	while (GetCount() > limit)
		RemoveAt(0);
}

void NotificationHost::Show(const std::wstring& text, InfoBar::Severity severity,
	const std::wstring& actionText, std::function<void()> action)
{
	NotificationItem* item = nullptr;
	if (GetCount() >= m_nMaxVisible)
		item = dynamic_cast<NotificationItem*>(GetItemAt(0));
	if (item) {
		// Recycle the oldest row in a burst instead of queuing controls for deletion.
		if (GetCount() > 1)
			SetItemIndex(item, GetCount() - 1);
	}
	else {
		Trim(m_nMaxVisible - 1);
		item = new NotificationItem;
		Add(item);
		item->AttachClose([this, item](EventArgs*) {
			Remove(item);
			ScheduleExpiry();
			return true;
		});
		item->AttachAction([item](EventArgs*) {
			// The callback can publish a notice and recycle this same row.
			auto invoke = item->action;
			if (invoke)
				invoke();
			return true;
		});
	}
	if (item->GetSeverity() != severity)
		item->SetSeverity(severity);
	if (!m_sItemClass.empty())
		item->SetClass(m_sItemClass);
	item->SetText(text);
	item->action = std::move(action);
	item->SetActionText(item->action ? actionText : L"");
	item->expires = m_nDuration ? NowMilliseconds() + m_nDuration : 0;
	ScheduleExpiry();
}

void NotificationHost::ScheduleExpiry()
{
	const int64_t now = NowMilliseconds();
	int64_t next = 0;
	for (int i = GetCount() - 1; i >= 0; --i) {
		auto* item = dynamic_cast<NotificationItem*>(GetItemAt(i));
		if (!item || !item->expires)
			continue;
		if (item->expires <= now)
			RemoveAt(i);
		else if (!next || item->expires < next)
			next = item->expires;
	}

	// An earlier wake-up can service the new oldest item after an eviction.
	if (m_nNextExpiry && next && m_nNextExpiry <= next)
		return;
	m_timer.Cancel();
	m_nNextExpiry = next;
	if (next) {
		TimerManager::GetInstance()->AddCancelableTimer(m_timer.GetWeakFlag(), [this]() {
			m_nNextExpiry = 0;
			ScheduleExpiry();
		}, static_cast<UINT>(next - now), 1);
	}
}

void NotificationHost::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"maxvisible") {
		m_nMaxVisible = (std::max)(1, _wtoi(value.c_str()));
		Trim(m_nMaxVisible);
		ScheduleExpiry();
	}
	else if (name == L"duration")
		m_nDuration = (std::max)(0, _wtoi(value.c_str()));
	else if (name == L"itemclass")
		m_sItemClass = value;
	else
		VBox::SetAttribute(name, value);
}

} // namespace ui
