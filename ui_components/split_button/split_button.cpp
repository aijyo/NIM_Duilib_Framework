#include "stdafx.h"
#include "split_button.h"
#include "../input_popup.h"
#include <set>

namespace ui {

class SplitButton::CommandButton : public Button {
public:
    void AttachKeyDown(const EventCallback& callback) { OnEvent[kEventKeyDown] += callback; }
private:
    void PaintBorder(IRenderContext* render) override {
        Button::PaintBorder(render);
        if (IsFocused() && IsEnabled()) {
            UiRect rect = GetPos();
            const int inset = input_detail::Scaled(1);
            rect.Deflate(inset, inset);
            const DWORD color = GlobalManager::GetTextColor(GetStateTextColor(kControlStateNormal));
            render->DrawRoundRect(rect, GetBorderRound(), input_detail::Scaled(1), color);
        }
    }
};

namespace {
void StylePart(Button* button)
{
    button->SetCursorType(kCursorHand);
    button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#89978f"));
    button->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    button->SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#cfe5da"));
    button->SetBorderRound(CSize(4, 4));
}

} // namespace

SplitButton::SplitButton()
    : primary_(new CommandButton), arrow_(new input_detail::ChevronButton(input_detail::ChevronButton::Down))
{
    SetFixedWidth(106);
    SetFixedHeight(32);
    SetBorderSize(1);
    SetBorderRound(CSize(6, 6));
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBkColor(input_detail::SkinColor(input_detail::kSurface));
    GetLayout()->SetPadding(UiRect(1, 1, 1, 1));
    StylePart(primary_);
    primary_->SetFixedWidth(DUI_LENGTH_STRETCH);
    primary_->SetFixedHeight(DUI_LENGTH_STRETCH);
    Add(primary_);
    auto divider = new Control;
    divider->SetFixedWidth(1);
    divider->SetMouseEnabled(false);
    divider->SetBkColor(input_detail::SkinColor(input_detail::kLine));
    Add(divider);
    StylePart(arrow_);
    arrow_->SetFixedWidth(26);
    arrow_->SetFixedHeight(DUI_LENGTH_STRETCH);
    arrow_->SetKeyboardEnabled(false);
    Add(arrow_);
    UpdateArrow();

    primary_->AttachClick([this](EventArgs*) { Activate(); return false; });
    primary_->AttachKeyDown([this](EventArgs* e) {
        if (e->wParam != VK_DOWN && e->wParam != VK_F4) return true;
        OpenMenu();
        return false;
    });
    arrow_->AttachButtonDown([this](EventArgs*) { was_open_on_press_ = IsMenuOpen(); return true; });
    arrow_->AttachClick([this](EventArgs*) {
        const bool dismiss = was_open_on_press_ || IsMenuOpen();
        was_open_on_press_ = false;
        if (dismiss) CloseMenu(); else OpenMenu();
        return false;
    });
}

void SplitButton::SetFocus() { primary_->SetFocus(); }

void SplitButton::Activate()
{
    if (!IsVisible() || !IsEnabled() || !GetWindow()) return;
    auto alive = GetWeakFlag();
    CloseMenu();
    if (!alive.expired() && GetWindow()) GetWindow()->SendNotify(this, kEventClick);
}

bool SplitButton::SetItems(const std::vector<Command>& items)
{
    std::set<std::wstring> keys;
    for (const auto& item : items)
        if (item.key.empty() || item.label.empty() || !keys.insert(item.key).second) return false;
    items_ = items;
    list_ = nullptr;
    UpdateArrow();
    CloseMenu();
    return true;
}

void SplitButton::UpdateArrow()
{
    const bool any = std::any_of(items_.begin(), items_.end(), [](const Command& item) { return item.enabled; });
    arrow_->SetEnabled(IsEnabled() && any);
}

bool SplitButton::SetCommandEnabled(const std::wstring& key, bool enabled)
{
    auto it = std::find_if(items_.begin(), items_.end(), [&](const Command& item) { return item.key == key; });
    if (it == items_.end()) return false;
    if (it->enabled == enabled) return true;
    it->enabled = enabled;
    const int index = static_cast<int>(it - items_.begin());
    UpdateArrow();
    if (list_) {
        Control* row = list_->GetItemAt(index);
        const bool hadFocus = row->IsFocused();
        row->SetEnabled(enabled);
        if (IsMenuOpen() && !arrow_->IsEnabled()) CloseMenu();
        else if (IsMenuOpen() && hadFocus && !enabled) FocusItem(index + 1, 1);
    }
    return true;
}

void SplitButton::BuildMenu()
{
    auto* content = flyout_.GetContent();
    content->RemoveAll();
    list_ = new ListBox;
    list_->EnableScrollBar(true);
    list_->GetLayout()->SetPadding(UiRect(4, 4, 4, 4));
    if (!menu_class_.empty()) input_detail::SetPartClass(list_, this, menu_class_);
    content->Add(list_);
    for (int index = 0; index < static_cast<int>(items_.size()); ++index) {
        const auto& item = items_[index];
        auto row = new CommandButton;
        StylePart(row);
        row->SetFixedHeight(item_height_);
        row->SetFixedWidth(DUI_LENGTH_STRETCH);
        row->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        row->SetTextPadding(UiRect(10, 0, 8, 0));
        if (!item_class_.empty()) input_detail::SetPartClass(row, this, item_class_);
        row->SetText(item.label);
        row->SetEnabled(item.enabled);
        list_->Add(row);
        const std::wstring key = item.key;
        row->AttachClick([this, key](EventArgs*) { Invoke(key); return false; });
        row->AttachKeyDown([this, index](EventArgs* e) {
            const int count = list_->GetCount();
            switch (e->wParam) {
            case VK_UP: FocusItem(index - 1, -1); break;
            case VK_DOWN: FocusItem(index + 1, 1); break;
            case VK_HOME: FocusItem(0, 1); break;
            case VK_END: FocusItem(count - 1, -1); break;
            default: return true;
            }
            return false;
        });
    }
}

void SplitButton::FocusItem(int first, int direction)
{
    const int count = list_->GetCount();
    int index = first;
    for (int step = 0; step < count; ++step, index += direction) {
        if (index < 0) index = count - 1;
        if (index >= count) index = 0;
        auto* row = list_->GetItemAt(index);
        if (row->IsEnabled()) {
            row->SetFocus();
            list_->EnsureVisible(row->GetPos());
            return;
        }
    }
}

bool SplitButton::OpenMenu()
{
    if (IsMenuOpen()) return true;
    if (!IsVisible() || !arrow_->IsEnabled() || !GetWindow()) return false;
    if (!list_) BuildMenu();
    // Include skin-defined row heights and padding. Longer menus scroll in the flyout.
    const auto padding = list_->GetLayout()->GetPadding();
    int height = padding.top + padding.bottom;
    for (int i = 0; i < (std::min)(8, list_->GetCount()); ++i)
        height += (std::max)(1, list_->GetItemAt(i)->GetFixedHeight());
    const int scale = DpiManager::GetInstance()->GetScale();
    const int width = (std::max)(popup_width_, ::MulDiv(GetPos().GetWidth(), 100, scale));
    flyout_.SetPopupSize(width, 2 + ::MulDiv(height, 100, scale));
    if (!flyout_.ShowAt(this)) return false;
    FocusItem(0, 1);
    return true;
}

void SplitButton::Invoke(const std::wstring& key)
{
    if (!IsMenuOpen() || !IsEnabled()) return;
    auto item = std::find_if(items_.begin(), items_.end(), [&](const Command& command) { return command.key == key; });
    if (item == items_.end() || !item->enabled) return;
    const auto command = item->key;
    const auto callback = on_command_;
    auto alive = GetWeakFlag();
    CloseMenu();
    if (!alive.expired() && callback) callback(command);
}

void SplitButton::SetEnabled(bool enabled)
{
    HBox::SetEnabled(enabled);
    UpdateArrow();
    if (!enabled) CloseMenu();
}

void SplitButton::SetVisible_(bool visible)
{
    HBox::SetVisible_(visible);
    if (!visible) CloseMenu();
}

void SplitButton::SetInternVisible(bool visible)
{
    HBox::SetInternVisible(visible);
    if (!visible) CloseMenu();
}

void SplitButton::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"text" || name == L"textid") primary_->SetAttribute(name, value);
    else if (name == L"primaryclass") input_detail::SetPartClass(primary_, this, value);
    else if (name == L"arrowclass") input_detail::SetPartClass(arrow_, this, value);
    else if (name == L"arrowwidth") arrow_->SetFixedWidth((std::max)(1, _wtoi(value.c_str())));
    else if (name == L"popupwidth") popup_width_ = (std::max)(1, _wtoi(value.c_str()));
    else if (name == L"menuclass" || name == L"itemclass" || name == L"itemheight") {
        if (name == L"menuclass") menu_class_ = value;
        if (name == L"itemclass") item_class_ = value;
        if (name == L"itemheight") item_height_ = (std::max)(1, _wtoi(value.c_str()));
        list_ = nullptr;
        CloseMenu();
    } else if (name == L"items") {
        std::vector<Command> commands;
        for (const auto& entry : StringHelper::Split(value, L"|")) {
            const auto sep = entry.find(L'=');
            if (sep == std::wstring::npos) return;
            commands.emplace_back(entry.substr(0, sep), entry.substr(sep + 1));
        }
        SetItems(commands);
    } else HBox::SetAttribute(name, value);
}

void SplitButton::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

} // namespace ui
