#include "ui_components/expander/expander.h"
#include "ui_components/property_grid/property_grid.h"
#include "ui_components/search_combo/search_combo.h"
#include "ui_components/spin_box/spin_box.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool ok, const char* message)
{
    if (!ok) {
        std::fprintf(stderr, "Extended properties: %s\n", message);
        std::exit(1);
    }
}

class PropertiesWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimExtendedPropertyRegression"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="600,580" shadowattached="false">
           <Class name="section_header" height="41"/>
           <Class name="reset_button" width="67"/>
           <Class name="field_editor" height="32"/>
           <VBox>
             <PropertyGrid name="grid" labelwidth="98" groupclass="section_header" resetclass="reset_button">
               <PropertyItem group="Basic" key="title" label="Title" value="Alpha" defaultvalue="Initial" required="true" editorclass="field_editor"/>
               <PropertyItem group="Basic" key="live" type="bool" value="false"/>
               <PropertyItem group="Details" key="weight" type="number" min="0" max="5" decimals="1" step="0.5" value="1.5"/>
               <PropertyItem group="Basic" key="mode" type="enum" items="Draft|Review|Done" value="Draft"/>
               <PropertyItem key="serial" label="Serial" readonly="true" value="123" defaultvalue="0"/>
             </PropertyGrid>
             <PropertyGrid name="other"><PropertyItem key="title" value="Other"/></PropertyGrid>
             <Expander name="extra" title="Advanced" headerheight="36" height="96" expanded="false">
               <HBox height="44"><RichEdit name="note" multiline="false" text="retained"/></HBox>
               <Button name="body_button" height="16" text="Body command"/>
             </Expander>
             <Button name="after" height="26" text="Next"/>
           </VBox>
        </Window>)";
    }
};

int Scaled(int value) { return ui::DpiManager::GetInstance()->ScaleInt(value); }

void Layout(PropertiesWindow* window)
{
    RECT client{};
    ::GetClientRect(window->GetHWND(), &client);
    window->GetRoot()->SetPos(ui::UiRect(0, 0, client.right, client.bottom));
}

void Click(PropertiesWindow* window, ui::Control* target)
{
    Layout(window);
    const auto r = target->GetPos(true);
    const ui::CPoint p((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    Require(target->IsVisible() && target->IsEnabled() && window->FindControl(p) == target, "mouse target is reachable");
    const auto point = MAKELPARAM(p.x, p.y);
    window->SendMessage(WM_MOUSEMOVE, 0, point);
    window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
    window->SendMessage(WM_LBUTTONUP, 0, point);
}

void CheckProperties(PropertiesWindow* window)
{
    auto grid = dynamic_cast<ui::PropertyGrid*>(window->FindControl(L"grid"));
    auto other = dynamic_cast<ui::PropertyGrid*>(window->FindControl(L"other"));
    Require(grid && other && grid->GetCount() == 3, "nonadjacent items share their named group");
    auto group = dynamic_cast<ui::Expander*>(grid->GetItemAt(0));
    Require(group && group->GetCount() == 3 && group->GetHeaderButton()->GetFixedHeight() == Scaled(41),
            "local XML group class and child ownership");
    auto title = grid->FindProperty(L"title"), live = grid->FindProperty(L"live");
    auto weight = grid->FindProperty(L"weight"), mode = grid->FindProperty(L"mode"), serial = grid->FindProperty(L"serial");
    Require(title && live && weight && mode && serial, "all XML property keys");
    auto entry = dynamic_cast<ui::RichEdit*>(title->GetEditor());
    auto check = dynamic_cast<ui::CheckBox*>(live->GetEditor());
    auto spin = dynamic_cast<ui::SpinBox*>(weight->GetEditor());
    auto select = dynamic_cast<ui::SearchComboBox*>(mode->GetEditor());
    Require(entry && check && spin && select && serial->IsReadOnly() && !serial->GetEditor()->IsEnabled() &&
            !serial->GetResetButton()->IsEnabled(), "native typed editors and read-only row");
    Require(entry->GetText() == L"Alpha" && title->GetDefaultValue() == L"Initial" &&
            entry->GetFixedHeight() == Scaled(32) && title->GetResetButton()->GetFixedWidth() == Scaled(67),
            "initial value and window-local editor and command classes");
    Require(other->GetValue(L"title") == L"Other" && !grid->ResetValue(L"serial") &&
            !grid->SetValue(L"missing", L"x") && !grid->SetValue(L"weight", L"5.6") &&
            !grid->SetValue(L"mode", L"unknown"), "isolation and invalid or immutable values");
    ui::PropertyItem duplicate;
    duplicate.SetAttribute(L"key", L"title");
    Require(!grid->Add(&duplicate), "duplicate property key rejected");
    grid->SetEnabled(false);
    Require(!entry->IsEnabled() && !check->IsEnabled(), "grid disables editable fields");
    grid->SetEnabled(true);
    Require(entry->IsEnabled() && !serial->GetEditor()->IsEnabled() && !serial->GetResetButton()->IsEnabled(),
            "re-enabling a grid preserves read-only fields");

    auto events = std::make_shared<std::vector<std::pair<std::wstring, std::wstring>>>();
    grid->AttachChange([events](const std::wstring& key, const std::wstring& value) { events->emplace_back(key, value); });
    grid->SetValidator([](const std::wstring& key, const std::wstring& value) -> std::wstring {
        if (key == L"title" && value == L"Reserved") return L"Reserved title";
        if (key == L"weight" && value == L"2.5") return L"Reserved weight";
        return {};
    });
    auto enter = [window]() { window->SendMessage(WM_KEYDOWN, VK_RETURN); };
    entry->SetFocus();
    entry->SetText(L" ");
    enter();
    Require(title->GetValue() == L"Alpha" && !title->GetError().empty() && events->empty(), "required field preserves draft");
    entry->SetText(L"Reserved");
    enter();
    Require(entry->GetText() == L"Reserved" && title->GetError() == L"Reserved title" && events->empty(), "custom validator rejects draft");
    entry->SetText(L"Revised");
    enter();
    Require(title->GetValue() == L"Revised" && title->GetError().empty() && events->size() == 1 &&
            events->back().first == L"title" && events->back().second == L"Revised", "commit by Enter carries key and value");
    entry->SetText(L"On blur");
    group->GetHeaderButton()->SetFocus();
    Require(title->GetValue() == L"On blur" && events->size() == 2, "commit text on focus loss");
    Click(window, title->GetResetButton());
    Require(title->GetValue() == L"Initial" && entry->GetText() == L"Initial" && events->size() == 3 &&
            !title->GetResetButton()->IsEnabled(), "single-item reset and redraw");
    Click(window, check);
    Require(check->IsSelected() && live->GetValue() == L"true" && events->size() == 4, "mouse toggles Boolean editor");
    spin->GetEditor()->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_UP);
    Require(weight->GetValue() == L"2.0" && events->size() == 5, "step numeric value with keyboard");
    window->SendMessage(WM_KEYDOWN, VK_UP);
    Require(spin->GetValue() == 2.0 && weight->GetError() == L"Reserved weight" && events->size() == 5,
            "rejected numeric edit restores the native editor and emits no change");
    select->OpenDropDown();
    window->SendMessage(WM_KEYDOWN, VK_DOWN);
    enter();
    Require(!select->IsDropDownOpen() && mode->GetValue() == L"Review" && events->size() == 6,
            "commit enum using the live choice list");
    Require(grid->SetValue(L"serial", L"456", false) && grid->GetValue(L"serial") == L"456" &&
            grid->ResetValue(L"mode", false) && select->GetCurSel() == 0 && events->size() == 6 &&
            other->GetValue(L"title") == L"Other", "silent model updates and isolation");
    Click(window, group->GetHeaderButton());
    Require(!group->IsExpanded() && !entry->IsVisible() && spin->IsVisible(), "collapse just one property group");
}

void CheckExpander(PropertiesWindow* window)
{
    auto panel = dynamic_cast<ui::Expander*>(window->FindControl(L"extra"));
    auto edit = dynamic_cast<ui::RichEdit*>(window->FindControl(L"note"));
    auto next = window->FindControl(L"after");
    Require(panel && edit && next && !panel->IsExpanded() && !edit->IsVisible() && panel->GetCount() == 2,
            "initially collapsed, multiple arbitrary XML children");
    Layout(window);
    int collapsedY = next->GetPos().top;
    auto events = std::make_shared<std::vector<bool>>();
    panel->AttachExpanded([events](ui::EventArgs* e) { events->push_back(e->wParam != 0); return true; });
    panel->GetHeaderButton()->SetFocus();
    window->SendMessage(WM_KEYDOWN, VK_RIGHT);
    Layout(window);
    Require(panel->IsExpanded() && edit->IsVisible() && next->GetPos().top - collapsedY == Scaled(96) - Scaled(36),
            "open by Right and restore explicit expanded height");
    edit->SetFocus();
    edit->SetText(L"Keep me");
    panel->SetExpanded(false);
    Layout(window);
    Require(window->GetFocus() == panel->GetHeaderButton() && !edit->IsVisible() && next->GetPos().top == collapsedY,
            "collapsing returns descendant focus and reclaims layout space");
    window->SendMessage(WM_KEYDOWN, VK_SPACE);
    Require(panel->IsExpanded() && edit->GetText() == L"Keep me", "Space opens and preserves nested text");
    window->SendMessage(WM_KEYDOWN, VK_LEFT);
    panel->SetExpanded(false);
    Require(*events == std::vector<bool>({true,false,true,false}), "one event per actual transition");
    panel->SetExpanded(true, false);
    Require(events->size() == 4 && panel->GetContent()->GetCount() == 2, "silent expansion retains arbitrary children");
}

} // namespace

void RunExtendedPropertyTests()
{
    auto window = new PropertiesWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create property fixture");
    Layout(window);
    CheckProperties(window);
    CheckExpander(window);
    ::DestroyWindow(hwnd);
    std::puts("PASS: grouped property edits, validation, reset, expander geometry, keyboard and focus");
}
