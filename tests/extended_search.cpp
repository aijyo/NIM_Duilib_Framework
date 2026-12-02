#include "duilib/UIlib.h"
#include "ui_components/search_fields/search_fields.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool condition, const char* message)
{
    if (!condition) { std::fprintf(stderr, "Extended search: %s\n", message); std::exit(1); }
}

class SearchWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimExtendedSearchTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="380,220" shadowattached="false">
            <Class name="pick_row" height="34"/>
            <TabBox name="tabs"><VBox>
                <SearchBox name="q" text="free text" prompttext="Filter resources"/>
                <MultiSelectComboBox name="multi" selectedkeys="b|c"
                    items="a=Same|b=Same|c=Third" itemclass="pick_row" emptytext="No matches"/>
            </VBox><VBox/></TabBox></Window>)";
    }
};

ui::Window* Open(ui::MultiSelectComboBox* multi)
{
    Check(multi->OpenDropDown() && multi->IsDropDownOpen(), "open multi-select");
    HWND popup = nullptr;
    while ((popup = ::FindWindowExW(nullptr, popup, L"NimDuilibFlyout", nullptr)) != nullptr) {
        if (::GetWindow(popup, GW_OWNER) == multi->GetWindow()->GetHWND() && ::IsWindowVisible(popup)) {
            auto window = reinterpret_cast<ui::Window*>(::GetWindowLongPtr(popup, GWLP_USERDATA));
            RECT client;
            ::GetClientRect(popup, &client);
            window->GetRoot()->SetPos(ui::UiRect(client));
            return window;
        }
    }
    Check(false, "flyout belongs to the search test window");
    return nullptr;
}

void CheckQuery(SearchWindow* host, ui::SearchBox* box)
{
    int changed = 0, submitted = 0;
    box->AttachQueryChange([&](ui::EventArgs* e) { Check(e->pSender == box, "query event sender"); ++changed; return true; });
    box->AttachSubmit([&](ui::EventArgs* e) { Check(e->pSender == box, "submit event sender"); ++submitted; return true; });
    Check(box->GetText() == L"free text" && box->GetEditor()->GetText() == box->GetText(), "load arbitrary XML query");
    box->SetText(L"Free form");
    box->SetText(L"Free form");
    Check(changed == 1, "same query is idempotent");
    box->SetFocus();
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    host->SendMessage(WM_CHAR, VK_RETURN);
    Check(submitted == 1 && box->GetText() == L"Free form", "submit without changing free text");
    host->SendMessage(WM_IME_STARTCOMPOSITION);
    box->GetEditor()->SetText(L"draft");
    host->SendMessage(WM_KEYDOWN, VK_RETURN);
    Check(box->IsComposing() && changed == 1 && submitted == 1, "composition does not search or submit");
    box->GetEditor()->SetText(L"\x4e2d\x6587");
    host->SendMessage(WM_IME_ENDCOMPOSITION);
    Check(!box->IsComposing() && box->GetText() == L"\x4e2d\x6587" && changed == 2, "publish the committed IME string once");
    auto clear = dynamic_cast<ui::Button*>(box->GetItemAt(box->GetCount()-1));
    Check(clear && clear->IsVisible(), "show clear action for a nonempty query");
    clear->Activate();
    Check(changed == 3 && submitted == 1 && box->GetText().empty() && !clear->IsVisible() &&
          host->GetFocus() == box->GetEditor(), "clear input and restore editing focus");
    box->Clear();
    box->SetText(L"quiet", false);
    Check(changed == 3, "clear empty text and silent update");
    box->DetachEvent(ui::kEventTextChange);
    box->DetachEvent(ui::kEventReturn);
}

void CheckMulti(ui::MultiSelectComboBox* multi, ui::TabBox* tabs)
{
    typedef std::vector<std::wstring> Keys;
    int changed = 0;
    multi->AttachSelectionChange([&](ui::EventArgs* e) {
        Check(e->pSender == multi, "selection event sender"); ++changed; return true;
    });
    auto summary = static_cast<ui::Button*>(multi->GetItemAt(0));
    auto badge = static_cast<ui::Button*>(multi->GetItemAt(1));
    Check(multi->GetSelectedKeys() == Keys({L"b", L"c"}) && summary->GetText() == L"Same" &&
          badge->IsVisible() && badge->GetText() == L"+1" && badge->GetPos().GetWidth() > 10,
          "stable XML keys and compact summary");
    Check(!multi->SetSelectedKeys({L"a", L"missing"}) && !multi->SetChecked(L"missing", true) &&
          !multi->SetItems({{L"d", L"one"}, {L"d", L"two"}}) && multi->GetSelectedKeys() == Keys({L"b", L"c"}),
          "reject unknown and duplicate keys atomically");
    multi->SetSelectedKeys({L"c",L"b",L"b"});
    auto popup = Open(multi);
    auto filter = dynamic_cast<ui::SearchBox*>(popup->FindControl(L"choice_search"));
    auto rows = dynamic_cast<ui::ListBox*>(popup->FindControl(L"choice_rows"));
    auto empty = dynamic_cast<ui::Label*>(popup->FindControl(L"choice_empty"));
    auto clear = dynamic_cast<ui::Button*>(popup->FindControl(L"choice_clear"));
    Check(filter && rows && empty && clear && rows->GetCount() == 3 && rows->GetItemAt(0)->GetFixedHeight() == 34,
          "real flyout content and host XML item class");
    filter->SetText(L"THIR");
    Check(!rows->GetItemAt(0)->IsVisible() && !rows->GetItemAt(1)->IsVisible() && rows->GetItemAt(2)->IsVisible() &&
          changed == 0, "filter rows without clearing hidden selections");
    popup->SendMessage(WM_KEYDOWN, VK_DOWN);
    Check(popup->GetFocus() == rows->GetItemAt(2), "down focuses the matching row");
    popup->SendMessage(WM_KEYDOWN, VK_SPACE);
    Check(multi->GetSelectedKeys() == Keys({L"b"}) && changed == 1 && multi->IsDropDownOpen(),
          "Space removes only the focused selection and keeps list open");
    filter->SetText(L"missing");
    Check(empty->IsVisible() && empty->GetText() == L"No matches" && !rows->IsVisible(),
          "unmatched filter displays an inert empty state");
    filter->SetText(L"a");
    static_cast<ui::CheckBox*>(rows->GetItemAt(0))->Activate();
    Check(multi->GetSelectedKeys() == Keys({L"a",L"b"}) && changed == 2, "duplicate labels retain distinct keys");
    popup->SendMessage(WM_KEYDOWN, VK_ESCAPE);
    Check(!multi->IsDropDownOpen() && changed == 2, "escape closes the popup and retains choices");
    popup = Open(multi);
    Check(filter->GetText().empty() && rows->GetItemAt(2)->IsVisible(), "reopen shows all choices");
    clear->Activate();
    Check(multi->GetSelectedKeys().empty() && !clear->IsEnabled() && changed == 3, "clear all once");
    multi->ClearSelection();
    tabs->SelectItem(1);
    Check(!multi->IsDropDownOpen() && !multi->OpenDropDown() && changed == 3, "hide closes popup");
    tabs->SelectItem(0);
    multi->SetSelectedKeys({L"b",L"c"}, false);
    multi->SetItems({{L"c",L"Renamed"}, {L"b",L"Second"}});
    Check(multi->GetSelectedKeys() == Keys({L"c",L"b"}) && summary->GetText().find(L"Renamed") == 0 && changed == 3,
          "rename and reorder preserve checked keys without firing a selection change");
    multi->SetItems({{L"b",L"Second"}});
    Check(multi->GetSelectedKeys() == Keys({L"b"}) && changed == 4, "remove stale keys with a single notification");
    popup = Open(multi);
    rows = dynamic_cast<ui::ListBox*>(popup->FindControl(L"choice_rows"));
    Check(rows && rows->GetCount() == 1 && static_cast<ui::CheckBox*>(rows->GetItemAt(0))->IsSelected(),
          "refresh popup after replacing items");
    multi->SetEnabled(false);
    Check(!multi->IsDropDownOpen() && !multi->OpenDropDown(), "disabled control has no popup");
    multi->SetEnabled(true);
    multi->DetachEvent(ui::kEventSelect);
}
} // namespace

void RunExtendedSearchTests()
{
    auto host = new SearchWindow;
    HWND hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create XML test window");
    host->GetRoot()->SetPos(ui::UiRect(0,0,380,220));
    auto box = dynamic_cast<ui::SearchBox*>(host->FindControl(L"q"));
    auto multi = dynamic_cast<ui::MultiSelectComboBox*>(host->FindControl(L"multi"));
    auto tabs = dynamic_cast<ui::TabBox*>(host->FindControl(L"tabs"));
    Check(box && multi && tabs, "XML factory constructs both search fields");
    CheckQuery(host, box);
    CheckMulti(multi, tabs);
    ::DestroyWindow(hwnd);
    std::puts("PASS: free-form search, IME commits and stable multi-select keys, popup filtering and keyboard actions");
}
