#include "stdafx.h"
#include "property_grid.h"
#include "../color_picker/color_picker.h"
#include "../date_picker/date_picker.h"
#include "../date_range_picker/date_range_picker.h"
#include "../date_time_picker/date_time_picker.h"
#include "../expander/expander.h"
#include "../hot_key_box/hot_key_box.h"
#include "../presets/path_picker.h"
#include "../time_picker/time_picker.h"
#include "../input_popup.h"
#include "../search_combo/search_combo.h"
#include "../spin_box/spin_box.h"
#include <cmath>

namespace ui {
namespace {

bool ParseNumber(const std::wstring& raw, double& value)
{
    wchar_t* end = nullptr;
    value = std::wcstod(raw.c_str(), &end);
    return end != raw.c_str() && *end == 0 && std::isfinite(value);
}

void StylePart(Control* part, Control* owner, const std::wstring& style)
{
    if (!style.empty()) input_detail::SetPartClass(part, owner, style);
}

class BooleanEditor : public CheckBox {
public:
    BooleanEditor() {
        SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SetTextPadding(UiRect(28, 0, 4, 0));
        SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
        SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
        SetSelectedTextColor(input_detail::SkinColor(input_detail::kAccent));
        SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        SetSelectedStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        SetBorderRound(CSize(4, 4));
    }
    void PaintText(IRenderContext* render) override {
        input_detail::EnsurePalette();
        CheckBox::PaintText(render);
        UiRect rect = GetPos();
        int size = input_detail::Scaled(14), x = rect.left + input_detail::Scaled(7);
        int y = rect.top + (rect.GetHeight() - size) / 2;
        const auto ink = !IsEnabled() ? GetStateTextColor(kControlStateDisabled) :
                         IsSelected() ? GetSelectedTextColor() : GetStateTextColor(kControlStateNormal);
        const auto color = GlobalManager::GetTextColor(ink);
        render->DrawRoundRect(UiRect(x, y, x + size, y + size), CSize(3, 3), input_detail::Scaled(1), color);
        if (IsSelected()) {
            auto pen = GlobalManager::CreatePen(color, input_detail::Scaled(2));
            render->DrawLine(pen.get(), x + size / 5, y + size / 2, x + size * 2 / 5, y + size * 7 / 10);
            render->DrawLine(pen.get(), x + size * 2 / 5, y + size * 7 / 10, x + size * 4 / 5, y + size / 4);
        }
    }
};

} // namespace

PropertyItem::PropertyItem()
{
    SetFixedHeight(DUI_LENGTH_AUTO, false);
}

bool PropertyItem::SetEnumOptions(const std::vector<std::pair<std::wstring, std::wstring>>& options)
{
    if (editor_) return false;
    std::vector<std::wstring> keys, labels;
    for (const auto& option : options) {
        if (std::find(keys.begin(), keys.end(), option.first) != keys.end()) return false;
        keys.push_back(option.first);
        labels.push_back(option.second);
    }
    options_.swap(keys);
    optionLabels_.swap(labels);
    return true;
}

void PropertyItem::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"value") {
        if (editor_) Store(value, false, false);
        else { value_ = value; hasValue_ = true; }
    } else if (name == L"defaultvalue") {
        std::wstring normalized;
        if (!editor_ || Normalize(value, normalized)) {
            default_ = editor_ ? normalized : value;
            hasDefault_ = true;
            UpdateEnabled();
        }
    } else if (name == L"readonly") {
        readOnly_ = value == L"true";
        UpdateEnabled();
    } else if (name == L"required") required_ = value == L"true";
    else if (name == L"label") {
        caption_ = value;
        if (captionLabel_) captionLabel_->SetText(value);
    } else if (name == L"editorclass") {
        editorClass_ = value;
        if (editor_) StylePart(editor_, this, value);
    } else if (name == L"key") { if (!editor_) key_ = value; }
    else if (name == L"group") { if (!editor_) group_ = value; }
    else if (name == L"type") {
        if (!editor_) {
            if (value == L"bool") type_ = Type::Bool;
            else if (value == L"number") type_ = Type::Number;
            else if (value == L"enum") type_ = Type::Enum;
            else if (value == L"color") type_ = Type::Color;
            else if (value == L"path" || value == L"file") type_ = Type::File;
            else if (value == L"folder") type_ = Type::Folder;
            else if (value == L"date") type_ = Type::Date;
            else if (value == L"time") type_ = Type::Time;
            else if (value == L"datetime") type_ = Type::DateTime;
            else if (value == L"daterange") type_ = Type::DateRange;
            else if (value == L"hotkey") type_ = Type::HotKey;
            else type_ = Type::Text;
        }
    } else if (name == L"items") {
        if (!editor_) {
            options_.clear();
            optionLabels_.clear();
            std::size_t start = 0;
            while (start < value.size()) {
                auto end = value.find(L'|', start);
                options_.push_back(value.substr(start, end - start));
                if (end == std::wstring::npos) break;
                start = end + 1;
            }
        }
    } else if (name == L"min" || name == L"max" || name == L"step") {
        double number;
        if (!editor_ && ParseNumber(value, number)) {
            if (name == L"min") min_ = number;
            else if (name == L"max") max_ = number;
            else if (number > 0) step_ = number;
        }
    } else if (name == L"decimals") { if (!editor_) decimals_ = _wtoi(value.c_str()); }
    else VBox::SetAttribute(name, value);
}

template<class T>
T* PropertyItem::CreateValueEditor()
{
    auto* picker = new T;
    picker->AttachValueChange([this, picker](EventArgs*) {
        if (!syncing_) Store(picker->GetValue(), true, true);
        return true;
    });
    return picker;
}

void PropertyItem::AttachTo(PropertyGrid* grid)
{
    grid_ = grid;
    gridLife_ = grid->GetWeakFlag();
    if (editor_) return;
    auto line = new HBox;
    line->SetFixedHeight(36);
    line->SetAttribute(L"childmargin", L"6");
    VBox::Add(line);
    captionLabel_ = new Label;
    captionLabel_->SetText(caption_.empty() ? key_ : caption_);
    captionLabel_->SetFixedWidth(grid->labelWidth_);
    captionLabel_->SetFixedHeight(DUI_LENGTH_STRETCH);
    captionLabel_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    captionLabel_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    StylePart(captionLabel_, this, grid->labelClass_);
    line->Add(captionLabel_);
    std::wstring fallback;
    if (type_ == Type::Bool) {
        auto check = new BooleanEditor;
        editor_ = check;
        auto toggle = [this,check](EventArgs*) {
            if (!syncing_) Store(check->IsSelected() ? L"true" : L"false", true, true);
            return true;
        };
        check->AttachSelect(toggle);
        check->AttachUnSelect(toggle);
        fallback = L"false";
    } else if (type_ == Type::Number) {
        auto spin = new SpinBox;
        editor_ = spin;
        if (min_ > max_) std::swap(min_, max_);
        spin->SetDecimals(decimals_);
        spin->SetRange(min_, max_);
        spin->SetStep(step_);
        fallback = spin->FormatValue(min_ > 0 ? min_ : (std::min)(max_, 0.0));
        spin->AttachValueChange([this,spin](EventArgs*) {
            if (!syncing_) Store(spin->FormatValue(spin->GetValue()), true, true);
            return true;
        });
    } else if (type_ == Type::Color) {
        auto picker = new ColorPicker;
        editor_ = picker;
        fallback = ColorPicker::FormatColor(picker->GetColor());
        picker->AttachValueChange([this, picker](EventArgs*) {
            if (!syncing_) Store(ColorPicker::FormatColor(picker->GetColor()), true, true);
            return true;
        });
    } else if (type_ == Type::File || type_ == Type::Folder) {
        auto* path = new PathPicker;
        editor_ = path;
        if (type_ == Type::Folder) path->SetAttribute(L"mode", L"folder");
        path->AttachPathChange([this, path](EventArgs*) {
            if (!syncing_) Store(path->GetPath(), true, true);
            return true;
        });
    } else if (type_ == Type::Date) {
        editor_ = CreateValueEditor<DatePicker>();
    } else if (type_ == Type::DateTime) {
        editor_ = CreateValueEditor<DateTimePicker>();
    } else if (type_ == Type::Time) {
        auto* time = CreateValueEditor<TimePicker>();
        time->SetShowSeconds(true);
        editor_ = time;
    } else if (type_ == Type::HotKey) {
        editor_ = CreateValueEditor<HotKeyBox>();
    } else if (type_ == Type::DateRange) {
        auto* range = new DateRangePicker;
        editor_ = range;
        range->AttachValueChange([this, range](EventArgs*) {
            if (!syncing_) Store(range->GetValueText(), true, true);
            return true;
        });
    } else if (type_ == Type::Enum) {
        auto choices = new SearchComboBox;
        editor_ = choices;
        choices->SetItems(optionLabels_.empty() ? options_ : optionLabels_);
        if (!options_.empty()) fallback = options_.front();
        choices->AttachSelect([this,choices](EventArgs*) {
            int index = choices->GetCurSel();
            if (!syncing_ && index >= 0 && index < static_cast<int>(options_.size()))
                Store(options_[index], true, true);
            return true;
        });
    } else {
        auto edit = new RichEdit;
        editor_ = edit;
        edit->SetAttribute(L"multiline", L"false");
        edit->SetWantTab(false);
        edit->SetAttribute(L"wantreturnmsg", L"true");
        edit->SetAttribute(L"align", L"left,vcenter");
        edit->SetAttribute(L"padding", L"7,0,7,0");
        edit->SetBorderSize(1);
        edit->SetBorderRound(CSize(4,4));
        edit->SetBorderColor(input_detail::SkinColor(input_detail::kLine));
        edit->SetBkColor(input_detail::SkinColor(input_detail::kSurface));
        auto commit = [this,edit](EventArgs*) {
            if (!syncing_ && !readOnly_ && edit->GetTextHost()) Store(edit->GetText(), true, true);
            return true;
        };
        edit->AttachReturn(commit);
        edit->AttachKillFocus(commit);
        edit->AttachTextChange([this](EventArgs*) {
            if (!syncing_) UpdateEnabled();
            return true;
        });
    }
    editor_->SetFixedWidth(DUI_LENGTH_STRETCH);
    editor_->SetFixedHeight(30);
    editor_->SetAttribute(L"valign", L"center");
    StylePart(editor_, this, editorClass_);
    line->Add(editor_);
    reset_ = new Button;
    reset_->SetText(L"还原");
    reset_->SetToolTipText(L"还原此项默认值");
    reset_->SetFixedWidth(54);
    reset_->SetFixedHeight(28);
    reset_->SetAttribute(L"valign", L"center");
    reset_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    reset_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    reset_->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    reset_->SetBorderRound(CSize(4,4));
    StylePart(reset_, this, grid->resetClass_);
    line->Add(reset_);
    reset_->AttachClick([this](EventArgs*) {
        if (!readOnly_) Store(default_, true, false);
        return true;
    });
    error_ = new Label;
    error_->SetFixedHeight(22);
    error_->SetFixedWidth(DUI_LENGTH_STRETCH);
    error_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    error_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#a03228"));
    StylePart(error_, this, grid->errorClass_);
    error_->SetVisible(false);
    VBox::Add(error_);
    std::wstring initial, baseline;
    if (!hasDefault_ || !Normalize(default_, baseline)) baseline = fallback;
    if (!hasValue_ || !Normalize(value_, initial)) initial = baseline;
    value_ = initial;
    default_ = hasDefault_ ? baseline : initial;
    DisplayValue();
    UpdateEnabled();
}

bool PropertyItem::Normalize(const std::wstring& raw, std::wstring& canonical) const
{
    if (type_ == Type::Date) return static_cast<DatePicker*>(editor_)->NormalizeValue(raw, canonical);
    if (type_ == Type::DateTime) return static_cast<DateTimePicker*>(editor_)->NormalizeValue(raw, canonical);
    if (type_ == Type::HotKey) return HotKeyBox::NormalizeValue(raw, canonical);
    if (type_ == Type::Time) {
        if (!raw.empty() && !TimePicker::IsValidTime(raw)) return false;
        const auto* time = static_cast<TimePicker*>(editor_);
        canonical = time->IsShowSeconds() && raw.size() == 5 ? raw + L":00" :
                    time->IsShowSeconds() ? raw : raw.substr(0, 5);
    } else if (type_ == Type::DateRange) {
        std::wstring start, end;
        if (!static_cast<DateRangePicker*>(editor_)->ParseValueText(raw, start, end)) return false;
        canonical = raw;
    } else if (type_ == Type::Color) {
        DWORD color;
        if (!ColorPicker::ParseColor(raw, color)) return false;
        canonical = ColorPicker::FormatColor(color);
    } else if (type_ == Type::Number) {
        double number;
        if (!ParseNumber(raw, number) || number < min_ || number > max_) return false;
        canonical = static_cast<SpinBox*>(editor_)->FormatValue(number);
    } else if (type_ == Type::Bool) {
        if (raw == L"true" || raw == L"1") canonical = L"true";
        else if (raw == L"false" || raw == L"0") canonical = L"false";
        else return false;
    } else {
        if (type_ == Type::Enum && !(options_.empty() && raw.empty()) &&
            std::find(options_.begin(), options_.end(), raw) == options_.end()) return false;
        canonical = raw;
    }
    return true;
}

std::wstring PropertyItem::GetError() const
{
    return error_ ? error_->GetText() : std::wstring();
}

void PropertyItem::ShowError(const std::wstring& message)
{
    if (!error_) return;
    error_->SetText(message);
    error_->SetToolTipText(message);
    error_->SetVisible(!message.empty());
    UpdateEnabled();
}

void PropertyItem::UpdateEnabled()
{
    if (!editor_ || !reset_) return;
    const bool editable = IsEnabled() && !readOnly_;
    editor_->SetEnabled(editable);
    auto edit = dynamic_cast<RichEdit*>(editor_);
    bool draft = edit && edit->GetTextHost() && edit->GetText() != default_;
    reset_->SetEnabled(editable && (draft || value_ != default_ || !GetError().empty()));
}

void PropertyItem::SetEnabled(bool enabled)
{
    VBox::SetEnabled(enabled);
    UpdateEnabled();
}

void PropertyItem::DisplayValue()
{
    syncing_ = true;
    if (type_ == Type::Text) {
        auto edit = static_cast<RichEdit*>(editor_);
        if (!edit->GetTextHost() || edit->GetText() != value_) edit->SetText(value_);
    } else if (type_ == Type::Bool) {
        auto check = static_cast<CheckBox*>(editor_);
        check->Selected(value_ == L"true", false);
        check->SetText(check->IsSelected() ? L"是" : L"否");
    } else if (type_ == Type::Number) {
        static_cast<SpinBox*>(editor_)->SetValue(std::wcstod(value_.c_str(), nullptr), false);
    } else if (type_ == Type::Color) {
        DWORD color;
        if (ColorPicker::ParseColor(value_, color)) static_cast<ColorPicker*>(editor_)->SetColor(color);
    } else if (type_ == Type::File || type_ == Type::Folder) {
        static_cast<PathPicker*>(editor_)->SetPath(value_, false);
    } else if (type_ == Type::Date) {
        static_cast<DatePicker*>(editor_)->SetValue(value_, false);
    } else if (type_ == Type::Time) {
        static_cast<TimePicker*>(editor_)->SetValue(value_, false);
    } else if (type_ == Type::DateTime) {
        static_cast<DateTimePicker*>(editor_)->SetValue(value_, false);
    } else if (type_ == Type::DateRange) {
        static_cast<DateRangePicker*>(editor_)->SetValueText(value_, false);
    } else if (type_ == Type::HotKey) {
        static_cast<HotKeyBox*>(editor_)->SetValue(value_, false);
    } else if (type_ == Type::Enum) {
        auto found = std::find(options_.begin(), options_.end(), value_);
        if (found != options_.end()) static_cast<SearchComboBox*>(editor_)->SelectItem(static_cast<int>(found-options_.begin()), false);
    }
    syncing_ = false;
}

bool PropertyItem::Store(const std::wstring& proposed, bool notify, bool fromEditor)
{
    if (!editor_ || gridLife_.expired() || (fromEditor && readOnly_)) return false;
    std::wstring canonical, error;
    if (!Normalize(proposed, canonical)) error = L"请输入允许范围内的值";
    else if (required_ && canonical.find_first_not_of(L" \t\r\n") == std::wstring::npos) error = L"此项不能为空";
    else if (grid_->validator_) {
        auto validator = grid_->validator_;
        auto weak = GetWeakFlag();
        error = validator(key_, canonical);
        if (weak.expired() || gridLife_.expired()) return false;
    }
    if (!error.empty()) {
        // Keep a typed path editable while it is incomplete, just like a text property.
        if (fromEditor && type_ != Type::Text && type_ != Type::File && type_ != Type::Folder) DisplayValue();
        ShowError(error);
        return false;
    }
    bool changed = canonical != value_;
    value_ = canonical;
    DisplayValue();
    ShowError(L"");
    if (changed && notify) grid_->Notify(key_, value_);
    return true;
}

PropertyGrid::PropertyGrid()
{
    SetFixedHeight(DUI_LENGTH_AUTO, false);
    SetAttribute(L"childmargin", L"3");
}

bool PropertyGrid::Add(Control* child)
{
    auto item = dynamic_cast<PropertyItem*>(child);
    if (!item || item->key_.empty() || FindProperty(item->key_)) return false;
    Box* container = this;
    if (!item->group_.empty()) {
        Expander* group = nullptr;
        for (int i = 0; i < GetCount(); ++i) {
            auto candidate = dynamic_cast<Expander*>(GetItemAt(i));
            if (candidate && candidate->GetTitle() == item->group_) { group = candidate; break; }
        }
        if (!group) {
            group = new Expander;
            group->SetTitle(item->group_);
            VBox::Add(group);
            if (!groupClass_.empty()) group->SetAttribute(L"headerclass", groupClass_);
        }
        container = group->GetContent();
    }
    const bool added = container == this ? VBox::Add(item) : container->Add(item);
    if (added) {
        item->AttachTo(this);
        if (!IsEnabled()) item->SetEnabled(false);
    }
    return added;
}

PropertyItem* PropertyGrid::FindProperty(const std::wstring& key) const
{
    for (int i = 0; i < GetCount(); ++i) {
        auto child = GetItemAt(i);
        if (auto item = dynamic_cast<PropertyItem*>(child)) {
            if (item->key_ == key) return item;
        } else if (auto group = dynamic_cast<Expander*>(child)) {
            for (int j = 0; j < group->GetCount(); ++j) {
                auto item = dynamic_cast<PropertyItem*>(group->GetItemAt(j));
                if (item && item->key_ == key) return item;
            }
        }
    }
    return nullptr;
}

std::wstring PropertyGrid::GetValue(const std::wstring& key) const
{
    auto item = FindProperty(key);
    return item ? item->value_ : std::wstring();
}

bool PropertyGrid::SetValue(const std::wstring& key, const std::wstring& value, bool notify)
{
    auto item = FindProperty(key);
    return item && item->Store(value, notify, false);
}

bool PropertyGrid::ResetValue(const std::wstring& key, bool notify)
{
    auto item = FindProperty(key);
    return item && !item->readOnly_ && item->Store(item->default_, notify, false);
}

void PropertyGrid::Notify(std::wstring key, std::wstring value)
{
    auto weak = GetWeakFlag();
    auto changes = changes_;
    for (const auto& callback : changes) {
        callback(key, value);
        if (weak.expired()) break;
    }
}

void PropertyGrid::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"labelwidth") labelWidth_ = (std::max)(1, _wtoi(value.c_str()));
    else if (name == L"groupclass") groupClass_ = value;
    else if (name == L"labelclass") labelClass_ = value;
    else if (name == L"resetclass") resetClass_ = value;
    else if (name == L"errorclass") errorClass_ = value;
    else VBox::SetAttribute(name, value);
}

} // namespace ui
