#ifndef UI_UTILS_DELEGATE_H_
#define UI_UTILS_DELEGATE_H_

#pragma once

#include "Core/Define.h"
#include <memory>

namespace ui 
{

typedef std::function<bool(ui::EventArgs*)> EventCallback;

class CEventSource : public std::vector<EventCallback>
{
public:
	CEventSource& operator += (const EventCallback& item) 
	{
		push_back(StableCallback(item));
		return *this;
	}

	bool operator()(EventArgs* param) const
	{
		return Dispatch(param, [] { return true; });
	}

	template<class IsAlive>
	bool Dispatch(EventArgs* param, const IsAlive& isAlive) const
	{
		std::vector<std::weak_ptr<Registration>> pending;
		pending.reserve(size());
		for (const auto& slot : *this) {
			auto stable = slot.target<StableCallback>();
			if (!stable) {
				// Public vector operations can insert an ordinary std::function.
				// The separately allocated vector element is non-const. Pin its callable
				// in place so reallocation, nested sends and mutable lambdas remain safe.
				auto& stored = const_cast<EventCallback&>(slot);
				stored = StableCallback(std::move(stored));
				stable = stored.target<StableCallback>();
			}
			pending.emplace_back(stable->registration);
		}
		for (const auto& weak : pending) {
			if (!isAlive()) return false;
			// Keep the callable, but release the registration before invoking it.
			// An outer recursive call must not keep a detached listener registered.
			std::shared_ptr<EventCallback> callback;
			if (auto registration = weak.lock()) callback = registration->callback;
			if (callback && !(*callback)(param)) return false;
		}
		return isAlive();
	}

private:
	struct Registration {
		explicit Registration(EventCallback value) :
			callback(std::make_shared<EventCallback>(std::move(value))) {}
		std::shared_ptr<EventCallback> callback;
	};
	struct StableCallback {
		explicit StableCallback(EventCallback value) :
			registration(std::make_shared<Registration>(std::move(value))) {}
		// Copying a public event source must still copy its mutable callback state.
		StableCallback(const StableCallback& other) : StableCallback(*other.registration->callback) {}
		StableCallback(StableCallback&&) noexcept = default;
		bool operator()(EventArgs* args) const {
			auto active = registration->callback;
			return (*active)(args);
		}
		std::shared_ptr<Registration> registration;
	};
};

typedef std::map<EventType, CEventSource> EventMap;

}

#endif // UI_UTILS_DELEGATE_H_