#include "stdafx.h"
#include "feedback.h"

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
}

} // namespace ui
