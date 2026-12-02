#include "duilib/UIlib.h"
#include "ui_components/tag/tag.h"
#include "ui_components/search_fields/search_fields.h"
#include <cstdio>
#include <cstdlib>

namespace {
void CheckTag(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "Tag: %s\n", message); std::exit(1); }
}

class TagWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimTagTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="460,160" shadowattached="false">
            <Class name="close_style" width="20"/>
            <VBox><Tag name="standalone" text="Example" closable="true"
                       closebuttonclass="close_style" fadealpha="true" selected="true" selectable="true"/>
                <MultiSelectComboBox name="tags" showtags="true" tagwidth="72"
                    selectedkeys="a|b|c" items="a=Same|b=Same|c=Third"/>
            </VBox></Window>)";
    }
};

ui::Tag* FindTag(ui::MultiSelectComboBox* field, const std::wstring& key)
{
    for (int i = 0; i < field->GetCount(); ++i) {
        auto tag = dynamic_cast<ui::Tag*>(field->GetItemAt(i));
        if (tag && tag->IsVisible() && tag->GetDataID() == key) return tag;
    }
    return nullptr;
}
}

void RunTagTests()
{
    auto host = new TagWindow;
    HWND hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    CheckTag(hwnd != nullptr, "create host window");
    ui::UiRect bounds(0, 0, 460, 160);
    ui::DpiManager::GetInstance()->ScaleRect(bounds);
    host->GetRoot()->SetPos(bounds);
    auto solo = dynamic_cast<ui::Tag*>(host->FindControl(L"standalone"));
    auto field = dynamic_cast<ui::MultiSelectComboBox*>(host->FindControl(L"tags"));
    CheckTag(solo && field && solo->IsClosable() && solo->IsSelected() && solo->IsSelectable(), "XML tag properties");
    int closeWidth = 20;
    CheckTag(solo->GetItemAt(0)->GetFixedWidth() == ui::DpiManager::GetInstance()->ScaleInt(closeWidth) &&
        solo->GetPos().GetWidth() > solo->GetItemAt(0)->GetFixedWidth(), "close button style and text measurement");
    int closed = 0;
    solo->AttachClose([&](ui::EventArgs* e) { CheckTag(e->pSender == solo, "close sender"); ++closed; return true; });
    solo->Activate();
    CheckTag(!solo->IsSelected(), "toggle selection");
    solo->SetFocus();
    host->SendMessage(WM_KEYDOWN, VK_DELETE);
    solo->Close();
    CheckTag(!solo->IsVisible() && closed == 1, "keyboard dismissal fires once");

    auto a = FindTag(field, L"a"), b = FindTag(field, L"b");
    CheckTag(a && b && a != b && a->GetText() == b->GetText(), "distinct keys with equal labels");
    int changes = 0;
    field->AttachSelectionChange([&](ui::EventArgs*) { ++changes; return true; });
    static_cast<ui::Button*>(b->GetItemAt(0))->Activate();
    CheckTag(field->GetSelectedKeys() == std::vector<std::wstring>({L"a",L"c"}) && changes == 1 &&
        !field->IsDropDownOpen(), "close removes its own key without opening the flyout");
    a->SetFocus();
    host->SendMessage(WM_KEYDOWN, VK_F4);
    CheckTag(field->IsDropDownOpen(), "focused tag opens choices with F4");
    field->CloseDropDown();
    ui::UiRect compact(0, 40, 150, 78);
    ui::DpiManager::GetInstance()->ScaleRect(compact);
    field->SetPos(compact);
    auto badge = static_cast<ui::Button*>(field->GetItemAt(field->GetCount() - 2));
    CheckTag(FindTag(field, L"a") && !FindTag(field, L"c") && badge->IsVisible() &&
        badge->GetText() == L"+1", "narrow field folds remaining tags");
    std::vector<ui::MultiSelectComboBox::Item> items;
    std::vector<std::wstring> keys;
    for (int i = 0; i < 1000; ++i) {
        keys.push_back(std::to_wstring(i));
        items.push_back({keys.back(), L"Item"});
    }
    const int oldCount = field->GetCount();
    field->SetItems(items, false);
    field->SetSelectedKeys(keys, false);
    CheckTag(field->GetCount() == oldCount && badge->GetText() == L"+999" && changes == 1,
        "1000 selections reuse existing visible tag slots");
    field->ClearSelection(false);
    CheckTag(!badge->IsVisible() && !FindTag(field, L"0"), "clear restores empty summary");
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML tags, selection and dismissal, duplicate labels, keyboard, overflow and slot reuse");
}
