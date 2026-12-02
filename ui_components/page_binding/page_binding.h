#pragma once
#include "duilib/UIlib.h"
#include <functional>
#include <iterator>
#include <vector>

namespace ui {

// UI-thread notifications. A subscription lives until its last token is released.
class PageChanges {
public:
    enum class Kind { Value, Insert, Erase, Update, Reset };
    struct Change {
        std::wstring key;
        Kind kind = Kind::Value;
        size_t first = 0, count = 0;
    };
    using Batch = std::vector<Change>;
    using Callback = std::function<void(const Batch&)>;
    using Subscription = std::shared_ptr<const Callback>;
    PageChanges();
    ~PageChanges();
    PageChanges(const PageChanges&) = delete;
    PageChanges& operator=(const PageChanges&) = delete;

    // An empty key subscribes to the whole batch. Named listeners receive only matching changes.
    Subscription Subscribe(std::wstring key, Callback callback);
    void Publish(Batch changes);
    bool IsDispatching() const;
    std::weak_ptr<nbase::WeakFlag> GetLifetime() { return lifetime_.GetWeakFlag(); }
    void Notify(const std::wstring& key) { Publish({{key}}); }
private:
    struct State;
    std::shared_ptr<State> state_;
    nbase::WeakCallbackFlag lifetime_;
};

// Optional observable collection for page-owned models. Existing models may publish the same changes directly.
template<class T> class PageList {
public:
    PageList(PageChanges& changes, std::wstring key) : changes_(changes), lifetime_(changes.GetLifetime()), key_(std::move(key)) {}
    PageList(const PageList&) = delete;
    PageList& operator=(const PageList&) = delete;
    const std::vector<T>& Items() const { return items_; }
    bool Append(std::vector<T> items) {
        if (!CanMutate()) return false;
        if (items.empty()) return true;
        size_t first = items_.size(), count = items.size();
        items_.insert(items_.end(), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
        changes_.Publish({{key_, PageChanges::Kind::Insert, first, count}});
        return true;
    }
    bool Update(size_t index, T value) {
        if (!CanMutate() || index >= items_.size()) return false;
        items_[index] = std::move(value);
        changes_.Publish({{key_, PageChanges::Kind::Update, index, 1}});
        return true;
    }
    bool Erase(size_t first, size_t count = 1) {
        if (!CanMutate() || !count || first > items_.size() || count > items_.size() - first) return false;
        items_.erase(items_.begin() + first, items_.begin() + first + count);
        changes_.Publish({{key_, PageChanges::Kind::Erase, first, count}});
        return true;
    }
    bool Reset(std::vector<T> items = {}) {
        if (!CanMutate()) return false;
        items_ = std::move(items);
        changes_.Publish({{key_, PageChanges::Kind::Reset, 0, items_.size()}});
        return true;
    }
private:
    // Keep the source sequence stable until every listener has consumed the published ranges.
    bool CanMutate() const { return !lifetime_.expired() && !changes_.IsDispatching(); }
    PageChanges& changes_;
    std::weak_ptr<nbase::WeakFlag> lifetime_;
    std::wstring key_;
    std::vector<T> items_;
};

class PageTextBinding {
public:
    enum class Mode { Input, LostFocus, Explicit };
    using Reader = std::function<std::wstring()>;
    using Writer = std::function<bool(const std::wstring&)>;
    PageTextBinding(PageChanges& changes, const std::wstring& key, RichEdit& edit,
                    Mode mode, Reader read, Writer write, std::function<void()> draftChanged = {});
    ~PageTextBinding();
    PageTextBinding(const PageTextBinding&) = delete;
    PageTextBinding& operator=(const PageTextBinding&) = delete;
    bool Commit();
    void Cancel(); // Re-read the current model.
    bool IsDirty() const;
    bool HasConflict() const;
private:
    struct State;
    std::shared_ptr<State> state_;
};

class PageCommand {
public:
    PageCommand(PageChanges& changes, std::function<bool()> canExecute, std::function<void()> execute);
    ~PageCommand();
    PageCommand(const PageCommand&) = delete;
    PageCommand& operator=(const PageCommand&) = delete;
    void Bind(Button& button);
    bool TryExecute(); // Keyboard/menu invocation uses the same predicate as the buttons.
    void Refresh();
private:
    struct State;
    std::shared_ptr<State> state_;
};
} // namespace ui
