#pragma once
#include "../schema_form/schema_form.h"

namespace ui {

class SearchComboBox;

class CollectionEditor : public VBox {
public:
    using Records = std::vector<FormRecord>;
    using Saved = std::function<void(const Records&)>;
    CollectionEditor();
    bool Add(Control* child) override;
    bool AddField(const FieldDescriptor& field);
    SchemaForm* GetForm() const { return form_; }
    bool Load(const Records& records);
    const Records& GetSaved() const { return saved_; }
    Records GetDraft() const;
    int GetSelectedIndex() const { return selected_; }
    bool SelectRecord(int index);
    bool AddRecord(const FormRecord& initial = FormRecord());
    bool DuplicateRecord();
    bool RemoveRecord();
    bool MoveRecord(int delta);
    bool Save();
    void Cancel();
    void AttachSaved(Saved callback) { savedCallback_ = std::move(callback); }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    bool Capture();
    void Display(int index);
    void RefreshSelector();
    SchemaForm* form_;
    SearchComboBox* selector_;
    Button *duplicate_, *remove_, *up_, *down_;
    int selected_ = -1;
    Records saved_, draft_;
    std::wstring displayField_;
    Saved savedCallback_;
};

} // namespace ui
