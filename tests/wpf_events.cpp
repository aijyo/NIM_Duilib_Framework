#include "duilib/UIlib.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "Event dispatch: %s\n", what); std::exit(1); }
}

class EventWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWpfEventTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return LR"(<Window size="220,110" shadowattached="false"><VBox name="root"/></Window>)"; }
    void On(ui::EventType type, const ui::EventCallback& callback) { OnEvent[type] += callback; }
};

class EventBox : public ui::VBox {
public:
    void On(ui::EventType type, const ui::EventCallback& callback) { OnEvent[type] += callback; }
    using ui::Control::AttachXmlEvent;
    using ui::Box::AttachXmlBubbledEvent;
};

EventWindow* NewWindow() {
    auto window = new EventWindow;
    Require(window->Create(nullptr,L"Events",WS_POPUP,WS_EX_TOOLWINDOW,false) != nullptr,"create HWND");
    return window;
}

void CheckMutableCallbacks() {
    ui::CEventSource source;
    ui::EventArgs event;
    std::vector<int> values;
    int state = 0;
    // The public vector API and the framework's += path both accept stateful callbacks.
    source.push_back([&values,state](ui::EventArgs*) mutable { values.push_back(++state); return true; });
    const auto& readOnlySource = source;
    readOnlySource(&event);
    ui::CEventSource copy = source;
    source(&event);
    copy(&event);
    Require(values == std::vector<int>({1,2,2}),"source copies retain independent mutable callback state");
}

void CheckDispatchOrder(EventWindow& window) {
    auto root = static_cast<ui::Box*>(window.FindControl(L"root"));
    auto item = new EventBox;
    root->Add(item);
    std::vector<int> seen;
    auto record = [&](int value) -> ui::EventCallback {
        return [&,value](ui::EventArgs*) { seen.push_back(value); return true; };
    };
    item->On(ui::kEventClick,record(1));
    item->On(ui::kEventAll,record(2));
    auto scoped = item->SubscribeEvent(ui::kEventClick,record(3));
    auto allScoped = item->SubscribeEvent(ui::kEventAll,record(4));
    item->AttachXmlEvent(ui::kEventClick,record(5));
    item->AttachXmlEvent(ui::kEventAll,record(6));
    item->AttachBubbledEvent(ui::kEventClick,record(7));
    item->AttachBubbledEvent(ui::kEventAll,record(8));
    item->AttachXmlBubbledEvent(ui::kEventClick,record(9));
    item->AttachXmlBubbledEvent(ui::kEventAll,record(10));
    window.SendNotify(item,ui::kEventClick);
    Require(seen == std::vector<int>({1,2,3,4,5,6,7,8,9,10}),"native, scoped, XML and bubbled order");
    root->SetDelayedDestroy(false);
    root->Remove(item);
}

void CheckMutation(EventWindow& window) {
    auto root = static_cast<ui::Box*>(window.FindControl(L"root"));
    auto item = new EventBox;
    root->Add(item);
    std::vector<int> seen;
    int generation = 0;
    item->On(ui::kEventClick,[&,generation](ui::EventArgs*) mutable {
        seen.push_back(++generation);
        if (generation == 1) {
            // Force reallocation and a recursive send while this callable is still executing.
            for (int i = 0; i < 32; ++i) item->On(ui::kEventClick,[&](ui::EventArgs*) { seen.push_back(9); return true; });
            window.SendNotify(item,ui::kEventClick);
        }
        return true;
    });
    window.SendNotify(item,ui::kEventClick);
    Require(seen.size() == 34 && seen[0] == 1 && seen[1] == 2,"reentrant sends preserve mutable state and per-dispatch membership");
    item->DetachEvent(ui::kEventClick);
    seen.clear();
    item->On(ui::kEventClick,[&](ui::EventArgs*) {
        item->DetachEvent(ui::kEventClick);
        item->On(ui::kEventClick,[&](ui::EventArgs*) { seen.push_back(2); return true; });
        seen.push_back(1);
        return true;
    });
    item->On(ui::kEventClick,[&](ui::EventArgs*) { seen.push_back(99); return true; });
    window.SendNotify(item,ui::kEventClick);
    window.SendNotify(item,ui::kEventClick);
    Require(seen == std::vector<int>({1,2}),"detaching a running group skips remaining old callbacks");

    item->DetachEvent(ui::kEventClick);
    bool nested = false;
    int secondCalls = 0;
    item->On(ui::kEventClick,[&](ui::EventArgs*) {
        if (nested) item->DetachEvent(ui::kEventClick);
        return true;
    });
    item->On(ui::kEventClick,[&](ui::EventArgs*) {
        ++secondCalls;
        if (!nested) {
            nested = true;
            window.SendNotify(item,ui::kEventClick);
        }
        return true;
    });
    window.SendNotify(item,ui::kEventClick);
    Require(secondCalls == 1, "outer active callback does not survive inner detach as a registration");

    int tokenCalls = 0;
    std::shared_ptr<ui::EventCallback> token;
    token = item->SubscribeEvent(ui::kEventClick,[&](ui::EventArgs*) {
        ++tokenCalls;
        token.reset();
        if (tokenCalls == 1) window.SendNotify(item,ui::kEventClick);
        return true;
    });
    window.SendNotify(item,ui::kEventClick);
    Require(tokenCalls == 1, "reset scoped token takes effect even during a recursive send");

    auto child = new ui::Control;
    item->Add(child);
    item->SetDelayedDestroy(false);
    bool stale = false;
    item->AttachBubbledEvent(ui::kEventClick,[&](ui::EventArgs*) { item->Remove(child); return true; });
    item->AttachBubbledEvent(ui::kEventClick,[&](ui::EventArgs*) { stale = true; return true; });
    window.SendNotify(child,ui::kEventClick);
    Require(!stale,"stop bubbling when a parent callback destroys the event sender");
    item->On(ui::kEventClick,[&](ui::EventArgs*) { root->Remove(item); return true; });
    item->On(ui::kEventClick,[&](ui::EventArgs*) { stale = true; return true; });
    window.SendNotify(item,ui::kEventClick);
    Require(!stale,"stop legacy callbacks after receiver is destroyed");
}
}

void RunWpfEventTests() {
    CheckMutableCallbacks();
    auto window = NewWindow();
    CheckDispatchOrder(*window);
    CheckMutation(*window);
    const HWND hwnd = window->GetHWND();
    int stale = 0;
    window->On(ui::kEventClick,[hwnd](ui::EventArgs*) { ::DestroyWindow(hwnd); return true; });
    window->On(ui::kEventClick,[&](ui::EventArgs*) { ++stale; return true; });
    window->On(ui::kEventAll,[&](ui::EventArgs* e) { if (e->Type == ui::kEventClick) ++stale; return true; });
    window->SendNotify(ui::kEventClick);
    Require(!::IsWindow(hwnd) && stale == 0,"closing window interrupts window callbacks and catch-all");
    std::puts("PASS: control and window dispatch lifetime, mutable callbacks, nested registration and legacy order");
}
