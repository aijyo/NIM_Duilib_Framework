#include "stdafx.h"
#include "search_fields.h"
#include "../flyout/flyout.h"
#include "../tag/tag.h"
#include "../input_popup.h"

namespace ui {
namespace {

class SearchIcon : public Control {
    void PaintText(IRenderContext* render) override {
        const UiRect rc = GetPos();
        const int x = rc.left + rc.GetWidth() / 2, y = rc.top + rc.GetHeight() / 2;
        const int radius = input_detail::Scaled(5), stem = input_detail::Scaled(5);
        DWORD color = GlobalManager::GetTextColor(input_detail::kMuted);
        render->DrawEllipse(UiRect(x-radius-1, y-radius-2, x+radius-1, y+radius-2),
                            input_detail::Scaled(1), color);
        auto pen = GlobalManager::CreatePen(color, input_detail::Scaled(2));
        render->DrawLine(pen.get(), x+radius-2, y+radius-3, x+stem+2, y+stem+1);
    }
};

void StyleButton(Button* button)
{
    button->SetBorderRound(CSize(5, 5));
    button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    button->SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#cee5d8"));
}

class ChoiceRow : public CheckBox {
public:
    ChoiceRow() {
        SetFixedHeight(32);
        SetTextStyle(DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_LEFT);
        SetTextPadding(UiRect(30, 0, 8, 0));
        SetBorderRound(CSize(5, 5));
        SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
        SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        SetSelectedTextColor(input_detail::SkinColor(input_detail::kAccent));
    }

private:
    void PaintText(IRenderContext* render) override {
        CheckBox::PaintText(render);
        const UiRect rect = GetPos();
        const int size = input_detail::Scaled(14), x = rect.left + input_detail::Scaled(8);
        const int y = rect.top + (rect.GetHeight() - size) / 2;
        std::wstring color = IsSelected() ? GetSelectedTextColor() : GetStateTextColor(kControlStateNormal);
        DWORD outline = GlobalManager::GetTextColor(color);
        render->DrawRoundRect(UiRect(x, y, x+size, y+size), CSize(3, 3), input_detail::Scaled(1), outline);
        if (IsSelected()) {
            auto pen = GlobalManager::CreatePen(outline, input_detail::Scaled(2));
            render->DrawLine(pen.get(), x+size/5, y+size/2, x+size*2/5, y+size*7/10);
            render->DrawLine(pen.get(), x+size*2/5, y+size*7/10, x+size*4/5, y+size*3/10);
        }
        if (IsFocused())
            render->DrawRoundRect(rect, GetBorderRound(), input_detail::Scaled(1), outline);
    }
};

std::vector<std::wstring> SplitItems(const std::wstring& text)
{
    std::vector<std::wstring> result;
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find(L'|', start);
        if (end != start) result.push_back(text.substr(start, end - start));
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    return result;
}

bool Contains(const std::wstring& text, const std::wstring& query)
{
    if (query.empty()) return true;
    for (size_t i = 0; i + query.size() <= text.size(); ++i)
        if (::CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, text.data() + i, int(query.size()),
                             query.data(), int(query.size())) == CSTR_EQUAL) return true;
    return false;
}

} // namespace

class SearchBox::Editor : public RichEdit {
public:
    explicit Editor(SearchBox* owner) : owner_(owner) {}
    bool composing = false;

private:
    void HandleMessage(EventArgs& event) override {
        if (event.Type == kEventImeStartComposition) composing = true;
        const bool finish = composing && (event.Type == kEventImeEndComposition || event.Type == kEventKillFocus);
        auto live = GetWeakFlag();
        RichEdit::HandleMessage(event);
        if (finish && !live.expired()) {
            composing = false;
            owner_->UpdateQuery(GetText(), true);
        }
    }
    void OnKeyDown(EventArgs& event) override {
        if (!composing && event.wParam == VK_RETURN) {
            if (GetWindow()) GetWindow()->SendNotify(owner_, kEventReturn);
        } else RichEdit::OnKeyDown(event);
    }
    void OnChar(EventArgs& event) override {
        if (event.wParam != VK_RETURN) RichEdit::OnChar(event);
    }
    SearchBox* owner_;
};

SearchBox::SearchBox() : edit_(new Editor(this)), clear_(new Button)
{
    input_detail::ConfigureField(edit_, clear_, this);
    SetFixedHeight(38);
    auto icon = new SearchIcon;
    icon->SetFixedWidth(24);
    icon->SetMouseEnabled(false);
    AddAt(icon, 0);
    edit_->SetAttribute(L"padding", L"2,0,2,0");
    edit_->SetAttribute(L"prompttext", L"搜索");
    StyleButton(clear_);
    clear_->SetText(L"\x00d7");
    clear_->SetToolTipText(L"清除搜索");
    clear_->SetVisible(false);
    edit_->AttachTextChange([this](EventArgs*) {
        if (!updating_ && !edit_->composing) UpdateQuery(edit_->GetText(), true);
        return true;
    });
    clear_->AttachClick([this](EventArgs*) { SetFocus(); Clear(); return true; });
}

RichEdit* SearchBox::GetEditor() const { return edit_; }
bool SearchBox::IsComposing() const { return edit_->composing; }
void SearchBox::SetFocus() { edit_->SetFocus(); }

void SearchBox::UpdateQuery(const std::wstring& text, bool notify)
{
    if (query_ == text) return;
    query_ = text;
    clear_->SetVisible(!query_.empty());
    OnQueryUpdated(notify);
}

void SearchBox::OnQueryUpdated(bool notify)
{
    if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventTextChange);
}

void SearchBox::SetText(const std::wstring& query, bool notify)
{
    if (query == query_ && !edit_->composing) return;
    updating_ = true;
    edit_->SetText(query);
    updating_ = false;
    UpdateQuery(query, notify);
}

void SearchBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"text") SetText(value, false);
    else if (name == L"editclass") input_detail::SetPartClass(edit_, this, value);
    else if (name == L"clearbuttonclass") input_detail::SetPartClass(clear_, this, value);
    else if (name == L"cleartooltip") clear_->SetToolTipText(value);
    else if (name == L"prompttext" || name == L"prompttextid" || name == L"font" ||
             name == L"normaltextcolor" || name == L"promptcolor") edit_->SetAttribute(name, value);
    else HBox::SetAttribute(name, value);
}

void SearchBox::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

MultiSelectComboBox::MultiSelectComboBox()
    : summary_(new Button), count_(new Button), arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down)),
      prompt_(L"请选择"), search_prompt_(L"筛选选项"), empty_text_(L"无匹配结果"),
      clear_text_(L"清空选择"), flyout_(new Flyout)
{
    SetFixedHeight(38);
    SetBorderSize(1);
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBorderRound(CSize(7, 7));
    SetBkColor(input_detail::SkinColor(input_detail::kSurface));
    SetAttribute(L"padding", L"3,2,3,2");
    StyleButton(summary_);
    summary_->SetTextStyle(DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    summary_->SetTextPadding(UiRect(8, 0, 4, 0));
    summary_->SetFixedWidth(DUI_LENGTH_STRETCH);
    summary_->SetFixedHeight(DUI_LENGTH_STRETCH);
    summary_->SetText(prompt_);
    StyleButton(count_);
    count_->SetAttribute(L"width", L"auto");
    count_->SetAttribute(L"valign", L"center");
    count_->SetFixedHeight(22);
    count_->SetTextPadding(UiRect(6, 0, 6, 0));
    count_->SetBkColor(input_detail::SkinColor(input_detail::kMist));
    count_->SetKeyboardEnabled(false);
    count_->SetVisible(false);
    arrow_->SetFixedWidth(30);
    arrow_->SetFixedHeight(DUI_LENGTH_STRETCH);
    arrow_->SetKeyboardEnabled(false);
    Add(summary_);
    Add(count_);
    Add(arrow_);
    auto open = [this](EventArgs*) { OpenDropDown(); return true; };
    summary_->AttachClick(open);
    count_->AttachClick(open);
    arrow_->AttachClick(open);
    summary_->AttachAllEvents([this](EventArgs* e) {
        if (e->Type != kEventKeyDown || (e->wParam != VK_F4 && e->wParam != VK_DOWN)) return true;
        OpenDropDown();
        return false;
    });
}

MultiSelectComboBox::~MultiSelectComboBox() { CloseDropDown(); }
void MultiSelectComboBox::SetFocus()
{
    if (show_tags_ && !tags_.empty() && tags_[0]->IsVisible()) tags_[0]->SetFocus();
    else summary_->SetFocus();
}

bool MultiSelectComboBox::SetItems(const std::vector<Item>& items, bool notify)
{
    std::set<std::wstring> keys;
    for (const Item& item : items)
        if (item.key.empty() || !keys.insert(item.key).second) return false;
    CloseDropDown();
    rows_ = nullptr;
    clear_ = nullptr;
    items_ = items;
    known_keys_.swap(keys);
    std::set<std::wstring> retained;
    for (const auto& key : initial_keys_)
        if (known_keys_.count(key)) retained.insert(key);
    initial_keys_.clear();
    for (const auto& key : selected_)
        if (known_keys_.count(key)) retained.insert(key);
    bool changed = retained != selected_;
    selected_.swap(retained);
    Refresh(changed && notify);
    return true;
}

std::vector<std::wstring> MultiSelectComboBox::GetSelectedKeys() const
{
    std::vector<std::wstring> keys;
    for (const auto& item : items_) if (selected_.count(item.key)) keys.push_back(item.key);
    return keys;
}

bool MultiSelectComboBox::SetSelectedKeys(const std::vector<std::wstring>& keys, bool notify)
{
    std::set<std::wstring> requested;
    for (const auto& key : keys) {
        if (!known_keys_.count(key)) return false;
        requested.insert(key);
    }
    if (selected_ != requested) {
        selected_.swap(requested);
        Refresh(notify);
    }
    return true;
}

bool MultiSelectComboBox::SetChecked(const std::wstring& key, bool checked, bool notify)
{
    if (!known_keys_.count(key)) return false;
    bool changed = checked ? selected_.insert(key).second : selected_.erase(key) != 0;
    if (changed) Refresh(notify);
    return true;
}

void MultiSelectComboBox::ClearSelection(bool notify) { SetSelectedKeys({}, notify); }

void MultiSelectComboBox::Refresh(bool notify)
{
    std::wstring first;
    bool found = false;
    for (size_t i = 0; i < items_.size(); ++i) {
        bool checked = selected_.count(items_[i].key) != 0;
        if (rows_) static_cast<ChoiceRow*>(rows_->GetItemAt(int(i)))->Selected(checked);
        if (checked && !found && !show_tags_) { first = items_[i].label; found = true; }
        if (!rows_ && (found || show_tags_ || selected_.empty())) break;
    }
    if (show_tags_) {
        RefreshTags(GetPos().GetWidth());
    } else {
        summary_->SetText(found ? first : prompt_);
        count_->SetVisible(selected_.size() > 1);
        if (selected_.size() > 1) count_->SetText(L"+" + std::to_wstring(selected_.size() - 1));
    }
    if (clear_) clear_->SetEnabled(!selected_.empty());
    if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventSelect);
}

Tag* MultiSelectComboBox::CreateTag()
{
    Tag* tag = new Tag;
    AddAt(tag, GetItemIndex(summary_));
    if (!tag_class_.empty()) input_detail::SetPartClass(tag, this, tag_class_);
    tag->SetAttribute(L"margin", L"0,0,2,0");
    tag->SetClosable(true);
    tag->SetSelectable(false);
    tag->SetEnabled(IsEnabled());
    tag->AttachClose([this, tag](EventArgs*) {
        const auto key = tag->GetDataID();
        const auto alive = GetWeakFlag();
        SetChecked(key, false);
        if (!alive.expired()) SetFocus();
        return true;
    });
    tag->AttachClick([this](EventArgs*) { OpenDropDown(); return true; });
    tag->AttachAllEvents([this](EventArgs* event) {
        if (event->Type != kEventKeyDown || (event->wParam != VK_F4 && event->wParam != VK_DOWN)) return true;
        OpenDropDown();
        return false;
    });
    tags_.push_back(tag);
    return tag;
}

void MultiSelectComboBox::RefreshTags(int width)
{
    const auto padding = GetLayout()->GetPadding();
    const int available = (std::max<int>)(0, width - padding.left - padding.right - arrow_->GetFixedWidth());
    const int pitch = input_detail::Scaled(tag_width_);
    const int total = static_cast<int>(selected_.size());
    int slots = (std::min)(total, available / pitch);
    int tagWidth = pitch;
    if (total == 1 && available > 0) {
        slots = 1;
        tagWidth = (std::min)(pitch, available);
    } else if (slots < total && available > 0 && count_->GetWindow()) {
        count_->SetText(L"+" + std::to_wstring(total));
        const int remaining = available - count_->EstimateSize(CSize(available, 0)).cx;
        slots = (std::max)(0, remaining / pitch);
        if (!slots && remaining >= input_detail::Scaled(42)) {
            slots = 1;
            tagWidth = remaining;
        }
    }
    const int hidden = total - slots;
    count_->SetVisible(hidden > 0);
    if (hidden > 0) count_->SetText(L"+" + std::to_wstring(hidden));
    summary_->SetText(total ? L"" : prompt_);

    int index = 0;
    for (const auto& item : items_) {
        if (index == slots) break;
        if (!selected_.count(item.key)) continue;
        Tag* tag = index < static_cast<int>(tags_.size()) ? tags_[index] : CreateTag();
        tag->SetDataID(item.key);
        tag->SetText(item.label);
        tag->SetToolTipText(item.label);
        tag->SetFixedWidth((std::max)(1, tagWidth - input_detail::Scaled(2)), true, false);
        tag->SetVisible(true);
        ++index;
    }
    for (; index < static_cast<int>(tags_.size()); ++index)
        tags_[index]->SetVisible(false);
}

void MultiSelectComboBox::SetPos(UiRect rect)
{
    if (show_tags_ && rect.GetWidth() != GetPos().GetWidth()) RefreshTags(rect.GetWidth());
    HBox::SetPos(rect);
}

void MultiSelectComboBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"items") {
        std::vector<Item> items;
        for (const auto& entry : SplitItems(value)) {
            auto split = entry.find(L'=');
            items.push_back({entry.substr(0, split), split == std::wstring::npos ? entry : entry.substr(split+1)});
        }
        SetItems(items, false);
    } else if (name == L"selectedkeys") {
        auto keys = SplitItems(value);
        if (items_.empty()) initial_keys_ = keys;
        else SetSelectedKeys(keys, false);
    } else if (name == L"showtags") {
        show_tags_ = value == L"true";
        if (!show_tags_) for (auto* tag : tags_) tag->SetVisible(false);
        Refresh(false);
    } else if (name == L"tagclass") {
        tag_class_ = value;
        for (auto* tag : tags_) input_detail::SetPartClass(tag, this, value);
        if (show_tags_) RefreshTags(GetPos().GetWidth());
    } else if (name == L"tagwidth") {
        tag_width_ = (std::max)(42, (std::min)(1024, _wtoi(value.c_str())));
        if (show_tags_) RefreshTags(GetPos().GetWidth());
    } else if (name == L"prompttext") { prompt_ = value; Refresh(false); }
    else if (name == L"searchprompt") { search_prompt_ = value; if (filter_) filter_->SetAttribute(L"prompttext", value); }
    else if (name == L"emptytext") { empty_text_ = value; if (empty_) empty_->SetText(value); }
    else if (name == L"cleartext") { clear_text_ = value; if (clear_) clear_->SetText(value); }
    else if (name == L"summaryclass") input_detail::SetPartClass(summary_, this, value);
    else if (name == L"countclass") input_detail::SetPartClass(count_, this, value);
    else if (name == L"buttonclass") input_detail::SetPartClass(arrow_, this, value);
    else if (name == L"searchclass") {
        search_class_ = value;
        if (filter_) input_detail::SetPartClass(filter_, this, value);
    } else if (name == L"itemclass") {
        row_class_ = value;
        if (rows_) for (int i = 0; i < rows_->GetCount(); ++i) input_detail::SetPartClass(rows_->GetItemAt(i), this, value);
    } else if (name == L"clearbuttonclass") {
        clear_class_ = value;
        if (clear_) input_detail::SetPartClass(clear_, this, value);
    }
    else HBox::SetAttribute(name, value);
}

void MultiSelectComboBox::BuildContents()
{
    VBox* content = flyout_->GetContent();
    filter_ = nullptr;
    empty_ = nullptr;
    content->RemoveAll();
    content->SetAttribute(L"padding", L"6,6,6,6");
    content->SetAttribute(L"childmargin", L"4");
    filter_ = new SearchBox;
    filter_->SetName(L"choice_search");
    filter_->SetAttribute(L"prompttext", search_prompt_);
    if (!search_class_.empty()) input_detail::SetPartClass(filter_, this, search_class_);
    content->Add(filter_);
    rows_ = new ListBox;
    rows_->SetName(L"choice_rows");
    rows_->EnableScrollBar(true);
    content->Add(rows_);
    empty_ = new Label;
    empty_->SetName(L"choice_empty");
    empty_->SetFixedWidth(DUI_LENGTH_STRETCH);
    empty_->SetFixedHeight(DUI_LENGTH_STRETCH);
    empty_->SetTextStyle(DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    empty_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    empty_->SetText(empty_text_);
    content->Add(empty_);
    clear_ = new Button;
    clear_->SetName(L"choice_clear");
    StyleButton(clear_);
    clear_->SetFixedHeight(28);
    clear_->SetText(clear_text_);
    if (!clear_class_.empty()) input_detail::SetPartClass(clear_, this, clear_class_);
    content->Add(clear_);
    clear_->AttachClick([this](EventArgs*) { filter_->SetFocus(); ClearSelection(); return true; });
    for (size_t i = 0; i < items_.size(); ++i) {
        auto row = new ChoiceRow;
        const auto& item = items_[i];
        row->SetText(item.label);
        if (!row_class_.empty()) input_detail::SetPartClass(row, this, row_class_);
        rows_->Add(row);
        const std::wstring key = item.key;
        row->AttachSelect([this, key](EventArgs*) { SetChecked(key, true); return true; });
        row->AttachUnSelect([this, key](EventArgs*) { SetChecked(key, false); return true; });
        row->AttachAllEvents([this, i](EventArgs* event) {
            if (event->Type != kEventKeyDown || (event->wParam != VK_UP && event->wParam != VK_DOWN)) return true;
            FocusRow(int(i), event->wParam == VK_UP ? -1 : 1);
            return false;
        });
    }
    filter_->AttachQueryChange([this](EventArgs*) { FilterRows(); return true; });
    filter_->GetEditor()->AttachAllEvents([this](EventArgs* event) {
        if (event->Type != kEventKeyDown || filter_->IsComposing() ||
            (event->wParam != VK_UP && event->wParam != VK_DOWN)) return true;
        bool down = event->wParam == VK_DOWN;
        FocusRow(down ? -1 : rows_->GetCount(), down ? 1 : -1);
        return false;
    });
    Refresh(false);
    FilterRows();
}

void MultiSelectComboBox::FilterRows()
{
    if (!rows_ || !filter_) return;
    bool any = false;
    const auto& query = filter_->GetText();
    for (size_t i = 0; i < items_.size(); ++i) {
        bool match = Contains(items_[i].label, query) || Contains(items_[i].key, query);
        rows_->GetItemAt(int(i))->SetVisible(match);
        any = any || match;
    }
    rows_->SetVisible(any);
    empty_->SetVisible(!any);
    rows_->SetScrollPos(CSize(0, 0));
}

void MultiSelectComboBox::FocusRow(int from, int direction)
{
    for (int i = from + direction; i >= 0 && i < rows_->GetCount(); i += direction) {
        auto row = rows_->GetItemAt(i);
        if (row->IsVisible()) {
            row->SetFocus();
            rows_->EnsureVisible(row->GetPos());
            return;
        }
    }
    if (direction < 0) filter_->SetFocus();
}

bool MultiSelectComboBox::OpenDropDown()
{
    if (IsDropDownOpen()) return true;
    if (!GetWindow() || !IsVisible() || !IsEnabled()) return false;
    if (!rows_) BuildContents();
    else { filter_->Clear(false); FilterRows(); }
    int width = ::MulDiv(GetPos().GetWidth(), 100, int(DpiManager::GetInstance()->GetScale()));
    int count = (std::max)(1, (std::min)(6, int(items_.size())));
    flyout_->SetPopupSize((std::max)(190, width), 92 + count * 32);
    if (!flyout_->ShowAt(this)) return false;
    filter_->SetFocus();
    return true;
}

bool MultiSelectComboBox::IsDropDownOpen() const { return flyout_->IsOpen(); }
void MultiSelectComboBox::CloseDropDown() { flyout_->Close(); }
void MultiSelectComboBox::SetEnabled(bool enabled) { if (!enabled) CloseDropDown(); HBox::SetEnabled(enabled); }
void MultiSelectComboBox::SetVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetVisible(visible); }
void MultiSelectComboBox::SetInternVisible(bool visible) { if (!visible) CloseDropDown(); HBox::SetInternVisible(visible); }

void MultiSelectComboBox::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

} // namespace ui
