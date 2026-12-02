#include "ui_components/advanced_controls.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "Migration forms: %s\n", message);
        std::exit(1);
    }
}

class FormWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimMigrationForms"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="750,660" shadowattached="false"><VBox name="form">
            <ValidationField name="day" required="true"><DatePicker/></ValidationField>
            <ValidationField name="mode" required="true"><SearchComboBox/></ValidationField>
            <ValidationField name="filters" required="true"><MultiSelectComboBox/></ValidationField>
            <ValidationField name="consent" required="true"><ToggleSwitch/></ValidationField>
            <ValidationField name="custom" required="true"><HBox><Button name="target"/></HBox></ValidationField>
            <PropertyGrid name="grid">
              <PropertyItem key="source" type="file" defaultvalue="saved.xml"/>
              <PropertyItem key="folder" type="folder" value="C:\data"/>
              <PropertyItem key="start" type="date" defaultvalue="2024-02-29"/>
              <PropertyItem key="run" type="datetime" defaultvalue="2024-02-29 10:15"/>
              <PropertyItem key="hour" type="time" defaultvalue="08:00"/>
              <PropertyItem key="span" type="daterange" defaultvalue="2024-02-27/2024-02-29"/>
              <PropertyItem key="shortcut" type="hotkey" defaultvalue="shift+ctrl+f2"/>
            </PropertyGrid>
        </VBox></Window>)";
    }
};

void CheckValidation(FormWindow* window)
{
    auto form = static_cast<ui::Box*>(window->FindControl(L"form"));
    auto day = static_cast<ui::ValidationField*>(window->FindControl(L"day"));
    auto mode = static_cast<ui::ValidationField*>(window->FindControl(L"mode"));
    auto filters = static_cast<ui::ValidationField*>(window->FindControl(L"filters"));
    auto consent = static_cast<ui::ValidationField*>(window->FindControl(L"consent"));
    auto custom = static_cast<ui::ValidationField*>(window->FindControl(L"custom"));
    auto date = dynamic_cast<ui::DatePicker*>(day->GetInput());
    auto combo = dynamic_cast<ui::SearchComboBox*>(mode->GetInput());
    auto multi = dynamic_cast<ui::MultiSelectComboBox*>(filters->GetInput());
    auto toggle = dynamic_cast<ui::ToggleSwitch*>(consent->GetInput());
    auto customFocus = window->FindControl(L"target");
    Require(date && combo && multi && toggle && customFocus, "bind composite XML inputs");
    std::wstring customValue;
    custom->SetValueReader([&](ui::Control* input) {
        Require(input == custom->GetInput(), "reader receives its custom child");
        return customValue;
    });
    custom->SetFocusAction([customFocus](ui::Control*) { customFocus->SetFocus(); });
    Require(!ui::ValidationField::ValidateAll(form) && window->GetFocus() == date->GetEditor(),
            "required composites focus the first text editor");
    date->SetValue(L"2024-02-29");
    Require(day->GetError().empty() && day->GetValue() == L"2024-02-29", "date change revalidates");
    combo->SetItems({L"Alpha", L"Beta"});
    combo->SelectItem(1);
    Require(mode->GetError().empty() && mode->GetValue() == L"Beta", "selection revalidates");
    multi->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}});
    multi->SetSelectedKeys({L"b", L"a"});
    Require(filters->GetError().empty() && filters->GetValue() == L"a|b", "multi returns ordered stable keys");
    toggle->Selected(true, true);
    Require(consent->GetError().empty() && consent->GetValue() == L"true", "required toggle revalidates");
    Require(!ui::ValidationField::ValidateAll(form) && window->GetFocus() == customFocus,
            "custom value and focus participate in whole-form validation");
    customValue = L"ready";
    window->SendNotify(customFocus, ui::kEventValueChange);
    Require(custom->GetError().empty() && ui::ValidationField::ValidateAll(form), "custom descendant event revalidates");
    toggle->Selected(false, true);
    Require(!consent->Validate() && consent->GetValue().empty(), "unchecked consent is missing");
    toggle->SetEnabled(false);
    Require(ui::ValidationField::ValidateAll(form), "disabled composite skipped");
    custom->SetValueReader({});
    custom->SetFocusAction({});
}

void CheckProperties(FormWindow* window)
{
    auto* grid = dynamic_cast<ui::PropertyGrid*>(window->FindControl(L"grid"));
    Require(grid && grid->GetCount() == 7, "construct all picker properties from XML");
    auto source = dynamic_cast<ui::PathPicker*>(grid->FindProperty(L"source")->GetEditor());
    auto folder = dynamic_cast<ui::PathPicker*>(grid->FindProperty(L"folder")->GetEditor());
    auto day = dynamic_cast<ui::DatePicker*>(grid->FindProperty(L"start")->GetEditor());
    auto dateTime = dynamic_cast<ui::DateTimePicker*>(grid->FindProperty(L"run")->GetEditor());
    auto time = dynamic_cast<ui::TimePicker*>(grid->FindProperty(L"hour")->GetEditor());
    auto range = dynamic_cast<ui::DateRangePicker*>(grid->FindProperty(L"span")->GetEditor());
    auto key = dynamic_cast<ui::HotKeyBox*>(grid->FindProperty(L"shortcut")->GetEditor());
    Require(source && folder && day && dateTime && time && range && key, "use typed, interactive editors");
    Require(source->GetPath() == L"saved.xml" && folder->GetPath() == L"C:\\data" &&
            dateTime->GetValue() == L"2024-02-29 10:15:00" && time->GetValue() == L"08:00:00" &&
            key->GetValue() == L"Ctrl+Shift+F2" && range->GetEndDate() == L"2024-02-29", "canonical XML defaults");
    int changes = 0;
    grid->AttachChange([&](const std::wstring&, const std::wstring&) { ++changes; });
    grid->SetValidator([](const std::wstring& id, const std::wstring& value) {
        if (id == L"shortcut" && value == L"F1") return std::wstring(L"reserved");
        if (id == L"source" && value.find(L".xml") == std::wstring::npos) return std::wstring(L"XML required");
        return std::wstring();
    });
    source->SetPath(L"new");
    Require(grid->GetValue(L"source") == L"saved.xml" && source->GetPath() == L"new" &&
            !grid->FindProperty(L"source")->GetError().empty(), "typing can complete an invalid path draft");
    source->SetPath(L"new.xml");
    key->SetValue(L"F1", true);
    Require(source->GetPath() == grid->GetValue(L"source") && key->GetValue() == L"Ctrl+Shift+F2" &&
            changes == 1 && grid->FindProperty(L"shortcut")->GetError() == L"reserved", "validation rollback");
    Require(!grid->SetValue(L"shortcut", L"Ctrl+Bogus") && !grid->SetValue(L"start", L"2023-02-29") &&
            !grid->SetValue(L"span", L"2024-03-01/2024-02-28") && !grid->SetValue(L"hour", L"24:10"),
            "invalid typed values do not commit");
    Require(grid->SetValue(L"shortcut", L"ctrl+k") && key->GetValue() == L"Ctrl+K" &&
            grid->ResetValue(L"shortcut") && key->GetValue() == L"Ctrl+Shift+F2", "normalize and restore shortcut");
    Require(grid->SetValue(L"span", L"") && range->GetValueText().empty() && grid->ResetValue(L"span") &&
            range->GetStartDate() == L"2024-02-27", "clear then restore a date range");
    Require(time->SetValue(L"12:34:56") && grid->GetValue(L"hour") == L"12:34:56", "typed time commits seconds");
    Require(day->SetValue(L"2024-03-01") && grid->GetValue(L"start") == L"2024-03-01", "calendar commits");
    Require(grid->SetValue(L"run", L"2024-05-01 09:05") && dateTime->GetValue() == L"2024-05-01 09:05:00",
            "date/time canonicalization");
    day->SetRange(L"2024-03-01", L"2024-06-01");
    Require(!grid->SetValue(L"start", L"2024-12-01") && grid->GetValue(L"start") == day->GetValue(),
            "grid honors the active editor bounds");
}

} // namespace

void RunMigrationFormTests()
{
    auto* window = new FormWindow;
    auto hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Require(hwnd != nullptr, "create window");
    CheckValidation(window);
    CheckProperties(window);
    ::DestroyWindow(hwnd);
    std::puts("PASS: composite field validation and typed property values");
}
