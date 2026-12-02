#pragma once
#include "../date_picker/date_picker.h"
#include "../flyout/flyout.h"

namespace ui {

// Inclusive start and end dates in yyyy-MM-dd. Two empty strings clear the value.
class DateRangePicker : public Button {
public:
    DateRangePicker();
    DateRangePicker(const DateRangePicker&) = delete;
    const std::wstring& GetStartDate() const { return start_; }
    const std::wstring& GetEndDate() const { return end_; }
    bool SetValue(const std::wstring& start, const std::wstring& end, bool notify = true);
    // Empty or ISO start/end (yyyy-MM-dd/yyyy-MM-dd), with both dates inclusive.
    std::wstring GetValueText() const;
    bool ParseValueText(const std::wstring& text, std::wstring& start, std::wstring& end) const;
    bool SetValueText(const std::wstring& text, bool notify = true);
    bool SetRange(const std::wstring& minimum, const std::wstring& maximum);
    void OpenDropDown();
    void CloseDropDown();
    bool IsDropDownOpen() const { return flyout_.IsOpen(); }
    HWND GetPopupHWND() const { return flyout_.GetPopupHWND(); }
    void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetInternVisible(bool visible) override;
    void SetVisible(bool visible) override;
    void SetEnabled(bool enabled) override;

private:
    void Paint(IRenderContext* render, const UiRect& rect) override;
    void PaintText(IRenderContext* render) override;
    void PickDate();
    void UpdateDraft();
    void UpdateText();
    void StyleActions();
    bool InBounds(const std::wstring& date) const;
    Flyout flyout_;
    Calendar* calendar_;
    Label* summary_;
    Button* apply_;
    std::wstring start_, end_, minimum_, maximum_, prompt_;
    std::wstring value_color_, prompt_color_, button_class_, apply_class_;
    std::wstring draft_start_, draft_end_;
    std::wstring xml_start_, xml_end_;
    bool choosing_end_ = false;
};

} // namespace ui
