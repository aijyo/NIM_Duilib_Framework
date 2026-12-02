#include "stdafx.h"
#include "validation_field.h"
#include "path_picker.h"
#include "../input_popup.h"
#include <cwctype>

namespace ui {
namespace {

RichEdit* EditorOf(Control* control) {
    if (auto* picker = dynamic_cast<PathPicker*>(control)) return picker->GetEditor();
    return dynamic_cast<RichEdit*>(control);
}

void ValidateChildren(Control* control, ValidationField*& first) {
    if (!control || !control->IsVisible() || !control->IsEnabled()) return;
    if (auto* field = dynamic_cast<ValidationField*>(control)) {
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
        if (e->pSender == GetEditor()) Validate();
        return true;
    });
    AttachBubbledEvent(kEventTextChange, [this](EventArgs* e) {
        if (e->pSender == GetEditor() && !GetError().empty()) Validate();
        return true;
    });
}

void ValidationField::Paint(IRenderContext* render, const UiRect& rect) {
    input_detail::EnsurePalette();
    VBox::Paint(render, rect);
}

bool ValidationField::Add(Control* child) {
    if (!EditorOf(child) || GetEditor()) return false;
    if (child->GetFixedHeight() == DUI_LENGTH_STRETCH) child->SetFixedHeight(36);
    return VBox::AddAt(child, 1);
}

RichEdit* ValidationField::GetEditor() const {
    return GetCount() > 1 ? EditorOf(GetItemAt(1)) : nullptr;
}

void ValidationField::FocusEditor() {
    if (auto* editor = GetEditor()) editor->SetFocus();
}

void ValidationField::ShowError(const std::wstring& message) {
    error_->SetText(message);
    error_->SetVisible(!message.empty());
    help_->SetVisible(message.empty() && !help_->GetText().empty());
}

void ValidationField::ClearError() { ShowError(L""); }

bool ValidationField::Validate(bool focusOnError) {
    std::wstring value;
    if (auto* picker = GetCount() > 1 ? dynamic_cast<PathPicker*>(GetItemAt(1)) : nullptr)
        value = picker->GetPath();
    else if (auto* editor = GetEditor()) {
        if (editor->GetTextHost()) value = editor->GetText();
    }
    std::wstring error;
    if (required_ && std::all_of(value.begin(), value.end(), [](wchar_t c) { return std::iswspace(c) != 0; }))
        error = required_message_.empty() ? L"此项不能为空。" : required_message_;
    else if (validator_) error = validator_(value);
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
