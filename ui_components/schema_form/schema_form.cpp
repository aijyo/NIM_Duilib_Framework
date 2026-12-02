#include "stdafx.h"
#include "schema_form.h"
#include "../property_grid/property_grid.h"
#include "../input_popup.h"
#include "../spin_box/spin_box.h"

namespace ui {
namespace {
bool Condition(const std::wstring& expression, const FormRecord& values, bool fallback) {
    if (expression.empty()) return fallback;
    auto equal = expression.find(L'=');
    auto field = values.find(expression.substr(0, equal));
    return equal != std::wstring::npos && field != values.end() && field->second == expression.substr(equal + 1);
}
bool ValidCondition(const std::wstring& expression) {
    const auto equal = expression.find(L'=');
    return expression.empty() || (equal != 0 && equal != std::wstring::npos);
}
}

SchemaField::SchemaField() { SetVisible(false); }

void SchemaField::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"key") descriptor_.key = value;
    else if (name == L"label") descriptor_.label = value;
    else if (name == L"type") descriptor_.type = value;
    else if (name == L"defaultvalue") descriptor_.defaultValue = value;
    else if (name == L"group") descriptor_.group = value;
    else if (name == L"min") descriptor_.min = value;
    else if (name == L"max") descriptor_.max = value;
    else if (name == L"step") descriptor_.step = value;
    else if (name == L"decimals") descriptor_.decimals = value;
    else if (name == L"required") descriptor_.required = value == L"true";
    else if (name == L"readonly") descriptor_.readOnly = value == L"true";
    else if (name == L"visiblewhen") descriptor_.visibleWhen = value;
    else if (name == L"readonlywhen") descriptor_.readOnlyWhen = value;
    else if (name == L"options") {
        descriptor_.options.clear();
        size_t start = 0;
        while (start < value.size()) {
            const auto end = value.find(L'|', start);
            const auto option = value.substr(start, end - start);
            const auto equal = option.find(L'=');
            descriptor_.options.emplace_back(option.substr(0, equal),
                equal == std::wstring::npos ? option : option.substr(equal + 1));
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
    } else Control::SetAttribute(name, value);
}

SchemaForm::SchemaForm() : grid_(new PropertyGrid), actions_(new HBox), feedback_(new Label) {
    SetFixedHeight(DUI_LENGTH_AUTO, false);
    VBox::Add(grid_);
    feedback_->SetFixedHeight(24);
    feedback_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#a03228"));
    feedback_->SetVisible(false);
    VBox::Add(feedback_);
    actions_->SetFixedHeight(32);
    VBox::Add(actions_);
    for (const auto caption : {L"保存", L"取消"}) {
        auto button = new Button;
        button->SetText(caption);
        button->SetFixedWidth(64);
        button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
        button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        actions_->Add(button);
        const bool save = button == actions_->GetItemAt(0);
        button->AttachClick([this, save](EventArgs*) { if (save) Save(); else Cancel(); return true; });
    }
    grid_->AttachChange([this](const std::wstring&, const std::wstring&) { UpdateConditions(); });
}

bool SchemaForm::Add(Control* child) {
    auto field = dynamic_cast<SchemaField*>(child);
    if (!field || !AddField(field->GetDescriptor())) return false;
    field->SetVisible(false);
    return VBox::Add(field);
}

bool SchemaForm::AddField(const FieldDescriptor& field) {
    static const std::set<std::wstring> types = {L"text",L"bool",L"number",L"enum",L"color",
        L"path",L"file",L"folder",L"date",L"time",L"datetime",L"daterange",L"hotkey"};
    if (field.key.empty() || GetField(field.key) || !types.count(field.type) ||
        !ValidCondition(field.visibleWhen) || !ValidCondition(field.readOnlyWhen)) return false;
    std::unique_ptr<PropertyItem> item(new PropertyItem);
    item->SetAttribute(L"key",field.key);
    item->SetAttribute(L"label",field.label);
    item->SetAttribute(L"type",field.type);
    item->SetAttribute(L"group",field.group);
    if (!field.min.empty()) item->SetAttribute(L"min",field.min);
    if (!field.max.empty()) item->SetAttribute(L"max",field.max);
    if (!field.step.empty()) item->SetAttribute(L"step",field.step);
    if (!field.decimals.empty()) item->SetAttribute(L"decimals",field.decimals);
    if (!field.defaultValue.empty()) item->SetAttribute(L"defaultvalue",field.defaultValue);
    if (!item->SetEnumOptions(field.options) || !grid_->Add(item.get())) return false;
    auto row = item.release();
    fields_.push_back(field);
    auto existing = saved_.find(field.key);
    std::wstring canonical;
    if (existing != saved_.end() && row->NormalizeValue(existing->second,canonical)) {
        grid_->SetValue(field.key,canonical,false);
        existing->second = canonical;
    } else saved_[field.key] = row->GetDefaultValue();
    if (auto text = dynamic_cast<RichEdit*>(row->GetEditor())) {
        text->AttachTextChange([this](EventArgs*) { if (!displaying_) UpdateConditions(); return true; });
    }
    UpdateConditions();
    return true;
}

PropertyItem* SchemaForm::GetField(const std::wstring& key) const { return grid_->FindProperty(key); }

bool SchemaForm::NormalizeRecord(const FormRecord& source, FormRecord& normalized) const {
    FormRecord result = source;
    for (const auto& field : fields_) {
        auto row = GetField(field.key);
        auto found = source.find(field.key);
        if (found == source.end()) result[field.key] = row->GetDefaultValue();
        else if (!row->NormalizeValue(found->second, result[field.key])) return false;
    }
    normalized.swap(result);
    return true;
}

bool SchemaForm::Load(const FormRecord& values) {
    FormRecord canonical;
    if (!NormalizeRecord(values, canonical)) return false;
    saved_.swap(canonical);
    Display(saved_);
    return true;
}

void SchemaForm::Display(const FormRecord& record) {
    displaying_ = true;
    for (const auto& field : fields_) grid_->SetValue(field.key, record.at(field.key), false);
    displaying_ = false;
    UpdateConditions();
    ShowError(L"", L"");
}

FormRecord SchemaForm::GetDraft() const {
    FormRecord record = saved_;
    for (const auto& field : fields_) {
        auto row = GetField(field.key);
        auto edit = dynamic_cast<RichEdit*>(row->GetEditor());
        if (auto number = dynamic_cast<SpinBox*>(row->GetEditor())) edit = number->GetEditor();
        if (edit && edit->GetTextHost()) {
            auto raw = edit->GetText();
            std::wstring canonical;
            record[field.key] = row->NormalizeValue(raw, canonical) ? canonical : raw;
        } else record[field.key] = row->GetValue();
    }
    return record;
}

void SchemaForm::UpdateConditions() {
    const auto record = GetDraft();
    for (const auto& field : fields_) {
        auto row = GetField(field.key);
        row->SetVisible(Condition(field.visibleWhen, record, true));
        row->SetAttribute(L"readonly", field.readOnly || Condition(field.readOnlyWhen, record, false) ? L"true" : L"false");
    }
}

bool SchemaForm::SetDraftValue(const std::wstring& key, const std::wstring& value) {
    auto row = GetField(key);
    if (!row || row->IsReadOnly()) return false;
    return grid_->SetValue(key, value);
}

bool SchemaForm::ValidateRecord(const FormRecord& record, std::wstring& key, std::wstring& error) {
    auto alive = GetWeakFlag();
    auto validator = validator_;
    for (const auto& field : fields_) {
        if (!Condition(field.visibleWhen, record, true)) continue;
        key = field.key;
        auto found = record.find(key);
        std::wstring normalized;
        if (found == record.end() || !GetField(key)->NormalizeValue(found->second, normalized))
            error = L"请输入允许范围内的值";
        else if (field.required && normalized.find_first_not_of(L" \t\r\n") == std::wstring::npos)
            error = L"此项不能为空";
        else if (validator) {
            const FieldDescriptor descriptor = field;
            error = validator(descriptor, record);
            if (alive.expired()) return false;
        } else error.clear();
        if (!error.empty()) return false;
    }
    key.clear();
    error.clear();
    return true;
}

void SchemaForm::ShowError(const std::wstring& key, const std::wstring& error) {
    error_ = error;
    if (!error.empty() && !key.empty()) {
        auto descriptor = std::find_if(fields_.begin(), fields_.end(),
            [&](const FieldDescriptor& field) { return field.key == key; });
        if (descriptor != fields_.end()) error_ = (descriptor->label.empty() ? key : descriptor->label) + L" · " + error;
    }
    feedback_->SetText(error_);
    feedback_->SetToolTipText(error_);
    feedback_->SetVisible(!error_.empty());
    auto field = GetField(key);
    if (!error_.empty() && GetWindow() && field && field->GetEditor()->IsEnabled()) field->GetEditor()->SetFocus();
}

bool SchemaForm::Save() {
    auto draft = GetDraft();
    std::wstring key, error;
    auto alive = GetWeakFlag();
    if (!ValidateRecord(draft, key, error)) {
        if (!alive.expired()) ShowError(key, error);
        return false;
    }
    if (!Load(draft)) return false;
    auto callback = savedCallback_;
    if (callback) callback(draft);
    return true;
}

void SchemaForm::Cancel() { Display(saved_); }

void SchemaForm::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"showactions") actions_->SetVisible(value == L"true");
    else if (name == L"labelwidth" || name == L"groupclass" || name == L"labelclass" ||
             name == L"resetclass" || name == L"errorclass") grid_->SetAttribute(name,value);
    else VBox::SetAttribute(name,value);
}
} // namespace ui
