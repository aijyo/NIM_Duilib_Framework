#pragma once

#include "duilib/UIlib.h"
#include "../flyout/flyout.h"

namespace ui {

// Accepts 24-hour HH:mm, HH:mm:ss, or an empty selection. GetValue follows
// the displayed precision. Changing precision alone preserves stored seconds.
class TimePicker : public HBox {
public:
    TimePicker();
    static bool IsValidTime(const std::wstring& text);
    const std::wstring& GetValue() const { return value_; }
    bool SetValue(const std::wstring& value, bool notify = true);
    bool IsShowSeconds() const { return show_seconds_; }
    void SetShowSeconds(bool show);
    RichEdit* GetEditor() const { return edit_; }
    bool CommitEdit();
    void OpenDropDown();
    void CloseDropDown() { flyout_.Close(); }
    bool IsDropDownOpen() const { return flyout_.IsOpen(); }
    HWND GetPopupHWND() const { return flyout_.GetPopupHWND(); }
    void AttachValueChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetEnabled(bool enabled) override;

private:
    void Paint(IRenderContext* render, const UiRect& rect) override;
    void BuildPopup();
    void Confirm();
    void UpdateText();
    void ApplyItemClass();

    RichEdit* edit_;
    Button* arrow_;
    bool show_seconds_ = false;
    std::wstring full_value_, value_, item_class_, confirm_class_;
    std::wstring confirm_text_ = L"\u786e\u5b9a";
    VBox* columns_[3] = {};
    ListBox* lists_[3] = {};
    Button* confirm_ = nullptr;
    Flyout flyout_;
};

} // namespace ui
