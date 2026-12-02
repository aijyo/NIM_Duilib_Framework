#include "ui_components/page_binding/page_binding.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "Page binding: %s\n", why); std::exit(1); }
}
class BindingWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimPageBindingTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="220,100" shadowattached="false"><VBox><RichEdit name="value" height="30"/><Button name="save"/></VBox></Window>)";
    }
};

void CheckCollections() {
    ui::PageChanges changes;
    ui::PageList<int> list(changes, L"items");
    std::vector<ui::PageChanges::Change> seen;
    int unrelated = 0;
    auto values = changes.Subscribe(L"items", [&](const ui::PageChanges::Batch& batch) {
        seen.insert(seen.end(), batch.begin(), batch.end());
    });
    auto other = changes.Subscribe(L"other", [&](const ui::PageChanges::Batch&) { ++unrelated; });
    auto mutator = changes.Subscribe(L"items", [&](const ui::PageChanges::Batch&) {
        Check(!list.Reset() && !list.Erase(0), "reentrant writes cannot invalidate observer ranges");
    });
    list.Append({1, 2, 3});
    Check(list.Update(1, 4) && list.Erase(0) && !list.Erase(1, 3), "validated mutations");
    list.Reset({5});
    Check(seen.size() == 4 && seen.front().count == 3 && seen[1].first == 1 &&
          seen.back().kind == ui::PageChanges::Kind::Reset && list.Items()[0] == 5 && !unrelated,
          "batch subscription, source ranges and reset");
    std::vector<int> order;
    ui::PageChanges::Subscription removed;
    auto before = changes.Subscribe(L"a", [&](const ui::PageChanges::Batch&) {
        order.push_back(1); removed.reset(); changes.Notify(L"b");
    });
    removed = changes.Subscribe(L"a", [&](const ui::PageChanges::Batch&) { order.push_back(99); });
    auto after = changes.Subscribe(L"a", [&](const ui::PageChanges::Batch&) { order.push_back(2); });
    auto nested = changes.Subscribe(L"b", [&](const ui::PageChanges::Batch&) { order.push_back(3); });
    changes.Notify(L"a");
    Check(order == std::vector<int>({1,2,3}), "unsubscribe and queue reentrant changes");
}
}

void RunWpfBindingTests() {
    CheckCollections();
    {
        ui::RichEdit unattached;
        std::unique_ptr<ui::PageChanges> source(new ui::PageChanges);
        ui::PageList<int> list(*source, L"list");
        ui::PageTextBinding early(*source, L"name", unattached, ui::PageTextBinding::Mode::Explicit,
            [] { return L"initial"; }, [](const std::wstring&) { return true; });
        ui::PageCommand detached(*source, [] {return true;}, [] {});
        Check(unattached.GetText() == L"initial", "cache model value before native text initialization");
        source.reset();
        Check(!detached.TryExecute() && !early.Commit() && !list.Append({3}), "source can be destroyed first");
        early.Cancel();
    }
    auto window = new BindingWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create window");
    auto edit = dynamic_cast<ui::RichEdit*>(window->FindControl(L"value"));
    auto button = dynamic_cast<ui::Button*>(window->FindControl(L"save"));
    Check(edit && button, "find editing endpoints");
    ui::PageChanges changes;
    std::wstring model = L"original";
    auto read = [&]() { return model; };
    auto write = [&](const std::wstring& value) {
        if (value.empty()) return false;
        model = value == L"normalise" ? L"canonical" : value;
        changes.Notify(L"value");
        return true;
    };
    using Binding = ui::PageTextBinding;
    {
        Binding binding(changes, L"value", *edit, Binding::Mode::Explicit, read, write);
        Check(edit->GetText() == model, "initial model read");
        edit->SetText(L"draft");
        Check(binding.IsDirty() && model == L"original", "stage without writing");
        model = L"remote"; changes.Notify(L"value");
        Check(binding.HasConflict() && !binding.Commit() && edit->GetText() == L"draft" && model == L"remote",
              "retain draft and reject stale commit");
        binding.Cancel();
        Check(!binding.IsDirty() && edit->GetText() == L"remote", "cancel re-reads source");
        edit->SetText(L""); Check(!binding.Commit() && binding.IsDirty(), "preserve rejected value");
        edit->SetText(L"normalise"); Check(binding.Commit() && edit->GetText() == L"canonical", "normalized write");
    }
    {
        Binding binding(changes, L"value", *edit, Binding::Mode::LostFocus, read, write);
        edit->SetText(L"blur");
        Check(model == L"canonical", "wait for blur");
        window->SendNotify(edit, ui::kEventKillFocus);
        Check(model == L"blur", "blur commits");
    }
    Binding binding(changes, L"value", *edit, Binding::Mode::Input, read, write);
    edit->SetText(L"typing"); Check(model == L"typing", "immediate change");
    int clicks = 0;
    bool allowed = false, nested = true;
    ui::PageCommand* active = nullptr;
    ui::PageCommand command(changes, [&]() { return allowed; }, [&]() { ++clicks; nested = active->TryExecute(); });
    active = &command;
    command.Bind(*button); command.Bind(*button);
    Check(!button->IsEnabled() && !command.TryExecute(), "disabled command");
    allowed = true; changes.Notify(L"enabled");
    Check(button->IsEnabled(), "commands react to state");
    window->SendNotify(button, ui::kEventClick);
    Check(clicks == 1 && !nested && command.TryExecute() && clicks == 2, "one command for clicks and accelerators");
    auto token = edit->SubscribeEvent(ui::kEventClick, [&](ui::EventArgs*) { ++clicks; return true; });
    token.reset();
    window->SendNotify(edit, ui::kEventClick);
    Check(clicks == 2, "explicit scoped disconnect");
    ::DestroyWindow(hwnd);
    changes.Notify(L"value");
    Check(!binding.Commit(), "destroyed endpoints detach");
}
