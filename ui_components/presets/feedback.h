#pragma once

#include "duilib/UIlib.h"

namespace ui {

class EmptyState : public Box {
public:
    enum class Kind { Empty, NoMatch };

    EmptyState();
    Kind GetKind() const { return kind_; }
    void SetKind(Kind kind);
    void SetTitle(const std::wstring& text);
    void SetDescription(const std::wstring& text);
    void SetActionText(const std::wstring& text);
    void AttachAction(const EventCallback& callback) { action_->AttachClick(callback); }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    Kind kind_ = Kind::Empty;
    std::wstring titleOverride_;
    Label* title_;
    Label* description_;
    Button* action_;
};

class InfoBar : public HBox {
public:
    enum class Severity { Info, Success, Warning, Error };

    InfoBar();
    Severity GetSeverity() const { return severity_; }
    void SetSeverity(Severity severity);
    void SetText(const std::wstring& text);
    std::wstring GetText() const { return message_->GetText(); }
    void SetActionText(const std::wstring& text);
    void SetClosable(bool closable);
    void AttachAction(const EventCallback& callback) { action_->AttachClick(callback); }
    void AttachClose(const EventCallback& callback) { close_->AttachClick(callback); }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    Severity severity_ = Severity::Info;
    std::wstring severityClasses_[4];
    std::wstring badgeClass_;
    void SetSeverityClass(Severity severity, const std::wstring& value);
    Label* badge_;
    Label* message_;
    Button* action_;
    Button* close_;
};

// Children are ordinary XML controls. A stretch Control separates command groups.
class CommandBar : public HBox {
public:
    CommandBar();
};

} // namespace ui
