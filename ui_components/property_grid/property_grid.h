#pragma once
#include "duilib/UIlib.h"
#include <functional>

namespace ui {

class PropertyGrid;
class SpinBox;
class SearchComboBox;

class PropertyItem : public VBox {
public:
    enum class Type { Text, Bool, Number, Enum, Color, File, Folder, Date, Time, DateTime, DateRange, HotKey };
    PropertyItem();
    const std::wstring& GetKey() const { return key_; }
    const std::wstring& GetValue() const { return value_; }
    const std::wstring& GetDefaultValue() const { return default_; }
    std::wstring GetError() const;
    bool SetEnumOptions(const std::vector<std::pair<std::wstring, std::wstring>>& options);
    bool NormalizeValue(const std::wstring& raw, std::wstring& canonical) const { return editor_ && Normalize(raw, canonical); }
    Type GetType() const { return type_; }
    bool IsReadOnly() const { return readOnly_; }
    Control* GetEditor() const { return editor_; }
    Button* GetResetButton() const { return reset_; }
    void SetEnabled(bool enabled) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    friend class PropertyGrid;
    void AttachTo(PropertyGrid* grid);
    template<class T> T* CreateValueEditor();
    bool Store(const std::wstring& proposed, bool notify, bool fromEditor);
    bool Normalize(const std::wstring& raw, std::wstring& canonical) const;
    void DisplayValue();
    void ShowError(const std::wstring& message);
    void UpdateEnabled();

    Type type_ = Type::Text;
    std::wstring key_, caption_, group_, value_, default_, editorClass_;
    std::vector<std::wstring> options_, optionLabels_;
    double min_ = 0, max_ = 100, step_ = 1;
    int decimals_ = 0;
    bool hasValue_ = false, hasDefault_ = false, readOnly_ = false, required_ = false, syncing_ = false;
    PropertyGrid* grid_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> gridLife_;
    Control* editor_ = nullptr;
    Label* captionLabel_ = nullptr;
    Button* reset_ = nullptr;
    Label* error_ = nullptr;
};

class PropertyGrid : public VBox {
public:
    using Validator = std::function<std::wstring(const std::wstring& key, const std::wstring& value)>;
    using Change = std::function<void(const std::wstring& key, const std::wstring& value)>;

    PropertyGrid();
    bool Add(Control* child) override;
    PropertyItem* FindProperty(const std::wstring& key) const;
    std::wstring GetValue(const std::wstring& key) const;
    bool SetValue(const std::wstring& key, const std::wstring& value, bool notify = true);
    bool ResetValue(const std::wstring& key, bool notify = true);
    void SetValidator(Validator validator) { validator_ = std::move(validator); }
    void AttachChange(Change callback) { if (callback) changes_.push_back(std::move(callback)); }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    friend class PropertyItem;
    void Notify(std::wstring key, std::wstring value);
    Validator validator_;
    std::vector<Change> changes_;
    std::wstring groupClass_, labelClass_, resetClass_, errorClass_;
    int labelWidth_ = 104;
};

} // namespace ui
