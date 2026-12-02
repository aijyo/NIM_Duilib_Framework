#include "stdafx.h"
#include "collection_editor.h"
#include "../search_combo/search_combo.h"
#include "../input_popup.h"

namespace ui {
namespace {
Button* Action(HBox* parent, const std::wstring& label, const EventCallback& callback) {
    auto button = new Button;
    button->SetText(label);
    button->SetFixedWidth(54);
    button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    button->AttachClick(callback);
    parent->Add(button);
    return button;
}
}

CollectionEditor::CollectionEditor() : form_(new SchemaForm), selector_(new SearchComboBox) {
    SetFixedHeight(DUI_LENGTH_AUTO, false);
    VBox::Add(selector_);
    auto commands = new HBox;
    commands->SetFixedHeight(30);
    VBox::Add(commands);
    Action(commands,L"新增",[this](EventArgs*) { AddRecord(); return true; });
    duplicate_ = Action(commands,L"复制",[this](EventArgs*) { DuplicateRecord(); return true; });
    remove_ = Action(commands,L"删除",[this](EventArgs*) { RemoveRecord(); return true; });
    up_ = Action(commands,L"上移",[this](EventArgs*) { MoveRecord(-1); return true; });
    down_ = Action(commands,L"下移",[this](EventArgs*) { MoveRecord(1); return true; });
    form_->SetAttribute(L"showactions",L"false");
    VBox::Add(form_);
    auto actions = new HBox;
    actions->SetFixedHeight(32);
    VBox::Add(actions);
    Action(actions,L"保存",[this](EventArgs*) { Save(); return true; });
    Action(actions,L"取消",[this](EventArgs*) { Cancel(); return true; });
    selector_->AttachSelect([this](EventArgs*) { SelectRecord(selector_->GetCurSel()); return true; });
    Display(-1);
}

bool CollectionEditor::Add(Control* child) { return form_->Add(child); }
bool CollectionEditor::AddField(const FieldDescriptor& field) { return form_->AddField(field); }

bool CollectionEditor::Load(const Records& records) {
    Records normalized;
    for (const auto& record : records) {
        FormRecord canonical;
        if (!form_->NormalizeRecord(record, canonical)) return false;
        normalized.push_back(std::move(canonical));
    }
    saved_.swap(normalized);
    Cancel();
    return true;
}

bool CollectionEditor::Capture() {
    if (selected_ < 0) return true;
    auto record = form_->GetDraft();
    FormRecord canonical;
    if (!form_->NormalizeRecord(record, canonical)) {
        std::wstring key, error;
        auto alive = GetWeakFlag();
        form_->ValidateRecord(record,key,error);
        if (alive.expired()) return false;
        form_->ShowError(key, error.empty() ? L"请检查字段值" : error);
        selector_->SelectItem(selected_,false);
        return false;
    }
    draft_[selected_] = std::move(canonical);
    return true;
}

CollectionEditor::Records CollectionEditor::GetDraft() const {
    Records result = draft_;
    if (selected_ >= 0) result[selected_] = form_->GetDraft();
    return result;
}

void CollectionEditor::RefreshSelector() {
    std::vector<std::wstring> labels;
    for (const auto& row : draft_) {
        const auto field = row.find(displayField_);
        labels.push_back(field != row.end() && !field->second.empty() ? field->second :
            L"#" + std::to_wstring(labels.size() + 1));
    }
    selector_->SetItems(labels);
    selector_->SelectItem(selected_, false);
    selector_->SetEnabled(!draft_.empty());
    duplicate_->SetEnabled(selected_ >= 0);
    remove_->SetEnabled(selected_ >= 0);
    up_->SetEnabled(selected_ > 0);
    down_->SetEnabled(selected_ >= 0 && selected_ + 1 < static_cast<int>(draft_.size()));
}

void CollectionEditor::Display(int index) {
    selected_ = index;
    form_->SetVisible(index >= 0);
    form_->Load(index >= 0 ? draft_[index] : FormRecord());
    RefreshSelector();
}

bool CollectionEditor::SelectRecord(int index) {
    if (index < 0 || index >= static_cast<int>(draft_.size())) return false;
    if (index == selected_) return true;
    if (!Capture()) return false;
    Display(index);
    return true;
}

bool CollectionEditor::AddRecord(const FormRecord& initial) {
    FormRecord canonical;
    if (!form_->NormalizeRecord(initial, canonical)) return false;
    if (!Capture()) return false;
    draft_.push_back(std::move(canonical));
    Display(static_cast<int>(draft_.size()) - 1);
    return true;
}

bool CollectionEditor::DuplicateRecord() {
    if (selected_ < 0) return false;
    if (!Capture()) return false;
    const FormRecord copy = draft_[selected_];
    draft_.insert(draft_.begin() + selected_ + 1, copy);
    Display(selected_ + 1);
    return true;
}

bool CollectionEditor::RemoveRecord() {
    if (selected_ < 0) return false;
    draft_.erase(draft_.begin() + selected_);
    Display((std::min)(selected_, static_cast<int>(draft_.size()) - 1));
    return true;
}

bool CollectionEditor::MoveRecord(int delta) {
    if (selected_ < 0 || delta < -selected_ || delta >= static_cast<int>(draft_.size()) - selected_) return false;
    if (!Capture()) return false;
    const int index = selected_ + delta;
    auto row = std::move(draft_[selected_]);
    draft_.erase(draft_.begin() + selected_);
    draft_.insert(draft_.begin() + index, std::move(row));
    Display(index);
    return true;
}

bool CollectionEditor::Save() {
    if (!Capture()) return false;
    auto alive = GetWeakFlag();
    for (int i = 0; i < static_cast<int>(draft_.size()); ++i) {
        std::wstring key, error;
        const FormRecord record = draft_[i];
        if (!form_->ValidateRecord(record, key, error)) {
            if (alive.expired()) return false;
            Display(i);
            form_->ShowError(key, error);
            return false;
        }
    }
    saved_ = draft_;
    Display(selected_);
    auto callback = savedCallback_;
    if (callback) {
        const Records snapshot = saved_;
        callback(snapshot);
    }
    return true;
}

void CollectionEditor::Cancel() {
    draft_ = saved_;
    Display(draft_.empty() ? -1 : (std::max)(0,(std::min)(selected_,static_cast<int>(draft_.size()) - 1)));
}

void CollectionEditor::SetAttribute(const std::wstring& name, const std::wstring& value) {
    if (name == L"displayfield") { displayField_ = value; RefreshSelector(); }
    else VBox::SetAttribute(name,value);
}
} // namespace ui
