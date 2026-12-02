#include "stdafx.h"
#include "validation_field.h"
#include "path_picker.h"
#include "../input_popup.h"
#include "../color_picker/color_picker.h"
#include "../date_picker/date_picker.h"
#include "../date_range_picker/date_range_picker.h"
#include "../date_time_picker/date_time_picker.h"
#include "../hot_key_box/hot_key_box.h"
#include "../password_box/password_box.h"
#include "../range_slider/range_slider.h"
#include "../search_combo/search_combo.h"
#include "../search_fields/search_fields.h"
#include "../spin_box/spin_box.h"
#include "../time_picker/time_picker.h"
#include <cwctype>

namespace ui {
namespace {

RichEdit* EditorOf(Control* control) {
    if (auto* picker = dynamic_cast<PathPicker*>(control)) return picker->GetEditor();
    if (auto* date = dynamic_cast<DatePicker*>(control)) return date->GetEditor();
    if (auto* time = dynamic_cast<TimePicker*>(control)) return time->GetEditor();
    if (auto* instant = dynamic_cast<DateTimePicker*>(control)) return instant->GetEditor();
    if (auto* search = dynamic_cast<SearchBox*>(control)) return search->GetEditor();
    if (auto* choice = dynamic_cast<SearchComboBox*>(control)) return choice->GetEditor();
    if (auto* spin = dynamic_cast<SpinBox*>(control)) return spin->GetEditor();
    if (auto* password = dynamic_cast<PasswordBox*>(control)) return password->GetEditor();
    return dynamic_cast<RichEdit*>(control);
}

std::wstring ReadInput(Control* input) {
    if (auto* picker = dynamic_cast<PathPicker*>(input)) return picker->GetPath();
    if (auto* date = dynamic_cast<DatePicker*>(input)) return date->GetValue();
    if (auto* time = dynamic_cast<TimePicker*>(input)) return time->GetValue();
    if (auto* instant = dynamic_cast<DateTimePicker*>(input)) return instant->GetValue();
    if (auto* range = dynamic_cast<DateRangePicker*>(input)) return range->GetValueText();
    if (auto* calendar = dynamic_cast<Calendar*>(input)) return calendar->GetValue();
    if (auto* key = dynamic_cast<HotKeyBox*>(input)) return key->GetValue();
    if (auto* color = dynamic_cast<ColorPicker*>(input)) return ColorPicker::FormatColor(color->GetColor());
    if (auto* check = dynamic_cast<CheckBox*>(input)) return check->IsSelected() ? L"true" : L"";
    if (auto* check = dynamic_cast<CheckBoxBox*>(input)) return check->IsSelected() ? L"true" : L"";
    if (auto* combo = dynamic_cast<Combo*>(input)) return combo->GetText();
    if (auto* combo = dynamic_cast<SearchComboBox*>(input)) {
        const auto index = combo->GetCurSel();
        return index >= 0 ? combo->GetItems()[index] : std::wstring();
    }
    if (auto* multi = dynamic_cast<MultiSelectComboBox*>(input)) {
        std::wstring value;
        for (const auto& key : multi->GetSelectedKeys()) {
            if (!value.empty()) value += L'|';
            value += key;
        }
        return value;
    }
    if (auto* search = dynamic_cast<SearchBox*>(input)) return search->GetText();
    if (auto* spin = dynamic_cast<SpinBox*>(input)) return spin->FormatValue(spin->GetValue());
    if (auto* slider = dynamic_cast<Slider*>(input)) return std::to_wstring(slider->GetValue());
    if (auto* range = dynamic_cast<RangeSlider*>(input))
        return std::to_wstring(range->GetLowerValue()) + L"/" + std::to_wstring(range->GetUpperValue());
    if (auto* password = dynamic_cast<PasswordBox*>(input)) return password->GetText();
    if (auto* edit = dynamic_cast<RichEdit*>(input)) {
        if (edit->GetTextHost()) return edit->GetText();
    }
    return {};
}

void ValidateChildren(Control* control, ValidationField*& first) {
    if (!control || !control->IsVisible() || !control->IsEnabled()) return;
    if (auto* field = dynamic_cast<ValidationField*>(control)) {
        auto* input = field->GetInput();
        if (input && (!input->IsVisible() || !input->IsEnabled())) return;
        auto* editor = field->GetEditor();
        if (editor && (!editor->IsVisible() || !editor->IsEnabled())) return;
        if (!field->Validate() && !first) first = field;
    } else if (auto* box = dynamic_cast<Box*>(control)) {
        for (int i = 0; i < box->GetCount(); ++i) ValidateChildren(box->GetItemAt(i), first);
    }
}
}

ValidationField::ValidationField() : label_(new Label), help_(new Label), error_(new Label),
    required_message_(L"此项不能为空。") {
    SetFixedHeight(DUI_LENGTH_AUTO, false);
    GetLayout()->SetAttribute(L"childmargin", L"4");
    for (auto* line : {label_, help_, error_}) {
        line->SetFixedHeight(DUI_LENGTH_AUTO, false);
        line->SetMouseEnabled(false);
        line->SetTextStyle(DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        line->SetVisible(false);
        VBox::Add(line);
    }
    label_->SetMinHeight(22);
    help_->SetMinHeight(20);
    error_->SetMinHeight(20);
    label_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    help_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    error_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#a3322d"));
    AttachBubbledEvent(kEventKillFocus, [this](EventArgs* e) {
        auto* input = GetInput();
        for (auto* sender = e->pSender; input && sender; sender = sender->GetParent()) {
            if (sender == input) { Validate(); break; }
        }
        return true;
    });
    for (const auto event : {kEventTextChange, kEventValueChange, kEventSelect, kEventUnSelect}) {
        AttachBubbledEvent(event, [this](EventArgs* e) {
            if (!GetError().empty() && (e->pSender == GetInput() || reader_)) Validate();
            return true;
        });
    }
}

void ValidationField::Paint(IRenderContext* render, const UiRect& rect) {
    input_detail::EnsurePalette();
    VBox::Paint(render, rect);
}

bool ValidationField::Add(Control* child) {
    if (!child || GetInput()) return false;
    if (child->GetFixedHeight() == DUI_LENGTH_STRETCH) child->SetFixedHeight(36);
    return VBox::AddAt(child, 1);
}

Control* ValidationField::GetInput() const {
    return GetCount() == 4 ? GetItemAt(1) : nullptr;
}

RichEdit* ValidationField::GetEditor() const { return EditorOf(GetInput()); }

std::wstring ValidationField::GetValue() const {
    auto* input = GetInput();
    if (!input) return {};
    auto reader = reader_;
    return reader ? reader(input) : ReadInput(input);
}

void ValidationField::FocusEditor() {
    auto* input = GetInput();
    if (!input) return;
    auto focus = focus_;
    if (focus) focus(input);
    else if (auto* editor = GetEditor()) editor->SetFocus();
    else if (auto* calendar = dynamic_cast<Calendar*>(input)) calendar->FocusDate();
    else input->SetFocus();
}

void ValidationField::ShowError(const std::wstring& message) {
    error_->SetText(message);
    error_->SetVisible(!message.empty());
    help_->SetVisible(message.empty() && !help_->GetText().empty());
}

void ValidationField::ClearError() { ShowError(L""); }

bool ValidationField::Validate(bool focusOnError) {
    const auto alive = GetWeakFlag();
    const auto value = GetValue();
    if (alive.expired()) return false;
    std::wstring error;
    if (required_ && std::all_of(value.begin(), value.end(), [](wchar_t c) { return std::iswspace(c) != 0; }))
        error = required_message_.empty() ? L"此项不能为空。" : required_message_;
    else if (validator_) {
        auto validator = validator_;
        error = validator(value);
        if (alive.expired()) return false;
    }
    ShowError(error);
    if (focusOnError && !error.empty()) FocusEditor();
    return error.empty();
}

bool ValidationField::ValidateAll(Box* form) {
    ValidationField* first = nullptr;
    ValidateChildren(form, first);
    if (first) first->FocusEditor();
    return first == nullptr;
}

void ValidationField::RefreshLabel() {
    label_->SetText(required_ && !label_text_.empty() ? label_text_ + L" *" : label_text_);
    label_->SetVisible(!label_text_.empty());
}

void ValidationField::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"label") { label_text_ = value; RefreshLabel(); }
    else if (name == L"required") { required_ = value == L"true"; RefreshLabel(); }
    else if (name == L"help") {
        help_->SetText(value);
        help_->SetVisible(!value.empty() && GetError().empty());
    } else if (name == L"requiredmessage") required_message_ = value;
    else if (name == L"labelclass") input_detail::SetPartClass(label_, this, value);
    else if (name == L"helpclass") input_detail::SetPartClass(help_, this, value);
    else if (name == L"errorclass") input_detail::SetPartClass(error_, this, value);
    else VBox::SetAttribute(name, value);
}

} // namespace ui
