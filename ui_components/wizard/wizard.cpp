#include "stdafx.h"
#include "wizard.h"
#include "../input_popup.h"
#include "../presets/validation_field.h"

namespace ui {
namespace {
class ArrowStep : public CheckBox {
public:
    ArrowStep() {
        GlobalManager::AddDefaultTextColor(L"studio_primary", 0xff186653);
        GlobalManager::AddDefaultTextColor(L"studio_onaccent", 0xffffffff);
    }
    bool completed = false;
    std::unique_ptr<IPath> Shape() const {
        const auto r = GetPos();
        const int mid = (r.top + r.bottom) / 2;
        const CPoint points[] = {{r.left,r.top},{r.right-11,r.top},{r.right,mid},
                                 {r.right-11,r.bottom},{r.left,r.bottom},{r.left+11,mid}};
        auto path = GlobalManager::CreatePath();
        path->AddPolygon(points, _countof(points));
        return path;
    }
    void Paint(IRenderContext* render, const UiRect&) override {
        auto fill = IsSelected() ? L"studio_primary" : completed ? L"workspace_tint" : L"workspace_panel";
        render->FillPath(Shape().get(), GlobalManager::CreateBrush(GlobalManager::GetTextColor(fill)).get());
        auto rc = GetPos();
        rc.Deflate({13,0,13,0});
        render->DrawText(rc, GetText(), GlobalManager::GetTextColor(IsSelected() ? L"studio_onaccent" : L"workspace_ink"),
                         L"system_bold_14", DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    }
    Control* FindControl(FINDCONTROLPROC proc, LPVOID data, UINT flags, CPoint scroll = {}) override {
        if (flags & UIFIND_HITTEST) {
            auto point = static_cast<POINT*>(data);
            if (!Shape()->IsContainsPoint(point->x, point->y)) return nullptr;
        }
        return CheckBox::FindControl(proc, data, flags, scroll);
    }
    void Activate() override { Button::Activate(); }
};

Control* CALLBACK FirstTabStop(Control* control, LPVOID)
{
    return (control->GetControlFlags() & UIFLAG_TABSTOP) ? control : nullptr;
}
}

void WizardPage::SetTitle(const std::wstring& title)
{
    title_ = title;
    if (owner_) owner_->Refresh();
}

void WizardPage::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"title") SetTitle(value);
    else VBox::SetAttribute(name, value);
}

Wizard::Wizard() : header_(new HBox), pages_(new Box), footer_(new HBox),
    cancel_(new Button), back_(new Button), next_(new AttentionButton), next_text_(L"下一步"), finish_text_(L"完成")
{
    header_->SetFixedHeight(40);
    header_->GetLayout()->SetChildMargin(4);
    footer_->SetFixedHeight(48);
    footer_->GetLayout()->SetChildMargin(8);
    for (auto* button : std::initializer_list<Button*>{cancel_, back_, next_}) {
        button->SetFixedWidth(86);
        button->SetFixedHeight(34);
        button->SetAttribute(L"valign", L"center");
        button->SetCursorType(kCursorHand);
        button->SetBorderRound(CSize(5, 5));
        button->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
        button->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
        button->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    }
    next_->SetStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
    next_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(L"#ffffff"));
    next_->SetStateColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kLine));
    back_->SetText(L"上一步");
    cancel_->SetText(L"取消");
    cancel_->SetVisible_(false);
    footer_->Add(cancel_);
    footer_->Add(new Control);
    footer_->Add(back_);
    footer_->Add(next_);
    VBox::Add(header_);
    VBox::Add(pages_);
    VBox::Add(footer_);
    back_->AttachClick([this](EventArgs*) { Back(); return true; });
    next_->AttachClick([this](EventArgs*) { Next(); return true; });
    cancel_->AttachClick([this](EventArgs*) {
        const auto callback = on_cancel_;
        if (!busy_ && !finished_ && callback) callback();
        return true;
    });
    Refresh();
}

Wizard::~Wizard()
{
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
}

void Wizard::SetCancelCallback(std::function<void()> callback)
{
    on_cancel_ = std::move(callback);
    cancel_->SetVisible_(static_cast<bool>(on_cancel_));
}

WizardPage* Wizard::GetItemAt(std::size_t index) const
{
    return static_cast<WizardPage*>(pages_->GetItemAt(index));
}

bool Wizard::AddAt(Control* child, std::size_t index)
{
    auto page = dynamic_cast<WizardPage*>(child);
    if (!page || page->owner_ || index > static_cast<size_t>(GetCount()) || busy_) return false;
    if (!pages_->AddAt(page, index)) return false;
    page->owner_ = this;
    if (!current_) current_ = page;
    page->SetVisible_(page == current_);
    CheckBox* marker = arrow_steps_ ? new ArrowStep : new CheckBox;
    marker->SetFixedWidth(DUI_LENGTH_STRETCH);
    marker->SetFixedHeight(DUI_LENGTH_STRETCH);
    marker->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    marker->SetSelectedStateColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMist));
    marker->SetAttribute(L"selectedtextcolor", input_detail::SkinColor(input_detail::kAccent));
    marker->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (!step_class_.empty()) input_detail::SetPartClass(marker, this, step_class_);
    marker->SetMouseEnabled(arrow_steps_);
    marker->SetKeyboardEnabled(arrow_steps_);
    if (arrow_steps_) marker->AttachClick([this, page](EventArgs*) {
        if (!busy_ && !finished_ && GetItemIndex(page) < GetCurrentStep()) ShowStep(page);
        return true;
    });
    header_->AddAt(marker, index);
    finished_ = false;
    Refresh();
    return true;
}

void Wizard::ReleasePage(WizardPage* page)
{
    page->owner_ = nullptr;
    if (!IsAutoDestroy()) {
        page->SetWindow(nullptr, nullptr, false);
        page->SetInternVisible(true);
        page->SetVisible_(true);
    }
}

bool Wizard::RemoveAt(std::size_t index)
{
    auto page = GetItemAt(index);
    if (!page || busy_) return false;
    const bool removedCurrent = (current_ == page);
    ReleasePage(page);
    if (removedCurrent) current_ = nullptr;
    pages_->RemoveAt(index);
    header_->RemoveAt(index);
    if (removedCurrent && GetCount()) {
        current_ = GetItemAt((std::min)(static_cast<int>(index), GetCount() - 1));
        current_->SetVisible_(true);
    }
    finished_ = false;
    Refresh();
    if (removedCurrent && GetWindow()) GetWindow()->SendNotify(this, kEventSelect, GetCurrentStep(), index);
    return true;
}

void Wizard::RemoveAll()
{
    if (busy_) return;
    const int previous = GetCurrentStep();
    for (int i = 0; i < GetCount(); ++i) ReleasePage(GetItemAt(i));
    current_ = nullptr;
    header_->RemoveAll();
    pages_->RemoveAll();
    finished_ = false;
    Refresh();
    if (previous >= 0 && GetWindow()) GetWindow()->SendNotify(this, kEventSelect, -1, previous);
}

bool Wizard::SetItemIndex(Control* child, std::size_t index)
{
    if (busy_ || !pages_->SetItemIndex(child, index)) return false;
    Refresh();
    return true;
}

void Wizard::Refresh()
{
    const int current = GetCurrentStep();
    for (int i = 0; i < GetCount(); ++i) {
        auto marker = static_cast<CheckBox*>(header_->GetItemAt(i));
        marker->SetText(std::to_wstring(i + 1) + L"  " + GetItemAt(i)->GetTitle());
        marker->SetToolTipText(GetItemAt(i)->GetTitle());
        marker->Selected(i == current, false);
        if (auto arrow = dynamic_cast<ArrowStep*>(marker)) {
            arrow->completed = i < current;
            arrow->SetEnabled(IsEnabled() && i < current);
            arrow->Invalidate();
        }
    }
    next_->SetText(current >= 0 && current == GetCount() - 1 ? finish_text_ : next_text_);
    next_->SetEnabled(IsEnabled() && current >= 0 && !finished_);
    back_->SetEnabled(IsEnabled() && current > 0 && !finished_);
    cancel_->SetEnabled(IsEnabled() && !finished_);
}

void Wizard::ShowStep(WizardPage* page)
{
    const int previous = GetCurrentStep();
    current_->SetVisible_(false);
    current_ = page;
    current_->SetVisible_(true);
    Refresh();
    if (auto window = GetWindow()) {
        auto weak = GetWeakFlag();
        Control* target = page->FindControl(FirstTabStop, nullptr, UIFIND_VISIBLE | UIFIND_ENABLED);
        (target ? target : next_)->SetFocus();
        if (!weak.expired()) window->SendNotify(this, kEventSelect, GetCurrentStep(), previous);
    }
}

bool Wizard::Back()
{
    if (busy_ || finished_ || !IsEnabled() || GetCurrentStep() <= 0) return false;
    ShowStep(GetItemAt(GetCurrentStep() - 1));
    return true;
}

bool Wizard::Next()
{
    if (busy_ || finished_ || !IsEnabled() || !current_) return false;
    busy_ = true;
    auto weak = GetWeakFlag();
    const auto validate = validator_;
    bool valid = ValidationField::ValidateAll(current_);
    if (!weak.expired() && valid && validate) valid = validate(current_);
    if (weak.expired()) return false;
    if (!valid) { busy_ = false; return false; }
    if (auto page = GetItemAt(GetCurrentStep() + 1)) {
        ShowStep(page);
        if (!weak.expired()) busy_ = false;
        return true;
    }
    const auto finish = finish_;
    const bool accepted = !finish || finish();
    if (!weak.expired()) {
        busy_ = false;
        finished_ = accepted;
        Refresh();
    }
    return accepted;
}

void Wizard::SetEnabled(bool enabled)
{
    VBox::SetEnabled(enabled);
    Refresh();
}

void Wizard::ApplyButtonClasses()
{
    if (!button_class_.empty())
        for (auto* button : std::initializer_list<Button*>{cancel_, back_, next_})
            input_detail::SetPartClass(button, this, button_class_);
    if (!cancel_class_.empty()) input_detail::SetPartClass(cancel_, this, cancel_class_);
    if (!back_class_.empty()) input_detail::SetPartClass(back_, this, back_class_);
    if (!next_class_.empty()) input_detail::SetPartClass(next_, this, next_class_);
}

void Wizard::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"arrowsteps") arrow_steps_ = value == L"true";
    else if (name == L"headerclass") input_detail::SetPartClass(header_, this, value);
    else if (name == L"contentclass") input_detail::SetPartClass(pages_, this, value);
    else if (name == L"footerclass") input_detail::SetPartClass(footer_, this, value);
    else if (name == L"stepclass") {
        step_class_ = value;
        for (int i = 0; i < header_->GetCount(); ++i) input_detail::SetPartClass(header_->GetItemAt(i), this, value);
    } else if (name == L"buttonclass") { button_class_ = value; ApplyButtonClasses(); }
    else if (name == L"backbuttonclass") { back_class_ = value; ApplyButtonClasses(); }
    else if (name == L"nextbuttonclass") { next_class_ = value; ApplyButtonClasses(); }
    else if (name == L"cancelbuttonclass") { cancel_class_ = value; ApplyButtonClasses(); }
    else if (name == L"backtext") back_->SetText(value);
    else if (name == L"canceltext") cancel_->SetText(value);
    else if (name == L"nexttext") { next_text_ = value; Refresh(); }
    else if (name == L"finishtext") { finish_text_ = value; Refresh(); }
    else VBox::SetAttribute(name, value);
}

} // namespace ui
