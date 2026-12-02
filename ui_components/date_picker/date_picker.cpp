#include "stdafx.h"
#include "date_picker.h"
#include "../input_popup.h"

namespace ui {
namespace {

int NumberAt(const std::wstring& text, size_t pos, size_t count)
{
    int n = 0;
    for (size_t i = pos; i < pos + count; ++i) {
        if (text[i] < L'0' || text[i] > L'9') return -1;
        n = n * 10 + text[i] - L'0';
    }
    return n;
}

int DaysInMonth(int year, int month)
{
    static const int length[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) return 29;
    return length[month - 1];
}

std::wstring DateText(int year, int month, int day)
{
    wchar_t text[12] = {};
    swprintf_s(text, L"%04d-%02d-%02d", year, month, day);
    return text;
}

bool ValidDate(const std::wstring& date)
{
    if (date.size() != 10 || date[4] != L'-' || date[7] != L'-') return false;
    int year = NumberAt(date, 0, 4), month = NumberAt(date, 5, 2), day = NumberAt(date, 8, 2);
    return year > 0 && month > 0 && month <= 12 && day > 0 && day <= DaysInMonth(year, month);
}

bool ValidTime(const std::wstring& text)
{
    if (text.size() != 19 || text[10] != L' ' || text[13] != L':' || text[16] != L':') return false;
    int hour = NumberAt(text, 11, 2), minute = NumberAt(text, 14, 2), second = NumberAt(text, 17, 2);
    return hour >= 0 && hour < 24 && minute >= 0 && minute < 60 && second >= 0 && second < 60;
}

bool ValidRange(const std::wstring& minimum, const std::wstring& maximum)
{
    return (minimum.empty() || ValidDate(minimum)) && (maximum.empty() || ValidDate(maximum)) &&
        (minimum.empty() || maximum.empty() || minimum <= maximum);
}

std::wstring ClampDate(const std::wstring& date, const std::wstring& minimum, const std::wstring& maximum)
{
    if (!minimum.empty() && date < minimum) return minimum;
    if (!maximum.empty() && date > maximum) return maximum;
    return date;
}

std::wstring Today()
{
    SYSTEMTIME now;
    ::GetLocalTime(&now);
    return DateText(now.wYear, now.wMonth, now.wDay);
}

// January 1 of year 1 was a Monday in the proleptic Gregorian calendar.
int FirstWeekday(int year, int month)
{
    int years = year - 1;
    int days = 365 * years + years / 4 - years / 100 + years / 400;
    for (int i = 1; i < month; ++i) days += DaysInMonth(year, i);
    return days % 7;
}

class CalendarCell : public Button {
public:
    explicit CalendarCell(bool period) : period_(period) {}
    std::wstring selected_background, selected_text;
    std::wstring range_color;
    bool extends_left = false, extends_right = false;

protected:
    void PaintStatusColor(IRenderContext* render) override {
        if (GetText().empty()) return;
        UiRect rc = GetPos();
        int diameter = (std::min)(input_detail::Scaled(32), (std::min)(rc.GetWidth(), rc.GetHeight()) - 2);
        if (diameter < 2) return;
        int width = period_ ? (std::min)(rc.GetWidth() - 4, input_detail::Scaled(56)) : diameter;
        int left = rc.left + (rc.GetWidth() - width) / 2;
        int top = rc.top + (rc.GetHeight() - diameter) / 2;
        UiRect disc(left, top, left + width, top + diameter);
        if (extends_left || extends_right) {
            const int center = (rc.left + rc.right) / 2;
            UiRect band(extends_left ? rc.left : center, top,
                        extends_right ? rc.right : center, top + diameter);
            render->DrawColor(band, GlobalManager::GetTextColor(range_color));
        }
        std::wstring fill = selected_background;
        if (fill.empty() && (GetState() == kControlStateHot || GetState() == kControlStatePushed))
            fill = GetStateColor(kControlStateHot);
        if (!fill.empty()) render->FillEllipse(disc, GlobalManager::GetTextColor(fill));
        if (IsFocused() && selected_background.empty())
            render->DrawEllipse(disc, input_detail::Scaled(1), GlobalManager::GetTextColor(input_detail::kAccent));
    }
    void PaintText(IRenderContext* render) override {
        if (selected_background.empty()) { Button::PaintText(render); return; }
        render->DrawText(GetPos(), GetText(), GlobalManager::GetTextColor(selected_text), GetFont(),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
private:
    bool period_;
};

class CalendarTitle : public Button {
protected:
    void PaintBorder(IRenderContext* render) override {
        Button::PaintBorder(render);
        if (!IsFocused() || !IsEnabled()) return;
        UiRect outline = GetPos();
        const int inset = input_detail::Scaled(2);
        outline.Deflate(inset, inset);
        render->DrawRoundRect(outline, GetBorderRound(), input_detail::Scaled(1),
                              GlobalManager::GetTextColor(input_detail::kAccent));
    }
};

} // namespace

Calendar::Calendar() : previous_(new input_detail::ChevronButton(input_detail::ChevronButton::Previous)),
    next_(new input_detail::ChevronButton(input_detail::ChevronButton::Next)), title_(new CalendarTitle),
    selection_color_(input_detail::SkinColor(input_detail::kAccent)),
    selection_text_(input_detail::SkinColor(input_detail::kWhite)),
    range_color_(input_detail::SkinColor(input_detail::kMist))
{
    SetFixedWidth(268);
    SetFixedHeight(232);
    SetBkColor(input_detail::SkinColor(input_detail::kSurface));
    SetBorderSize(1);
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBorderRound(CSize(10, 10));
    VBox::SetAttribute(L"padding", L"10,6,10,6");
    auto heading = new HBox;
    heading->SetFixedHeight(34);
    previous_->SetFixedWidth(32); next_->SetFixedWidth(32);
    previous_->SetFixedHeight(DUI_LENGTH_STRETCH);
    next_->SetFixedHeight(DUI_LENGTH_STRETCH);
    title_->SetFixedWidth(DUI_LENGTH_STRETCH);
    title_->SetFixedHeight(DUI_LENGTH_STRETCH);
    previous_->AttachClick([this](EventArgs*) { MovePage(-1); return true; });
    next_->AttachClick([this](EventArgs*) { MovePage(1); return true; });
    title_->AttachClick([this](EventArgs*) { CycleView(); return true; });
    title_->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    title_->SetBorderRound(CSize(6, 6));
    title_->AttachAllEvents([this](EventArgs* e) {
        if (e->Type != kEventKeyDown || e->wParam != VK_DOWN) return true;
        FocusCursor();
        return false;
    });
    title_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    title_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    title_->SetFont(L"system_bold_14");
    heading->Add(previous_); heading->Add(title_); heading->Add(next_);
    Add(heading);
    auto week = new HBox;
    week->SetFixedHeight(24);
    static const wchar_t* fallback[] = {L"Mo", L"Tu", L"We", L"Th", L"Fr", L"Sa", L"Su"};
    for (int day = 0; day < 7; ++day) {
        wchar_t weekday[32] = {};
        auto label = new Label;
        label->SetFixedWidth(DUI_LENGTH_STRETCH);
        label->SetFixedHeight(DUI_LENGTH_STRETCH);
        ::GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVDAYNAME1 + day, weekday, 32);
        label->SetText(weekday[0] ? weekday : fallback[day]);
        label->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        label->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
        week->Add(label);
    }
    Add(week);
    day_rows_.push_back(week);
    auto add_grid = [this](bool period, int rows, int columns) {
        auto& cells = period ? periods_ : days_;
        auto& grid_rows = period ? period_rows_ : day_rows_;
        for (int row = 0; row < rows; ++row) {
            auto line = new HBox;
            for (int col = 0; col < columns; ++col) {
                auto button = new CalendarCell(period);
                button->SetFixedWidth(DUI_LENGTH_STRETCH);
                button->SetFixedHeight(DUI_LENGTH_STRETCH);
                size_t cell = cells.size();
                button->AttachClick([this, cell](EventArgs*) { Pick(cell); return true; });
                button->AttachAllEvents([this, cell](EventArgs* e) {
                    return e->Type != kEventKeyDown || !Navigate(cell, e->wParam);
                });
                if (!period) {
                    button->AttachSetFocus([this, cell](EventArgs*) {
                        int day = int(cell) - first_cell_ + 1;
                        if (view_ == View::Day && day > 0 && day <= DaysInMonth(year_, month_))
                            recent_date_ = DateText(year_, month_, day);
                        return true;
                    });
                }
                button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
                button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
                cells.push_back(button);
                line->Add(button);
            }
            grid_rows.push_back(line);
            Add(line);
        }
    };
    add_grid(false, 6, 7);
    add_grid(true, 3, 4);
    ShowDate(Today());
}

void Calendar::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    VBox::Paint(render, rect);
}

void Calendar::ShowDate(const std::wstring& date)
{
    view_ = View::Day;
    recent_date_ = date;
    year_ = NumberAt(date, 0, 4);
    month_ = NumberAt(date, 5, 2);
    Refresh();
}

std::wstring Calendar::GetDisplayedMonth() const { return DateText(year_, month_, 1).substr(0, 7); }

void Calendar::FocusDate()
{
    std::wstring date = value_.empty() ? ClampDate(Today(), minimum_, maximum_) : value_;
    ShowDate(date);
    FocusCursor();
}

std::wstring Calendar::DateInMonth(int year, int month) const
{
    int day = (std::min)(NumberAt(recent_date_, 8, 2), DaysInMonth(year, month));
    return ClampDate(DateText(year, month, day), minimum_, maximum_);
}

void Calendar::FocusCursor()
{
    if (view_ == View::Day) days_[first_cell_ + NumberAt(recent_date_, 8, 2) - 1]->SetFocus();
    else periods_[view_ == View::Month ? month_ - 1 : year_ % 10]->SetFocus();
}

void Calendar::CycleView()
{
    if (view_ == View::Year) {
        const std::wstring date = chosen_year_ == 0 ? ClampDate(Today(), minimum_, maximum_) :
            DateInMonth(chosen_year_, NumberAt(recent_date_, 5, 2));
        ShowDate(date);
        FocusCursor();
        return;
    }
    view_ = view_ == View::Day ? View::Month : View::Year;
    Refresh();
}

bool Calendar::Navigate(size_t cell, WPARAM key)
{
    if (view_ != View::Day) return NavigatePeriod(cell, key);
    int day = int(cell) - first_cell_ + 1;
    if (key == VK_PRIOR || key == VK_NEXT) {
        if (!MoveMonth(key == VK_PRIOR ? -1 : 1)) return true;
        day = (std::min)(day, DaysInMonth(year_, month_));
    } else {
        int offset;
        switch (key) {
        case VK_LEFT: offset = -1; break;
        case VK_RIGHT: offset = 1; break;
        case VK_UP: offset = -7; break;
        case VK_DOWN: offset = 7; break;
        default: return false;
        }
        int length = DaysInMonth(year_, month_);
        day += offset;
        if (day < 1) {
            if (!MoveMonth(-1)) return true;
            day += DaysInMonth(year_, month_);
        } else if (day > length) {
            if (!MoveMonth(1)) return true;
            day -= length;
        }
    }
    std::wstring bounded = ClampDate(DateText(year_, month_, day), minimum_, maximum_);
    ShowDate(bounded);
    FocusCursor();
    return true;
}

void Calendar::Refresh()
{
    const bool show_days = view_ == View::Day;
    for (auto row : day_rows_) row->SetVisible_(show_days);
    for (auto row : period_rows_) row->SetVisible_(!show_days);
    if (!show_days) { RefreshPeriods(); return; }
    first_cell_ = FirstWeekday(year_, month_);
    const int length = DaysInMonth(year_, month_);
    const std::wstring month = GetDisplayedMonth();
    title_->SetText(month);
    previous_->SetEnabled(IsEnabled() && month > L"0001-01" && (minimum_.empty() || month > minimum_.substr(0,7)));
    next_->SetEnabled(IsEnabled() && month < L"9999-12" && (maximum_.empty() || month < maximum_.substr(0,7)));
    for (size_t cell = 0; cell < days_.size(); ++cell) {
        const int day = int(cell) - first_cell_ + 1;
        const bool in_month = day > 0 && day <= length;
        std::wstring date = in_month ? DateText(year_, month_, day) : std::wstring();
        auto button = static_cast<CalendarCell*>(days_[cell]);
        button->SetText(in_month ? std::to_wstring(day) : std::wstring());
        button->SetEnabled(IsEnabled() && in_month && ClampDate(date, minimum_, maximum_) == date);
        const bool highlighted = in_month && !highlight_start_.empty() && !highlight_end_.empty() &&
                                 date >= highlight_start_ && date <= highlight_end_;
        button->extends_left = highlighted && date > highlight_start_;
        button->extends_right = highlighted && date < highlight_end_;
        button->range_color = range_color_;
        const bool endpoint = highlight_start_.empty() ? date == value_ :
                              date == highlight_start_ || date == highlight_end_;
        button->selected_background = in_month && endpoint ? selection_color_ : L"";
        button->selected_text = selection_text_;
        button->Invalidate();
    }
}

void Calendar::RefreshPeriods()
{
    const bool months = view_ == View::Month;
    const int first = year_ - year_ % 10;
    const int low_year = minimum_.empty() ? 1 : NumberAt(minimum_, 0, 4);
    const int high_year = maximum_.empty() ? 9999 : NumberAt(maximum_, 0, 4);
    title_->SetText(months ? GetDisplayedMonth().substr(0, 4) :
        DateText((std::max)(1, first), 1, 1).substr(0, 4) + L" \u2013 " + DateText(first + 9, 1, 1).substr(0, 4));
    previous_->SetEnabled(IsEnabled() && (months ? year_ : first) > low_year);
    next_->SetEnabled(IsEnabled() && (months ? year_ : first + 9) < high_year);
    for (size_t cell = 0; cell < periods_.size(); ++cell) {
        auto button = static_cast<CalendarCell*>(periods_[cell]);
        const int year = months ? year_ : first + int(cell);
        const int month = months ? int(cell) + 1 : 1;
        std::wstring label;
        bool enabled = false, selected = false;
        if (months) {
            wchar_t name[40] = {};
            ::GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVMONTHNAME1 + int(cell), name, 40);
            label = name[0] ? name : std::to_wstring(month);
            const auto start = DateText(year, month, 1);
            const auto end = DateText(year, month, DaysInMonth(year, month));
            enabled = (maximum_.empty() || start <= maximum_) && (minimum_.empty() || end >= minimum_);
            selected = !value_.empty() && value_.compare(0, 7, start, 0, 7) == 0;
        } else if (cell < 10 && year > 0) {
            label = DateText(year, 1, 1).substr(0, 4);
            enabled = year >= low_year && year <= high_year;
            selected = chosen_year_ ? chosen_year_ == year : !value_.empty() && value_.substr(0, 4) == label;
        }
        button->SetText(label);
        button->SetEnabled(IsEnabled() && enabled);
        button->selected_background = selected ? selection_color_ : L"";
        button->selected_text = selection_text_;
        button->Invalidate();
    }
}

void Calendar::MovePage(int direction)
{
    if (view_ == View::Day) { MoveMonth(direction); return; }
    const int low = minimum_.empty() ? 1 : NumberAt(minimum_, 0, 4);
    const int high = maximum_.empty() ? 9999 : NumberAt(maximum_, 0, 4);
    const bool years = view_ == View::Year;
    int year = (std::max)(low, (std::min)(high, year_ + direction * (years ? 10 : 1)));
    if (year == year_ || (years && year / 10 == year_ / 10)) return;
    const auto bounded = DateInMonth(year, month_);
    year_ = year;
    month_ = NumberAt(bounded, 5, 2);
    Refresh();
}

bool Calendar::NavigatePeriod(size_t cell, WPARAM key)
{
    if (key == VK_PRIOR || key == VK_NEXT) {
        // Preserve the focused position when paging after a Tab traversal.
        if (view_ == View::Year) year_ = year_ - year_ % 10 + int(cell);
        else month_ = int(cell) + 1;
        MovePage(key == VK_PRIOR ? -1 : 1);
        FocusCursor();
        return true;
    }
    int offset;
    switch (key) {
    case VK_LEFT: offset = -1; break;
    case VK_RIGHT: offset = 1; break;
    case VK_UP: offset = -4; break;
    case VK_DOWN: offset = 4; break;
    default: return false;
    }
    int year, month;
    if (view_ == View::Year) {
        year = (std::max)(1, (std::min)(9999, year_ - year_ % 10 + int(cell) + offset));
        month = month_;
    } else {
        int index = (std::max)(0, (std::min)(9999 * 12 - 1, (year_ - 1) * 12 + int(cell) + offset));
        year = index / 12 + 1;
        month = index % 12 + 1;
    }
    const std::wstring bounded = DateInMonth(year, month);
    year_ = NumberAt(bounded, 0, 4);
    month_ = NumberAt(bounded, 5, 2);
    Refresh();
    FocusCursor();
    return true;
}

void Calendar::SetEnabled(bool enabled) { VBox::SetEnabled(enabled); Refresh(); }

bool Calendar::MoveMonth(int offset)
{
    const long long index = (year_ - 1) * 12 + month_ - 1 + static_cast<long long>(offset);
    if (index < 0 || index >= 9999 * 12) return false;
    int year = int(index / 12) + 1, month = int(index % 12) + 1;
    if ((!minimum_.empty() && DateText(year, month, DaysInMonth(year, month)) < minimum_) ||
        (!maximum_.empty() && DateText(year, month, 1) > maximum_)) return false;
    ShowDate(DateInMonth(year, month));
    return true;
}

bool Calendar::SetValue(const std::wstring& date, bool notify)
{
    if (!date.empty() && (!ValidDate(date) || ClampDate(date, minimum_, maximum_) != date)) return false;
    const bool changed = value_ != date;
    value_ = date;
    if (date.empty() || chosen_year_ != NumberAt(date, 0, 4)) chosen_year_ = 0;
    if (!date.empty()) ShowDate(date); else Refresh();
    if (changed && notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
    return true;
}

bool Calendar::IsValidDate(const std::wstring& date) { return ValidDate(date); }

bool Calendar::SetHighlightedRange(const std::wstring& start, const std::wstring& end)
{
    if (!ValidRange(start, end) || (start.empty() && !end.empty())) return false;
    highlight_start_ = start;
    highlight_end_ = end;
    Refresh();
    return true;
}

void Calendar::Pick(size_t cell)
{
    if (view_ != View::Day) {
        if (cell >= periods_.size() || !periods_[cell]->IsEnabled()) return;
        if (view_ == View::Year) {
            chosen_year_ = year_ - year_ % 10 + int(cell);
            const auto bounded = DateInMonth(chosen_year_, NumberAt(recent_date_, 5, 2));
            year_ = chosen_year_;
            month_ = NumberAt(bounded, 5, 2);
            view_ = View::Month;
            Refresh();
        } else {
            ShowDate(DateInMonth(year_, int(cell) + 1));
        }
        FocusCursor();
        return;
    }
    int day = int(cell) - first_cell_ + 1;
    if (day < 1 || day > DaysInMonth(year_, month_) || !days_[cell]->IsEnabled()) return;
    auto alive = GetWeakFlag();
    SetValue(DateText(year_, month_, day));
    if (!alive.expired() && GetWindow()) GetWindow()->SendNotify(this, kEventSelect);
}

bool Calendar::SetRange(const std::wstring& minimum, const std::wstring& maximum)
{
    if (!ValidRange(minimum, maximum)) return false;
    minimum_ = minimum; maximum_ = maximum;
    if (!value_.empty()) value_ = ClampDate(value_, minimum_, maximum_);
    recent_date_ = ClampDate(recent_date_, minimum_, maximum_);
    const auto bounded = DateInMonth(year_, month_);
    if (view_ == View::Day) ShowDate(bounded);
    else {
        year_ = NumberAt(bounded, 0, 4);
        month_ = NumberAt(bounded, 5, 2);
        Refresh();
    }
    return true;
}

void Calendar::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"value") SetValue(value, false);
    else if (name == L"mindate") SetRange(value, maximum_);
    else if (name == L"maxdate") SetRange(minimum_, value);
    else if (name == L"selectioncolor") { selection_color_ = input_detail::SkinColor(value); Refresh(); }
    else if (name == L"selectiontextcolor") { selection_text_ = input_detail::SkinColor(value); Refresh(); }
    else if (name == L"rangecolor") { range_color_ = input_detail::SkinColor(value); Refresh(); }
    else if (name == L"titleclass") input_detail::SetPartClass(title_, this, value);
    else if (name == L"dayclass") {
        for (auto day : days_) input_detail::SetPartClass(day, this, value);
        Refresh();
    }
    else VBox::SetAttribute(name, value);
}

class CalendarPopup : public WindowImplBase {
public:
    explicit CalendarPopup(DatePicker* owner) : owner_(owner), live_(owner->GetWeakFlag()) {}
    std::wstring GetWindowClassName() const override { return L"NimDuilibCalendarPopup"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return L"<Window shadowattached=\"false\"><Box/></Window>";
    }
    void InitWindow() override {
        SetWindowResourcePath(owner_->GetWindow()->GetWindowResourcePath());
        calendar_ = new Calendar;
        if (!owner_->calendar_class_.empty()) {
            // Resolve the class in the host skin before mounting the calendar in its own window.
            input_detail::SetPartClass(calendar_, owner_, owner_->calendar_class_);
        }
        calendar_->SetAttribute(L"width", L"stretch");
        calendar_->SetAttribute(L"height", L"stretch");
        calendar_->SetRange(owner_->minimum_, owner_->maximum_);
        calendar_->SetValue(owner_->value_.substr(0, 10), false);
        static_cast<Box*>(GetRoot())->Add(calendar_);
        calendar_->AttachSelect([this](EventArgs*) {
            picked_ = calendar_->GetValue();
            PostMessage(WM_APP + 64);
            return true;
        });
    }
    void FocusDate() { calendar_->FocusDate(); }
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_APP + 64) {
            std::wstring picked = picked_;
            DatePicker* owner = owner_;
            auto live = live_;
            ::DestroyWindow(GetHWND());
            if (!picked.empty() && !live.expired()) {
                owner->edit_->SetFocus();
                owner->SetValue(picked + (owner->show_time_ ?
                    (owner->value_.empty() ? L" 00:00:00" : owner->value_.substr(10)) : std::wstring()));
            }
            return 0;
        }
        if (msg == WM_KILLFOCUS || (msg == WM_KEYDOWN && wp == VK_ESCAPE)) {
            PostMessage(WM_APP + 64);
            return 0;
        }
        return WindowImplBase::HandleMessage(msg, wp, lp);
    }
    void OnFinalMessage(HWND hwnd) override {
        if (!live_.expired() && owner_->popup_ == this) owner_->popup_ = nullptr;
        WindowImplBase::OnFinalMessage(hwnd);
    }
private:
    DatePicker* owner_;
    std::weak_ptr<nbase::WeakFlag> live_;
    Calendar* calendar_ = nullptr;
    std::wstring picked_;
};

DatePicker::DatePicker() : edit_(new RichEdit), arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down))
{
    input_detail::ConfigureField(edit_, arrow_, this);
    edit_->SetPromptText(L"yyyy-MM-dd");
    edit_->SetNeedReturnMsg(true);
    edit_->AttachReturn([this](EventArgs*) { CommitEdit(); return true; });
    edit_->AttachKillFocus([this](EventArgs*) { CommitEdit(); return true; });
    edit_->AttachAllEvents([this](EventArgs* event) {
        if (event->Type != kEventKeyDown) return true;
        if (event->wParam == VK_F4) { OpenDropDown(); return false; }
        if (event->wParam == VK_ESCAPE) { edit_->SetText(value_); return false; }
        return true;
    });
    arrow_->AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
}

DatePicker::~DatePicker() { CloseDropDown(); }

void DatePicker::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

bool DatePicker::NormalizeValue(const std::wstring& value, std::wstring& normalized) const
{
    normalized = value;
    if (!value.empty()) {
        std::wstring date = value.substr(0, 10);
        if (!ValidDate(date) || ClampDate(date, minimum_, maximum_) != date) return false;
        if (value.size() == 10 && show_time_) normalized += L" 00:00:00";
        else if (value.size() != 10 && (!show_time_ || !ValidTime(value))) return false;
    }
    return true;
}

bool DatePicker::SetValue(const std::wstring& value, bool notify)
{
    std::wstring normalized;
    if (!NormalizeValue(value, normalized)) return false;
    const bool changed = normalized != value_;
    value_ = normalized;
    edit_->SetText(value_);
    if (changed && notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
    return true;
}

bool DatePicker::CommitEdit()
{
    if (SetValue(edit_->GetText())) return true;
    edit_->SetText(value_);
    return false;
}

bool DatePicker::SetRange(const std::wstring& minimum, const std::wstring& maximum)
{
    if (!ValidRange(minimum, maximum)) return false;
    CloseDropDown();
    minimum_ = minimum; maximum_ = maximum;
    if (!value_.empty()) SetValue(ClampDate(value_.substr(0, 10), minimum, maximum) + value_.substr(10), false);
    return true;
}

void DatePicker::SetShowTime(bool enabled)
{
    if (show_time_ == enabled) return;
    show_time_ = enabled;
    edit_->SetPromptText(enabled ? L"yyyy-MM-dd HH:mm:ss" : L"yyyy-MM-dd");
    SetValue(value_.substr(0, 10), false);
}

void DatePicker::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"value") {
        if (ValidDate(value.substr(0,10)) && ValidTime(value)) SetShowTime(true);
        SetValue(value, false);
    } else if (name == L"mindate") SetRange(value, maximum_);
    else if (name == L"maxdate") SetRange(minimum_, value);
    else if (name == L"showtime") SetShowTime(value == L"true");
    else if (name == L"calendarclass") calendar_class_ = value;
    else if (name == L"editclass") input_detail::SetPartClass(edit_, this, value);
    else if (name == L"buttonclass") input_detail::SetPartClass(arrow_, this, value);
    else if (name == L"prompttext" || name == L"prompttextid" || name == L"font" ||
             name == L"promptcolor" || name == L"normaltextcolor") edit_->SetAttribute(name, value);
    else HBox::SetAttribute(name, value);
}

void DatePicker::OpenDropDown()
{
    if (popup_ || !GetWindow() || !IsVisible() || !IsEnabled()) return;
    int width = 268, height = 232;
    DpiManager::GetInstance()->ScaleInt(width);
    DpiManager::GetInstance()->ScaleInt(height);
    UiRect rc = input_detail::PopupRect(this, width, height);
    popup_ = new CalendarPopup(this);
    if (popup_->Create(GetWindow()->GetHWND(), L"", WS_POPUP, WS_EX_TOOLWINDOW, false, rc)) {
        input_detail::RoundPopup(popup_->GetHWND(), rc.GetWidth(), rc.GetHeight(), 10);
        popup_->ShowWindow(true);
        popup_->FocusDate();
    } else {
        delete popup_;
        popup_ = nullptr;
    }
}

void DatePicker::CloseDropDown() { if (popup_) ::DestroyWindow(popup_->GetHWND()); }
void DatePicker::SetInternVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetInternVisible(visible); }
void DatePicker::SetVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetVisible(visible); }
void DatePicker::SetEnabled(bool enabled) { if (!enabled) CloseDropDown(); HBox::SetEnabled(enabled); }

} // namespace ui
