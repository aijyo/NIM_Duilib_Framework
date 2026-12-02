#include "stdafx.h"
#include "page_binding.h"
#include <algorithm>
#include <deque>

namespace ui {
namespace {
class ScopedFlag {
public:
    explicit ScopedFlag(bool& flag) : flag_(flag) { flag_ = true; }
    ~ScopedFlag() { flag_ = false; }
private:
    bool& flag_;
};
}

struct PageChanges::State {
    struct Slot { std::wstring key; std::weak_ptr<const Callback> callback; };
    std::vector<Slot> slots;
    std::deque<Batch> queued;
    bool dispatching = false;
};

PageChanges::PageChanges() : state_(std::make_shared<State>()) {}
PageChanges::~PageChanges()
{
    lifetime_.Cancel();
    state_->slots.clear();
    state_->queued.clear();
}

bool PageChanges::IsDispatching() const { return state_->dispatching; }

PageChanges::Subscription PageChanges::Subscribe(std::wstring key, Callback callback)
{
    if (!callback) return {};
    auto token = std::make_shared<const Callback>(std::move(callback));
    auto& slots = state_->slots;
    slots.erase(std::remove_if(slots.begin(), slots.end(),
        [](const State::Slot& slot) { return slot.callback.expired(); }), slots.end());
    slots.push_back({std::move(key), token});
    return token;
}

void PageChanges::Publish(Batch changes)
{
    if (changes.empty()) return;
    auto state = state_;
    state->queued.push_back(std::move(changes));
    if (state->dispatching) return;
    ScopedFlag dispatch(state->dispatching);
    while (!state->queued.empty()) {
        Batch current = std::move(state->queued.front());
        state->queued.pop_front();
        auto snapshot = state->slots;
        for (auto& slot : snapshot) {
            if (state->slots.empty()) break;
            auto callback = slot.callback.lock();
            if (!callback) continue;
            if (slot.key.empty()) {
                (*callback)(current);
            } else {
                Batch matched;
                std::copy_if(current.begin(), current.end(), std::back_inserter(matched),
                    [&](const Change& change) { return change.key == slot.key; });
                if (!matched.empty()) (*callback)(matched);
            }
        }
    }
}

struct PageTextBinding::State {
    RichEdit* edit = nullptr;
    std::weak_ptr<nbase::WeakFlag> view, source;
    Reader read;
    Writer write;
    std::function<void()> changed;
    Mode mode = Mode::Explicit;
    bool alive = true, syncing = false, dirty = false, conflict = false;
    std::wstring baseline;
    PageChanges::Subscription model;
    std::shared_ptr<EventCallback> input, blur;

    bool Connected() const { return alive && !source.expired() && !view.expired(); }

    void Accept(const std::wstring& value) {
        baseline = value;
        dirty = conflict = false;
        if (edit->GetText() != value) edit->SetText(value);
    }
    void Refresh(bool discard) {
        if (!Connected() || syncing || !read) return;
        bool wasDirty = dirty, wasConflict = conflict;
        {
            ScopedFlag guard(syncing);
            auto value = read();
            if (!Connected()) return;
            if (discard || !dirty || edit->GetText() == value) Accept(value);
            else conflict = value != baseline;
        }
        if (Connected() && changed && (wasDirty != dirty || wasConflict != conflict)) changed();
    }
    bool Commit() {
        if (!Connected() || syncing || !read || !write) return false;
        bool accepted = false;
        {
            ScopedFlag guard(syncing);
            auto draft = edit->GetText();
            auto current = read();
            if (!Connected()) return false;
            dirty = draft != baseline;
            if (!dirty || draft == current) {
                Accept(current);
                accepted = true;
            } else if (current != baseline) {
                conflict = true;
            } else {
                conflict = false;
                accepted = write(draft);
                if (!Connected()) return accepted;
                if (accepted) {
                    current = read();
                    if (Connected()) Accept(current);
                }
            }
        }
        if (Connected() && changed) changed();
        return accepted;
    }
    void OnInput() {
        if (syncing || !Connected()) return;
        dirty = edit->GetText() != baseline;
        if (mode == Mode::Input) { Commit(); return; }
        if (!dirty || conflict) {
            bool previousConflict = conflict, previousDirty = dirty;
            Refresh(false);
            if (previousConflict != conflict || previousDirty != dirty) return;
        }
        if (Connected() && changed) changed();
    }
};

PageTextBinding::PageTextBinding(PageChanges& changes, const std::wstring& key, RichEdit& edit,
        Mode mode, Reader read, Writer write, std::function<void()> draftChanged)
    : state_(std::make_shared<State>())
{
    auto s = state_;
    s->edit = &edit;
    s->source = changes.GetLifetime();
    s->view = edit.GetWeakFlag();
    s->mode = mode;
    s->read = std::move(read);
    s->write = std::move(write);
    s->changed = std::move(draftChanged);
    std::weak_ptr<State> weak = s;
    s->model = changes.Subscribe(key, [weak](const PageChanges::Batch&) {
        if (auto s = weak.lock()) s->Refresh(false);
    });
    s->input = edit.SubscribeEvent(kEventTextChange, [weak](EventArgs*) {
        if (auto s = weak.lock()) s->OnInput();
        return true;
    });
    if (mode == Mode::LostFocus)
        s->blur = edit.SubscribeEvent(kEventKillFocus, [weak](EventArgs*) {
            if (auto s = weak.lock()) s->Commit();
            return true;
        });
    s->Refresh(true);
}
PageTextBinding::~PageTextBinding() { state_->alive = false; }
bool PageTextBinding::Commit() { auto s = state_; return s->Commit(); }
void PageTextBinding::Cancel() { auto s = state_; s->Refresh(true); }
bool PageTextBinding::IsDirty() const { return state_->dirty; }
bool PageTextBinding::HasConflict() const { return state_->conflict; }

struct PageCommand::State {
    struct Target {
        Button* button;
        std::weak_ptr<nbase::WeakFlag> view;
        std::shared_ptr<EventCallback> click;
    };
    std::weak_ptr<nbase::WeakFlag> source;
    std::vector<Target> targets;
    std::function<bool()> can;
    std::function<void()> run;
    PageChanges::Subscription model;
    bool alive = true, executing = false;
    void Refresh() {
        if (!alive) return;
        bool enabled = !source.expired() && !executing && run && (!can || can());
        if (source.expired()) enabled = false;
        if (!alive) return;
        targets.erase(std::remove_if(targets.begin(), targets.end(),
            [](const Target& t) { return t.view.expired(); }), targets.end());
        auto snapshot = targets;
        for (auto& t : snapshot) {
            if (!alive) break;
            if (!t.view.expired() && t.button->IsEnabled() != enabled) t.button->SetEnabled(enabled);
        }
    }
    bool Execute() {
        if (!alive || source.expired() || executing || !run) return false;
        if ((can && !can()) || !alive || source.expired()) return false;
        {
            ScopedFlag guard(executing);
            Refresh();
            if (!alive || source.expired()) return false;
            run();
        }
        if (alive) Refresh();
        return true;
    }
};

PageCommand::PageCommand(PageChanges& changes, std::function<bool()> canExecute, std::function<void()> execute)
    : state_(std::make_shared<State>())
{
    state_->source = changes.GetLifetime();
    state_->can = std::move(canExecute);
    state_->run = std::move(execute);
    std::weak_ptr<State> weak = state_;
    state_->model = changes.Subscribe(L"", [weak](const PageChanges::Batch&) {
        if (auto s = weak.lock()) s->Refresh();
    });
}
PageCommand::~PageCommand() { state_->alive = false; }
void PageCommand::Bind(Button& button)
{
    auto s = state_;
    for (auto& t : s->targets) if (!t.view.expired() && t.button == &button) return;
    std::weak_ptr<State> weak = s;
    auto click = button.SubscribeEvent(kEventClick, [weak](EventArgs*) {
        if (auto s = weak.lock()) s->Execute();
        return true;
    });
    s->targets.push_back({&button, button.GetWeakFlag(), std::move(click)});
    s->Refresh();
}
bool PageCommand::TryExecute() { auto s = state_; return s->Execute(); }
void PageCommand::Refresh() { auto s = state_; s->Refresh(); }
} // namespace ui
