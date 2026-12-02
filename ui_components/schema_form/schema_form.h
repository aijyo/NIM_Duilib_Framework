#pragma once
#include "duilib/UIlib.h"
#include <functional>
#include <map>

namespace ui {

class PropertyGrid;
class PropertyItem;
using FormRecord = std::map<std::wstring, std::wstring>;

struct FieldDescriptor {
    std::wstring key, label, type = L"text", defaultValue;
    std::wstring min, max, step, decimals, group, visibleWhen, readOnlyWhen;
    std::vector<std::pair<std::wstring, std::wstring>> options;
    bool required = false, readOnly = false;
};

class SchemaField : public Control {
public:
    SchemaField();
    const FieldDescriptor& GetDescriptor() const { return descriptor_; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    FieldDescriptor descriptor_;
};

class SchemaForm : public VBox {
public:
    using Validator = std::function<std::wstring(const FieldDescriptor&, const FormRecord&)>;
    using Saved = std::function<void(const FormRecord&)>;
    SchemaForm();
    bool Add(Control* child) override;
    bool AddField(const FieldDescriptor& field);
    const std::vector<FieldDescriptor>& GetFields() const { return fields_; }
    PropertyItem* GetField(const std::wstring& key) const;
    bool Load(const FormRecord& values);
    FormRecord GetDraft() const;
    const FormRecord& GetSaved() const { return saved_; }
    // Normalizes a record independently of the currently displayed record.
    bool NormalizeRecord(const FormRecord& source, FormRecord& normalized) const;
    bool ValidateRecord(const FormRecord& record, std::wstring& key, std::wstring& error);
    bool SetDraftValue(const std::wstring& key, const std::wstring& value);
    bool Save();
    void Cancel();
    void ShowError(const std::wstring& key, const std::wstring& error);
    const std::wstring& GetError() const { return error_; }
    void SetValidator(Validator callback) { validator_ = std::move(callback); }
    void AttachSaved(Saved callback) { savedCallback_ = std::move(callback); }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    void Display(const FormRecord& record);
    void UpdateConditions();
    std::vector<FieldDescriptor> fields_;
    FormRecord saved_;
    std::wstring error_;
    bool displaying_ = false;
    PropertyGrid* grid_;
    HBox* actions_;
    Label* feedback_;
    Validator validator_;
    Saved savedCallback_;
};
} // namespace ui
