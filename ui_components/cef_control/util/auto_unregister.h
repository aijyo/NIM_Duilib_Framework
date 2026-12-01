#pragma once
#include <cstdint>
#include <map>
typedef std::function<void()> UnregisterCallback;

namespace nim_comp {

class AutoUnregister 
{
public:
	AutoUnregister()
	{

	}

	void Add(const UnregisterCallback& cb)
	{
		cb_list_.emplace_back(cb);
	}
	void Add(UnregisterCallback&& cb)
	{
		cb_list_.emplace_back(std::forward<UnregisterCallback>(cb));
	}

	~AutoUnregister()
	{
		for (auto iter = cb_list_.begin(); iter != cb_list_.end(); iter ++)
			(*iter)();
	}

private:
	std::list<UnregisterCallback> cb_list_;
};
template<typename TCallback>
class UnregistedCallbackList : public virtual nbase::SupportWeakCallback
{
public:
	UnregistedCallbackList() {}
	~UnregistedCallbackList(){ element_list_.clear(); };
	void Clear() { element_list_.clear(); }
	UnregisterCallback AddCallback(const TCallback& cb)
	{
		auto new_cb = std::make_shared<TCallback>(cb);
		const auto cb_id = next_id_++;
		element_list_.insert(std::make_pair(cb_id, new_cb));
		return ToWeakCallback([this, cb_id]() {
			element_list_.erase(cb_id);
		});
	}
	UnregisterCallback AddCallback(TCallback&& cb)
	{
		auto new_cb = std::make_shared<TCallback>(std::forward<TCallback>(cb));
		const auto cb_id = next_id_++;
		element_list_.insert(std::make_pair(cb_id, new_cb));
		return ToWeakCallback([this, cb_id]() {
			element_list_.erase(cb_id);
		});
	}
	template<typename... TParams>
	void operator ()(const TParams&... params)
	{
		const auto end_id = next_id_;
		auto it = element_list_.begin();
		while (it != element_list_.end() && it->first < end_id)
		{
			const auto id = it->first;
			auto callback = it->second;
			(*callback)(params...);
			it = element_list_.upper_bound(id);
		}
	}	
private:
	std::uint64_t next_id_ = 0;
	std::map<std::uint64_t, std::shared_ptr<TCallback>> element_list_;
};

}
