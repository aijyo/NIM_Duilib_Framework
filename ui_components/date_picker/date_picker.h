#pragma once

#include "duilib/UIlib.h"

namespace ui {

// Values and inclusive bounds use yyyy-MM-dd. An empty value clears selection.
class Calendar : public VBox {
public:
    enum class View { Day, Month, Year };
    Calendar();
    View GetView() const { return view_; }
    const std::wstring& GetValue() const { return value_; }
    bool SetValue(const std::wstring& date, bool notify = true);
    bool SetRange(const std::wstring& minimum, const std::wstring& maximum);
    static bool IsValidDate(const std::wstring& date);
    // End may be empty while picking the other endpoint. Empty start clears the overlay.
    bool SetHighlightedRange(const std::wstring& start, const std::wstring& end);
    const std::wstring& GetHighlightedStart() const { return highlight_start_; }
    const std::wstring& GetHighlightedEnd() const { return highlight_end_; }
    bool MoveMonth(int offset);
    std::wstring GetDisplayedMonth() const;
    void FocusDate();
    void AttachSelect(const EventCallback& cb) { OnEvent[kEventSelect] += cb; }
    void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetEnabled(bool enabled) override;

private:
    void Paint(IRenderContext* render, const UiRect& rect) override;
    void Refresh();
    void ShowDate(const std::wstring& date);
    void FocusCursor();
    void CycleView();
    void RefreshPeriods();
    void MovePage(int direction);
    void Pick(size_t cell);
    bool Navigate(size_t cell, WPARAM key);
    bool NavigatePeriod(size_t cell, WPARAM key);
    std::wstring DateInMonth(int year, int month) const;
    std::wstring value_, minimum_, maximum_;
    std::wstring recent_date_;
    View view_ = View::Day;
    int chosen_year_ = 0;
    int year_, month_;
    int first_cell_ = 0;
    Button *previous_, *next_, *title_;
    std::vector<Button*> days_, periods_;
    std::vector<HBox*> day_rows_, period_rows_;
    std::wstring selection_color_, selection_text_;
    std::wstring highlight_start_, highlight_end_, range_color_;
};

class CalendarPopup;

// In time mode the canonical value includes 24-hour time: yyyy-MM-dd HH:mm:ss.
class DatePicker : public HBox {
public:
    DatePicker();
    ~DatePicker() override;
    const std::wstring& GetValue() const { return value_; }
    bool SetValue(const std::wstring& value, bool notify = true);
    bool SetRange(const std::wstring& minimum, const std::wstring& maximum);
    void SetShowTime(bool enabled);
    bool IsShowTime() const { return show_time_; }
    bool NormalizeValue(const std::wstring& value, std::wstring& normalized) const;
    RichEdit* GetEditor() const { return edit_; }
    bool CommitEdit();
    void OpenDropDown();
    void CloseDropDown();
    bool IsDropDownOpen() const { return popup_ != nullptr; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void AttachValueChange(const EventCallback& cb) { OnEvent[kEventValueChange] += cb; }
    void SetInternVisible(bool visible) override;
    void SetVisible(bool visible) override;
    void SetEnabled(bool enabled) override;

private:
    friend class CalendarPopup;
    void Paint(IRenderContext* render, const UiRect& rect) override;
    RichEdit* edit_;
    Button* arrow_;
    CalendarPopup* popup_ = nullptr;
    std::wstring calendar_class_;
    bool show_time_ = false;
    std::wstring value_, minimum_, maximum_;
};

} // namespace ui
