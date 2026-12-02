#include "stdafx.h"
#include "feedback.h"
#include <sstream>

namespace ui {
namespace {

// Custom themes may supply their own styles or use the native control defaults.
void ApplyDefault(Control* part, const wchar_t* name)
{
    const std::wstring attributes = GlobalManager::GetClassAttributes(name);
    if (!attributes.empty()) part->ApplyAttributeList(attributes);
}

void ApplyPartClass(Control* owner, Control* part, const std::wstring& value)
{
    // WindowBuilder sets the owner's window before processing XML attributes;
    // its constructor-created children are attached to that window later.
    part->SetWindow(owner->GetWindow());
    part->SetClass(value);
}

void ConfigureAction(Button* button)
{
    button->SetFixedWidth(DUI_LENGTH_AUTO);
    button->SetFixedHeight(30);
    button->SetAttribute(L"textpadding", L"12,0,12,0");
    button->SetAttribute(L"valign", L"center");
    ApplyDefault(button, L"preset_feedback_action");
    button->SetVisible(false);
}

void SetOptionalText(Label* label, const std::wstring& text)
{
    label->SetText(text);
    label->SetVisible(!text.empty());
}

} // namespace

EmptyState::EmptyState() : title_(new Label), description_(new Label), action_(new Button)
{
    auto content = new VBox;
    content->SetFixedHeight(DUI_LENGTH_AUTO);
    content->SetAttribute(L"valign", L"center");
    content->SetAttribute(L"padding", L"12,6,12,6");
    content->SetAttribute(L"childmargin", L"6");

    title_->SetFixedWidth(DUI_LENGTH_STRETCH);
    title_->SetFixedHeight(26);
    title_->SetAttribute(L"align", L"center,vcenter");
    title_->SetMouseEnabled(false);
    ApplyDefault(title_, L"preset_empty_title");
    description_->SetFixedWidth(DUI_LENGTH_AUTO);
    description_->SetFixedHeight(DUI_LENGTH_AUTO);
    description_->SetAttribute(L"halign", L"center");
    description_->SetSingleLine(false);
    description_->SetTextStyle(DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    description_->SetMouseEnabled(false);
    description_->SetVisible(false);
    ApplyDefault(description_, L"preset_empty_description");
    ConfigureAction(action_);
    action_->SetAttribute(L"halign", L"center");

    content->Add(title_);
    content->Add(description_);
    content->Add(action_);
    Add(content);
    SetKind(Kind::Empty);
}

void EmptyState::SetKind(Kind kind)
{
    kind_ = kind;
    if (titleOverride_.empty())
        title_->SetText(kind == Kind::NoMatch ? L"没有匹配结果" : L"暂无数据");
}

void EmptyState::SetTitle(const std::wstring& text)
{
    titleOverride_ = text;
    if (text.empty()) SetKind(kind_);
    else title_->SetText(text);
}

void EmptyState::SetDescription(const std::wstring& text) { SetOptionalText(description_, text); }
void EmptyState::SetActionText(const std::wstring& text) { SetOptionalText(action_, text); }

void EmptyState::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"kind") {
        if (value == L"empty") SetKind(Kind::Empty);
        else if (value == L"nomatch" || value == L"nofilterresults") SetKind(Kind::NoMatch);
    } else if (name == L"title") SetTitle(value);
    else if (name == L"description") SetDescription(value);
    else if (name == L"actiontext") SetActionText(value);
    else if (name == L"titleclass") ApplyPartClass(this, title_, value);
    else if (name == L"descriptionclass") ApplyPartClass(this, description_, value);
    else if (name == L"actionclass") ApplyPartClass(this, action_, value);
    else Box::SetAttribute(name, value);
}

InfoBar::InfoBar() : badge_(new Label), message_(new Label), action_(new Button), close_(new Button)
{
    SetFixedHeight(46);
    SetAttribute(L"padding", L"12,4,8,4");
    SetAttribute(L"childmargin", L"8");
    SetAttribute(L"borderround", L"6,6");
    badge_->SetFixedWidth(DUI_LENGTH_AUTO);
    badge_->SetFixedHeight(26);
    badge_->SetAttribute(L"valign", L"center");
    badge_->SetAttribute(L"align", L"center,vcenter");
    badge_->SetMouseEnabled(false);
    message_->SetFixedWidth(DUI_LENGTH_STRETCH);
    message_->SetFixedHeight(DUI_LENGTH_STRETCH);
    message_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    ApplyDefault(message_, L"preset_info_message");
    ConfigureAction(action_);
    close_->SetText(L"×");
    close_->SetAttribute(L"tooltiptext", L"关闭通知");
    close_->SetFixedWidth(28);
    close_->SetFixedHeight(28);
    close_->SetAttribute(L"valign", L"center");
    ApplyDefault(close_, L"preset_info_close");
    close_->AttachClick([this](EventArgs*) { SetVisible(false); return true; });

    Add(badge_);
    Add(message_);
    Add(action_);
    Add(close_);
    SetSeverity(Severity::Info);
}

void InfoBar::SetSeverity(Severity severity)
{
    struct Appearance { const wchar_t* label; const wchar_t* barClass; const wchar_t* badgeClass; };
    static const Appearance styles[] = {
        {L"ⓘ 信息", L"preset_info",    L"preset_badge_info"},
        {L"✓ 成功", L"preset_success", L"preset_badge_success"},
        {L"! 警告", L"preset_warning", L"preset_badge_warning"},
        {L"× 错误", L"preset_error",   L"preset_badge_error"}
    };
    const auto index = static_cast<std::size_t>(severity);
    if (index >= _countof(styles)) return;
    severity_ = severity;
    badge_->SetText(styles[index].label);
    ApplyDefault(this, styles[index].barClass);
    ApplyDefault(badge_, styles[index].badgeClass);
    if (!severityClasses_[index].empty()) SetClass(severityClasses_[index]);
    if (!badgeClass_.empty()) ApplyPartClass(this, badge_, badgeClass_);
}

void InfoBar::SetSeverityClass(Severity severity, const std::wstring& value)
{
    severityClasses_[static_cast<std::size_t>(severity)] = value;
    if (severity_ == severity) SetSeverity(severity);
}

void InfoBar::SetText(const std::wstring& text)
{
    message_->SetText(text);
    message_->SetToolTipText(text);
}

void InfoBar::SetActionText(const std::wstring& text) { SetOptionalText(action_, text); }
void InfoBar::SetClosable(bool closable) { close_->SetVisible(closable); }

void InfoBar::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"severity") {
        if (value == L"info") SetSeverity(Severity::Info);
        else if (value == L"success") SetSeverity(Severity::Success);
        else if (value == L"warning") SetSeverity(Severity::Warning);
        else if (value == L"error") SetSeverity(Severity::Error);
    } else if (name == L"text") SetText(value);
    else if (name == L"actiontext") SetActionText(value);
    else if (name == L"closable") SetClosable(value == L"true");
    else if (name == L"infoclass") SetSeverityClass(Severity::Info, value);
    else if (name == L"successclass") SetSeverityClass(Severity::Success, value);
    else if (name == L"warningclass") SetSeverityClass(Severity::Warning, value);
    else if (name == L"errorclass") SetSeverityClass(Severity::Error, value);
    else if (name == L"badgeclass") {
        badgeClass_ = value;
        SetSeverity(severity_);
    }
    else if (name == L"textclass") ApplyPartClass(this, message_, value);
    else if (name == L"actionclass") ApplyPartClass(this, action_, value);
    else if (name == L"closeclass") ApplyPartClass(this, close_, value);
    else HBox::SetAttribute(name, value);
}

CommandBar::CommandBar()
{
    SetFixedHeight(44);
    SetAttribute(L"padding", L"8,4,8,4");
    SetAttribute(L"childmargin", L"6");
    ApplyDefault(this, L"preset_command_bar");
    AttachBubbledEvent(kEventClick, [this](EventArgs* event) {
        if (!more_name_.empty() && event->pSender == ChildNamed(more_name_)) {
            OpenOverflowMenu();
            return false;
        }
        return true;
    });
}

Control* CommandBar::ChildNamed(const std::wstring& name) const
{
    if (!name.empty())
        for (int i = 0; i < GetCount(); ++i)
            if (GetItemAt(i)->GetName() == name) return GetItemAt(i);
    return nullptr;
}

void CommandBar::RestoreCommands()
{
    for (const auto& name : overflow_)
        if (auto* command = ChildNamed(name)) command->SetInternVisible(IsVisible());
    overflow_.clear();
    if (auto* more = ChildNamed(more_name_)) more->SetInternVisible(IsVisible());
}

void CommandBar::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name != L"secondarycommands" && name != L"overflowbutton") {
        HBox::SetAttribute(name, value);
        return;
    }
    ++layout_generation_;
    RestoreCommands();
    if (name == L"overflowbutton") more_name_ = value;
    else {
        secondary_.clear();
        std::wistringstream names(value);
        std::wstring key;
        while (std::getline(names, key, L',')) {
            const auto start = key.find_first_not_of(L" \t");
            if (start == key.npos) continue;
            key = key.substr(start, key.find_last_not_of(L" \t") - start + 1);
            if (std::find(secondary_.begin(), secondary_.end(), key) == secondary_.end())
                secondary_.push_back(key);
        }
    }
    Arrange();
}

bool CommandBar::HideForLayout(const std::wstring& name, unsigned generation)
{
    auto* item = ChildNamed(name);
    if (!item) return true;
    // Losing focus can synchronously remove a command or its entire window.
    auto* window = GetWindow();
    for (auto* focus = window ? window->GetFocus() : nullptr; focus; focus = focus->GetParent()) {
        if (focus == item) {
            auto alive = GetWeakFlag();
            window->SetFocus(nullptr);
            if (alive.expired() || layout_generation_ != generation) return false;
            item = ChildNamed(name);
            break;
        }
    }
    if (item) item->SetInternVisible(false);
    return true;
}

void CommandBar::SetPos(UiRect rect)
{
    const unsigned generation = ++layout_generation_;
    auto* more = ChildNamed(more_name_);
    if (!more || !IsVisible()) {
        RestoreCommands();
        HBox::SetPos(rect);
        return;
    }
    RestoreCommands();
    if (more->IsVisible()) {
        const UiRect padding = GetLayout()->GetPadding();
        CSize available((std::max)(0L, rect.GetWidth() - padding.left - padding.right),
                        (std::max)(0L, rect.GetHeight() - padding.top - padding.bottom));
        const int gap = GetLayout()->GetChildMargin();
        auto width = [&](Control* item) {
            const int measured = item->EstimateSize(available).cx;
            int extent = (std::max)(0, (std::max)(item->GetMinWidth(), measured));
            if (item->GetMaxWidth() >= 0) extent = (std::min)(extent, item->GetMaxWidth());
            const UiRect margin = item->GetMargin();
            return extent + margin.left + margin.right + gap;
        };
        long long needed = -gap;
        for (int i = 0; i < GetCount(); ++i) {
            auto* item = GetItemAt(i);
            if (item != more && item->IsVisible() && !item->IsFloat()) needed += width(item);
        }
        if (needed > available.cx) {
            needed += width(more);
            for (auto it = secondary_.rbegin(); it != secondary_.rend() && needed > available.cx; ++it) {
                auto* item = ChildNamed(*it);
                if (!item || item == more || !item->IsVisible() || item->IsFloat() ||
                    (!dynamic_cast<Button*>(item) && !dynamic_cast<ButtonBox*>(item))) continue;
                needed -= width(item);
                overflow_.push_back(*it);
            }
            std::reverse(overflow_.begin(), overflow_.end());
        }
        auto toHide = overflow_;
        if (toHide.empty()) toHide.push_back(more_name_);
        for (const auto& name : toHide)
            if (!HideForLayout(name, generation)) return;
    }
    HBox::SetPos(rect);
}

bool CommandBar::InvokeCommand(const std::wstring& name)
{
    auto* item = ChildNamed(name);
    if (!item || item->GetName() == more_name_ || !IsVisible() || !IsEnabled() || !item->IsEnabled())
        return false;
    const bool hidden = std::find(overflow_.begin(), overflow_.end(), name) != overflow_.end();
    if (hidden) item->SetInternVisible(true);
    const bool canInvoke = item->IsActivatable() && (dynamic_cast<Button*>(item) || dynamic_cast<ButtonBox*>(item));
    const auto alive = GetWeakFlag();
    if (canInvoke) item->Activate();
    if (hidden && !alive.expired()) SetPos(GetPos());
    return canInvoke;
}

bool CommandBar::OpenOverflowMenu()
{
    auto* more = ChildNamed(more_name_);
    if (!more || !more->IsActivatable() || !GetWindow() || overflow_.empty()) return false;
    HMENU menu = ::CreatePopupMenu();
    if (!menu) return false;
    const auto commands = overflow_;
    for (size_t i = 0; i < commands.size(); ++i) {
        auto* item = ChildNamed(commands[i]);
        if (!item) continue;
        auto* label = dynamic_cast<Label*>(item);
        auto* labelBox = dynamic_cast<LabelBox*>(item);
        std::wstring caption = label ? label->GetText() : labelBox ? labelBox->GetText() : L"";
        if (caption.empty()) caption = item->GetToolTipText();
        if (caption.empty()) caption = commands[i];
        auto* check = dynamic_cast<CheckBox*>(item);
        auto* checkBox = dynamic_cast<CheckBoxBox*>(item);
        UINT flags = MF_STRING | (item->IsEnabled() ? MF_ENABLED : MF_GRAYED);
        if ((check && check->IsSelected()) || (checkBox && checkBox->IsSelected())) flags |= MF_CHECKED;
        ::AppendMenuW(menu, flags, i + 1, caption.c_str());
    }
    auto rect = more->GetPosWithScrollOffset();
    POINT pt = {rect.left, rect.bottom};
    HWND owner = GetWindow()->GetHWND();
    ::ClientToScreen(owner, &pt);
    auto alive = GetWeakFlag();
    const UINT choice = ::TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                            pt.x, pt.y, owner, nullptr);
    ::DestroyMenu(menu);
    if (choice && choice <= commands.size() && !alive.expired()) InvokeCommand(commands[choice - 1]);
    return true;
}

} // namespace ui
