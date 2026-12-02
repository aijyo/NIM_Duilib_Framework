#pragma once
#include "duilib/UIlib.h"
#include <functional>

namespace ui {

class ValidationField : public VBox {
public:
    // Return an empty string for a valid value, otherwise a user-facing error.
    using Validator = std::function<std::wstring(const std::wstring&)>;
    ValidationField();
    bool Add(Control* child) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    RichEdit* GetEditor() const;
    void FocusEditor();
    void SetValidator(const Validator& validator) { validator_ = validator; }
    bool Validate(bool focusOnError = false);
    static bool ValidateAll(Box* form);
    std::wstring GetError() const { return error_->GetText(); }
    void ClearError();

private:
    void ShowError(const std::wstring& message);
    void RefreshLabel();
    void Paint(IRenderContext* render, const UiRect& rect) override;
    Label *label_, *help_, *error_;
    bool required_ = false;
    std::wstring label_text_, required_message_;
    Validator validator_;
};

} // namespace ui
