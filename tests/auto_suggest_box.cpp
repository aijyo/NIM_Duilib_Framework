#include "duilib/UIlib.h"
#include "ui_components/auto_suggest_box/auto_suggest_box.h"
#include <cstdio>
#include <cstdlib>

namespace {
using Box = ui::AutoSuggestBox;

void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "AutoSuggestBox: %s\n", message); std::exit(1); }
}

class SuggestWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimAutoSuggestBoxTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="360,180" shadowattached="false">
            <Class name="suggest_test_row" height="35"/>
            <Class name="suggest_test_list" padding="5,5,5,5"/>
            <VBox><AutoSuggestBox name="q" minquerylength="2" popupwidth="240" maxvisible="2"
                itemclass="suggest_test_row" popupclass="suggest_test_list"/>
                <Button name="next" height="32" text="Next"/></VBox></Window>)";
    }
};
}

void RunAutoSuggestBoxTests()
{
    auto host = new SuggestWindow;
    HWND hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create XML host");
    host->ShowWindow(true, true);
    host->GetRoot()->SetPos(ui::UiRect(0, 0, 360, 180));
    auto box = dynamic_cast<Box*>(host->FindControl(L"q"));
    Check(box != nullptr, "XML factory creates the field");
    box->SetFocus();
    std::vector<Box::RequestId> requests;
    std::vector<std::wstring> queries;
    std::vector<Box::Item> submitted;
    const std::vector<Box::Item> choices = {{L"a", L"Same label"}, {L"b", L"Same label"}, {L"c", L"Third"}};
    box->SetQueryCallback([&](Box::RequestId id, const std::wstring& query) {
        requests.push_back(id); queries.push_back(query);
    });
    box->SetSubmitCallback([&](const std::wstring& text, const std::wstring& key) {
        submitted.push_back({key, text});
    });

    box->SetText(L"s");
    Check(requests.empty(), "minimum XML query length");
    box->SetText(L"sa"); box->SetText(L"sam");
    Check(requests.size() == 2 && requests[0] != requests[1] && queries.back() == L"sam" &&
          !box->SetSuggestions(requests[0], choices), "discard an older completion");
    Check(!box->SetSuggestions(requests.back(), {{L"x", L"A"}, {L"x", L"B"}}) &&
          box->SetSuggestions(requests.back(), choices) && box->IsDropDownOpen(),
          "reject duplicate keys, then show the correct suggestions");
    HWND popup = box->GetPopupHWND();
    RECT rc = {};
    ::GetClientRect(popup, &rc);
    auto scale = [](int value) { return ui::DpiManager::GetInstance()->ScaleInt(value); };
    Check(rc.right == scale(240) && rc.bottom == scale(82) &&
          ::GetFocus() == hwnd, "XML classes and maximum visible rows size the nonactivating popup");
    host->SendMessage(WM_KEYDOWN, VK_DOWN); host->SendMessage(WM_KEYDOWN, VK_DOWN);
    host->SendMessage(WM_KEYDOWN, VK_RETURN); host->SendMessage(WM_CHAR, VK_RETURN);
    Check(submitted.size() == 1 && submitted.back().key == L"b" && box->GetText() == L"Same label" &&
          !box->IsDropDownOpen() && requests.size() == 2, "keyboard selection uses the stable key without requerying");

    box->SetText(L"custom"); Check(box->SetSuggestions(requests.back(), choices), "free input with suggestions");
    host->SendMessage(WM_KEYDOWN, VK_RETURN); host->SendMessage(WM_CHAR, VK_RETURN);
    Check(submitted.size() == 2 && submitted.back().key.empty() && submitted.back().label == L"custom",
          "free-form Enter does not implicitly select row zero");
    box->SetText(L"mouse"); Check(box->SetSuggestions(requests.back(), choices), "mouse candidates");
    popup = box->GetPopupHWND();
    auto popup_window = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup, GWLP_USERDATA));
    ::GetClientRect(popup, &rc);
    popup_window->GetRoot()->SetPos(ui::UiRect(rc));
    auto point = MAKELPARAM(scale(25), scale(20));
    ::SendMessage(popup, WM_LBUTTONDOWN, MK_LBUTTON, point);
    Check(::GetFocus() == hwnd && box->IsDropDownOpen(), "pointer down preserves original HWND and editing focus");
    ::SendMessage(popup, WM_LBUTTONUP, 0, point);
    Check(submitted.size() == 3 && submitted.back().key == L"a" && !box->IsDropDownOpen(),
          "mouse click commits exactly once");

    box->SetText(L"pending");
    const auto pending = requests.back();
    host->SendMessage(WM_IME_STARTCOMPOSITION);
    box->GetEditor()->SetText(L"draft input");
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    Check(!box->SetSuggestions(pending, choices) && requests.back() == pending && submitted.size() == 3,
          "IME owns composing text and Enter");
    box->GetEditor()->SetText(L"\x4e2d\x6587");
    host->SendMessage(WM_IME_ENDCOMPOSITION);
    Check(queries.back() == L"\x4e2d\x6587" && requests.back() != pending &&
          box->SetSuggestions(requests.back(), choices), "IME commits issue a fresh query");
    host->SendMessage(WM_KEYDOWN, VK_ESCAPE);
    host->SendMessage(WM_CHAR, VK_ESCAPE);
    Check(!box->IsDropDownOpen() && box->GetText() == queries.back(), "escape dismisses and preserves input");
    host->SendMessage(WM_KEYDOWN, VK_DOWN);
    auto reopened = requests.back();
    Check(box->SetSuggestions(reopened, choices), "keyboard reopen accepts delayed results");
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    Check(submitted.back().key == L"a", "Down opens and highlights the first result");
    box->SetText(L"blur test");
    reopened = requests.back();
    host->FindControl(L"next")->SetFocus();
    Check(!box->SetSuggestions(reopened, choices), "blur invalidates pending responses");
    box->SetFocus();
    box->SetText(L"first");
    auto first = requests.back();
    box->SetText(L"other", false); box->SetText(L"first", false);
    Check(!box->SetSuggestions(first, choices), "silent updates also invalidate an older identical query");
    box->SetText(L"no matches");
    Check(box->SetSuggestions(requests.back(), {}) && !box->IsDropDownOpen(), "empty results dismiss the list");
    std::vector<Box::Item> many;
    for (int i = 0; i < 2000; ++i) many.push_back({std::to_wstring(i), L"Candidate " + std::to_wstring(i)});
    box->SetText(L"many");
    Check(box->SetSuggestions(requests.back(), many), "large result set");
    popup = box->GetPopupHWND();
    popup_window = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup, GWLP_USERDATA));
    auto root = static_cast<ui::Box*>(popup_window->GetRoot());
    auto content = static_cast<ui::Box*>(root->GetItemAt(0));
    auto rows = static_cast<ui::ListBox*>(content->GetItemAt(0));
    Check(rows->GetCount() <= 3, "only visible suggestions and one spare row are allocated");
    host->SendMessage(WM_KEYDOWN, VK_UP);
    ::UpdateWindow(popup);
    Check(rows->GetScrollPos().cy > 0 && static_cast<ui::CheckBox*>(rows->GetItemAt(rows->GetCount()-1))->GetText() == many.back().label,
          "scrolling to the end rebinds the last physical row");
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    Check(submitted.back().key == many.back().key, "recycled result uses its current stable key");
    box->SetQueryCallback([&](Box::RequestId id, const std::wstring&) { box->SetSuggestions(id, choices); });
    box->SetText(L"sync");
    Check(box->IsDropDownOpen(), "synchronous provider");
    box->SetEnabled(false);
    Check(!box->IsDropDownOpen(), "disabling an open field closes its owned popup");
    ::DestroyWindow(hwnd);
    std::puts("PASS: AutoSuggestBox XML styling, stale queries, IME, keyboard/mouse choice and free submission");
}
