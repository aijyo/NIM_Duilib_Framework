#include "stdafx.h"
#include "spin_box.h"
#include "../input_popup.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace ui {
namespace {

bool ParseDouble(const std::wstring& text, double& out)
{
    std::wstring trimmed = nbase::StringTrim(text.c_str());
    if (trimmed.empty()) return false;
    wchar_t* end = nullptr;
    const double val = wcstod(trimmed.c_str(), &end);
    if (end == trimmed.c_str() || *end != L'\0' || !std::isfinite(val)) return false;
    out = val;
    return true;
}

double ScaleFactor(int decimals)
{
    double factor = 1.0;
    for (int i = 0; i < decimals; ++i) factor *= 10.0;
    return factor;
}

} // namespace

class SpinBox::Editor : public NumberEdit {
public:
    explicit Editor(SpinBox* owner) : owner_(owner) {}

    void OnKeyDown(EventArgs& event) override {
        if (!owner_->HandleEditorKey(event.wParam)) {
            NumberEdit::OnKeyDown(event);
        }
    }

    void OnChar(EventArgs& event) override {
        if (event.wParam == VK_RETURN || event.wParam == VK_ESCAPE) return;
        NumberEdit::OnChar(event);
    }

    void HandleMessage(EventArgs& event) override {
        if (event.Type == kEventMouseScrollWheel && owner_->IsMouseWheelEnabled() &&
            owner_->IsEnabled() && !IsReadOnly()) {
            const int delta = static_cast<int>(event.wParam);
            if (delta != 0) {
                owner_->StepBy(delta > 0 ? 1 : -1);
                return;
            }
        }
        NumberEdit::HandleMessage(event);
    }

private:
    SpinBox* owner_;
};

class SpinBox::StepButton : public Button {
public:
    StepButton(SpinBox* owner, int delta) : owner_(owner), delta_(delta) {}
    ~StepButton() override { StopRepeat(); }

    void SetSidesMode(bool sides) {
        if (sides_ == sides) return;
        sides_ = sides;
        Invalidate();
    }

    void StopRepeat() {
        pressing_ = false;
        repeat_flag_.Cancel();
    }

    void Activate() override {
        // Stepping happens on button-down with auto-repeat; avoid double-stepping on button-up.
    }

    void HandleMessage(EventArgs& event) override {
        if (!IsEnabled()) {
            StopRepeat();
            Button::HandleMessage(event);
            return;
        }
        if (event.Type == kEventMouseButtonDown || event.Type == kEventInternalDoubleClick) {
            SetMouseFocused(true);
            pressing_ = true;
            m_uButtonState = kControlStatePushed;
            Invalidate();
            owner_->StepBy(delta_);
            StartRepeat();
            return;
        }
        if (event.Type == kEventMouseButtonUp) {
            StopRepeat();
            SetMouseFocused(false);
            m_uButtonState = IsPointInWithScrollOffset(event.ptMouse) ? kControlStateHot : kControlStateNormal;
            Invalidate();
            return;
        }
        if (event.Type == kEventMouseLeave || event.Type == kEventInternalKillFocus) {
            StopRepeat();
        }
        Button::HandleMessage(event);
    }

protected:
    void PaintText(IRenderContext* render) override {
        if (!GetText().empty()) {
            Button::PaintText(render);
            return;
        }
        const UiRect rect = GetPos();
        if (rect.GetWidth() <= 0 || rect.GetHeight() <= 0) return;
        const int cx = rect.left + rect.GetWidth() / 2;
        const int cy = rect.top + rect.GetHeight() / 2;
        std::wstring colorName = GetStateTextColor(IsEnabled() ? GetState() : kControlStateDisabled);
        if (colorName.empty()) colorName = GetStateTextColor(kControlStateNormal);
        const DWORD color = GlobalManager::GetTextColor(colorName);
        const int stroke = (std::max)(1, input_detail::Scaled(2));
        auto pen = GlobalManager::CreatePen(color, stroke);
        pen->SetStartCap(IPen::LineCapRound);
        pen->SetEndCap(IPen::LineCapRound);
        pen->SetLineJoin(IPen::LineJoinRound);

        if (sides_) {
            const int arm = (std::max)(3, input_detail::Scaled(4));
            render->DrawLine(pen.get(), cx - arm, cy, cx + arm, cy);
            if (delta_ > 0) {
                render->DrawLine(pen.get(), cx, cy - arm, cx, cy + arm);
            }
        }
        else {
            const int span = (std::max)(2, input_detail::Scaled(3));
            const int half = (std::max)(1, input_detail::Scaled(2));
            CPoint pts[3];
            if (delta_ > 0) {
                pts[0] = CPoint(cx - span, cy + half);
                pts[1] = CPoint(cx, cy - half);
                pts[2] = CPoint(cx + span, cy + half);
            }
            else {
                pts[0] = CPoint(cx - span, cy - half);
                pts[1] = CPoint(cx, cy + half);
                pts[2] = CPoint(cx + span, cy - half);
            }
            auto path = GlobalManager::CreatePath();
            path->AddLines(pts, 3);
            render->DrawPath(path.get(), pen.get());
        }
    }

private:
    void StartRepeat() {
        repeat_flag_.Cancel();
        auto weak = repeat_flag_.GetWeakFlag();
        TimerManager::GetInstance()->AddCancelableTimer(weak, [this]() {
            if (!pressing_ || !IsEnabled() || !IsVisible()) {
                StopRepeat();
                return;
            }
            owner_->StepBy(delta_);
            auto repeatWeak = repeat_flag_.GetWeakFlag();
            TimerManager::GetInstance()->AddCancelableTimer(repeatWeak, [this]() {
                if (!pressing_ || !IsEnabled() || !IsVisible()) {
                    StopRepeat();
                    return;
                }
                owner_->StepBy(delta_);
            }, 70, TimerManager::REPEAT_FOREVER);
        }, 400, 1);
    }

    SpinBox* owner_;
    int delta_;
    bool sides_ = false;
    bool pressing_ = false;
    nbase::WeakCallbackFlag repeat_flag_;
};

SpinBox::SpinBox()
    : editor_(new Editor(this)),
      prefix_(new Label),
      suffix_(new Label),
      button_box_(new VBox),
      up_button_(new StepButton(this, 1)),
      down_button_(new StepButton(this, -1))
{
    SetFixedHeight(36);
    SetBorderSize(1);
    SetBorderColor(input_detail::SkinColor(input_detail::kLine));
    SetBorderRound(CSize(7, 7));
    SetBkColor(input_detail::SkinColor(input_detail::kSurface));
    SetAttribute(L"padding", L"2,2,2,2");
    focus_border_ = input_detail::SkinColor(input_detail::kAccent);

    prefix_->SetVisible(false);
    prefix_->SetMouseEnabled(false);
    prefix_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    prefix_->SetFixedHeight(DUI_LENGTH_STRETCH);
    prefix_->SetAttribute(L"align", L"center,vcenter");
    prefix_->SetAttribute(L"textpadding", L"8,0,2,0");
    prefix_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    prefix_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#95a39c"));

    suffix_->SetVisible(false);
    suffix_->SetMouseEnabled(false);
    suffix_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    suffix_->SetFixedHeight(DUI_LENGTH_STRETCH);
    suffix_->SetAttribute(L"align", L"center,vcenter");
    suffix_->SetAttribute(L"textpadding", L"2,0,8,0");
    suffix_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kMuted));
    suffix_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#95a39c"));

    editor_->SetIntOnly(true);
    editor_->SetAllowNegative(false);
    editor_->SetWantTab(false);
    editor_->SetAttribute(L"padding", L"8,0,6,0");
    editor_->SetAttribute(L"align", L"left,vcenter");
    editor_->SetAttribute(L"normaltextcolor", input_detail::SkinColor(input_detail::kInk));
    editor_->SetAttribute(L"disabledtextcolor", input_detail::SkinColor(L"#95a39c"));
    editor_->SetAttribute(L"promptcolor", input_detail::SkinColor(input_detail::kMuted));

    auto configureButton = [](StepButton* btn) {
        btn->SetFixedHeight(DUI_LENGTH_STRETCH);
        btn->SetFixedWidth(DUI_LENGTH_STRETCH);
        btn->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kAccent));
        btn->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(L"#b2bfb8"));
        btn->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
        btn->SetStateColor(kControlStatePushed, input_detail::SkinColor(L"#cce5d8"));
        btn->SetBorderRound(CSize(4, 4));
        btn->SetCursorType(kCursorHand);
    };
    configureButton(up_button_);
    configureButton(down_button_);

    button_box_->SetFixedWidth(button_width_);
    button_box_->SetFixedHeight(DUI_LENGTH_STRETCH);
    button_box_->SetAttribute(L"childmargin", L"1");

    RebuildLayout();

    editor_->AttachKillFocus([this](EventArgs*) {
        CommitEdit(true);
        Invalidate();
        return true;
    });
    AttachBubbledEvent(kEventSetFocus, [this](EventArgs*) { Invalidate(); return true; });
    AttachBubbledEvent(kEventKillFocus, [this](EventArgs*) { Invalidate(); return true; });

    SyncEditorText();
    UpdateButtonStates();
}

SpinBox::~SpinBox()
{
    StopRepeat();
    if (layout_ == ButtonLayout::Sides && button_box_) {
        button_box_->SetWindow(nullptr, nullptr, false);
        delete button_box_;
        button_box_ = nullptr;
    }
}

NumberEdit* SpinBox::GetEditor() const { return editor_; }
Button* SpinBox::GetUpButton() const { return up_button_; }
Button* SpinBox::GetDownButton() const { return down_button_; }

void SpinBox::StopRepeat()
{
    if (up_button_) up_button_->StopRepeat();
    if (down_button_) down_button_->StopRepeat();
}

void SpinBox::RebuildLayout()
{
    SetAutoDestroy(false);
    button_box_->SetAutoDestroy(false);
    RemoveAll();
    button_box_->RemoveAll();

    const bool sides = (layout_ == ButtonLayout::Sides);
    up_button_->SetSidesMode(sides);
    down_button_->SetSidesMode(sides);

    if (sides) {
        const int w = custom_button_width_ ? button_width_ : 30;
        down_button_->SetFixedWidth(w);
        up_button_->SetFixedWidth(w);
        down_button_->SetFixedHeight(DUI_LENGTH_STRETCH);
        up_button_->SetFixedHeight(DUI_LENGTH_STRETCH);
        Add(down_button_);
        Add(prefix_);
        Add(editor_);
        Add(suffix_);
        Add(up_button_);
    }
    else {
        const int w = custom_button_width_ ? button_width_ : 24;
        button_box_->SetFixedWidth(w);
        up_button_->SetFixedWidth(DUI_LENGTH_STRETCH);
        down_button_->SetFixedWidth(DUI_LENGTH_STRETCH);
        up_button_->SetFixedHeight(DUI_LENGTH_STRETCH);
        down_button_->SetFixedHeight(DUI_LENGTH_STRETCH);
        button_box_->Add(up_button_);
        button_box_->Add(down_button_);
        Add(prefix_);
        Add(editor_);
        Add(suffix_);
        Add(button_box_);
    }

    button_box_->SetAutoDestroy(true);
    SetAutoDestroy(true);
    Arrange();
    Invalidate();
}

double SpinBox::Normalize(double value) const
{
    const double factor = ScaleFactor(decimals_);
    double clamped = (std::max)(min_, (std::min)(max_, value));
    double rounded = std::round(clamped * factor) / factor;
    if (rounded < min_) rounded = min_;
    if (rounded > max_) rounded = max_;
    if (std::fabs(rounded) < 0.5 / factor) rounded = 0.0;
    return rounded;
}

std::wstring SpinBox::FormatValue(double value) const
{
    wchar_t buf[64] = {};
    swprintf_s(buf, L"%.*f", decimals_, Normalize(value));
    return buf;
}

int SpinBox::GetIntValue() const
{
    return static_cast<int>(std::llround(value_));
}

void SpinBox::SyncEditorText()
{
    writing_ = true;
    editor_->SetText(FormatValue(value_));
    writing_ = false;
}

void SpinBox::UpdateButtonStates()
{
    const double eps = 0.5 / ScaleFactor(decimals_ + 2);
    const bool editable = IsEnabled() && !editor_->IsReadOnly();
    const bool canUp = editable && (wrap_ || value_ < max_ - eps);
    const bool canDown = editable && (wrap_ || value_ > min_ + eps);
    up_button_->SetEnabled(canUp);
    down_button_->SetEnabled(canDown);
    if (!canUp) up_button_->StopRepeat();
    if (!canDown) down_button_->StopRepeat();
}

bool SpinBox::SetValue(double value, bool notify)
{
    if (!std::isfinite(value)) return false;
    has_initial_value_ = false;
    const double normalized = Normalize(value);
    const double eps = 0.5 / ScaleFactor(decimals_ + 2);
    const bool changed = std::fabs(normalized - value_) > eps;
    value_ = normalized;
    SyncEditorText();
    UpdateButtonStates();
    if (changed && notify && GetWindow()) {
        GetWindow()->SendNotify(this, kEventValueChange, static_cast<WPARAM>(GetIntValue()), 0);
    }
    return true;
}

void SpinBox::SetRange(double minValue, double maxValue)
{
    if (!std::isfinite(minValue) || !std::isfinite(maxValue)) return;
    if (minValue > maxValue) maxValue = minValue;
    min_ = minValue;
    max_ = maxValue;
    editor_->SetAllowNegative(min_ < 0.0);
    value_ = Normalize(value_);
    SyncEditorText();
    UpdateButtonStates();
}

void SpinBox::SetStep(double step)
{
    if (std::isfinite(step) && step > 0.0) {
        step_ = step;
    }
}

void SpinBox::SetDecimals(int decimals)
{
    decimals_ = (std::max)(0, (std::min)(6, decimals));
    editor_->SetIntOnly(decimals_ == 0);
    value_ = Normalize(value_);
    SyncEditorText();
    UpdateButtonStates();
}

void SpinBox::SetWrap(bool wrap)
{
    wrap_ = wrap;
    UpdateButtonStates();
}

void SpinBox::SetPrefix(const std::wstring& prefix)
{
    prefix_text_ = prefix;
    prefix_->SetText(prefix);
    prefix_->SetVisible(!prefix.empty());
    Arrange();
}

void SpinBox::SetSuffix(const std::wstring& suffix)
{
    suffix_text_ = suffix;
    suffix_->SetText(suffix);
    suffix_->SetVisible(!suffix.empty());
    Arrange();
}

void SpinBox::SetButtonLayout(ButtonLayout layout)
{
    if (layout_ == layout) return;
    layout_ = layout;
    RebuildLayout();
}

bool SpinBox::ParseText(const std::wstring& text, double& out) const
{
    return ParseDouble(text, out);
}

bool SpinBox::CommitEdit(bool notify)
{
    double parsed = 0.0;
    if (!ParseText(editor_->GetText(), parsed)) {
        SyncEditorText();
        return false;
    }
    SetValue(parsed, notify);
    return true;
}

void SpinBox::StepBy(int steps)
{
    if (!IsEnabled() || editor_->IsReadOnly() || steps == 0) return;

    double base = value_;
    double typed = 0.0;
    if (ParseText(editor_->GetText(), typed)) {
        base = Normalize(typed);
    }

    const double eps = 0.5 / ScaleFactor(decimals_ + 2);
    double next = base + static_cast<double>(steps) * step_;
    if (wrap_) {
        if (next > max_ + eps) next = min_;
        else if (next < min_ - eps) next = max_;
    }
    SetValue(next, true);
}

bool SpinBox::HandleEditorKey(WPARAM key)
{
    const int multiplier = (::GetKeyState(VK_SHIFT) < 0) ? 10 : 1;
    if (key == VK_UP) {
        StepBy(multiplier);
        return true;
    }
    if (key == VK_DOWN) {
        StepBy(-multiplier);
        return true;
    }
    if (key == VK_PRIOR) {
        StepBy(10);
        return true;
    }
    if (key == VK_NEXT) {
        StepBy(-10);
        return true;
    }
    if (key == VK_RETURN) {
        CommitEdit(true);
        editor_->SetSelAll();
        return true;
    }
    if (key == VK_ESCAPE) {
        SyncEditorText();
        editor_->SetSelAll();
        return true;
    }
    return false;
}

void SpinBox::HandleMessage(EventArgs& event)
{
    if (event.Type == kEventMouseScrollWheel && mouse_wheel_ && IsEnabled() && !editor_->IsReadOnly()) {
        const int delta = static_cast<int>(event.wParam);
        if (delta != 0) {
            StepBy(delta > 0 ? 1 : -1);
            return;
        }
    }
    HBox::HandleMessage(event);
}

void SpinBox::Paint(IRenderContext* render, const UiRect& rect)
{
    input_detail::EnsurePalette();
    HBox::Paint(render, rect);
}

void SpinBox::PaintBorder(IRenderContext* render)
{
    const bool highlight = !focus_border_.empty() &&
        (editor_->IsFocused() || up_button_->IsFocused() || down_button_->IsFocused());
    if (highlight) m_strBorderColor.swap(focus_border_);
    HBox::PaintBorder(render);
    if (highlight) m_strBorderColor.swap(focus_border_);
}

void SpinBox::SetEnabled(bool enabled)
{
    HBox::SetEnabled(enabled);
    if (!enabled) StopRepeat();
    UpdateButtonStates();
}

void SpinBox::SetVisible(bool visible)
{
    if (!visible) StopRepeat();
    HBox::SetVisible(visible);
}

void SpinBox::SetInternVisible(bool visible)
{
    if (!visible) StopRepeat();
    HBox::SetInternVisible(visible);
}

void SpinBox::DoInit()
{
    HBox::DoInit();
    if (has_initial_value_) SetValue(initial_value_, false);
}

void SpinBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    double num = 0.0;
    if (name == L"min") {
        if (ParseDouble(value, num)) SetRange(num, (std::max)(num, max_));
    }
    else if (name == L"max") {
        if (ParseDouble(value, num)) SetRange((std::min)(min_, num), num);
    }
    else if (name == L"step") {
        if (ParseDouble(value, num)) SetStep(num);
    }
    else if (name == L"decimals") {
        SetDecimals(_wtoi(value.c_str()));
    }
    else if (name == L"value") {
        if (ParseDouble(value, num)) {
            SetValue(num, false);
            // XML classes precede instance range and precision overrides.
            if (!GetParent()) { initial_value_ = num; has_initial_value_ = true; }
        }
    }
    else if (name == L"wrap") {
        SetWrap(value == L"true");
    }
    else if (name == L"mousewheel") {
        SetMouseWheelEnabled(value == L"true");
    }
    else if (name == L"prefix") {
        SetPrefix(value);
    }
    else if (name == L"suffix") {
        SetSuffix(value);
    }
    else if (name == L"buttonlayout") {
        SetButtonLayout(value == L"sides" ? ButtonLayout::Sides : ButtonLayout::Stacked);
    }
    else if (name == L"buttonwidth") {
        int w = _wtoi(value.c_str());
        if (w >= 14 && w <= 120) {
            button_width_ = w;
            custom_button_width_ = true;
            if (layout_ == ButtonLayout::Sides) {
                down_button_->SetFixedWidth(w);
                up_button_->SetFixedWidth(w);
            }
            else {
                button_box_->SetFixedWidth(w);
            }
            Arrange();
        }
    }
    else if (name == L"upbuttontext") {
        up_button_->SetText(value);
    }
    else if (name == L"downbuttontext") {
        down_button_->SetText(value);
    }
    else if (name == L"readonly") {
        editor_->SetReadOnly(value == L"true");
        UpdateButtonStates();
    }
    else if (name == L"focusbordercolor") {
        focus_border_ = input_detail::SkinColor(value);
        Invalidate();
    }
    else if (name == L"editclass") {
        input_detail::SetPartClass(editor_, this, value);
    }
    else if (name == L"buttonclass") {
        input_detail::SetPartClass(up_button_, this, value);
        input_detail::SetPartClass(down_button_, this, value);
    }
    else if (name == L"upbuttonclass") {
        input_detail::SetPartClass(up_button_, this, value);
    }
    else if (name == L"downbuttonclass") {
        input_detail::SetPartClass(down_button_, this, value);
    }
    else if (name == L"buttonboxclass") {
        input_detail::SetPartClass(button_box_, this, value);
    }
    else if (name == L"prefixclass") {
        input_detail::SetPartClass(prefix_, this, value);
    }
    else if (name == L"suffixclass") {
        input_detail::SetPartClass(suffix_, this, value);
    }
    else if (name == L"textalign") {
        std::wstring mapped = (value == L"center") ? L"hcenter" : value;
        editor_->SetAttribute(L"align", mapped + L",vcenter");
    }
    else if (name == L"font") {
        editor_->SetAttribute(name, value);
        prefix_->SetAttribute(name, value);
        suffix_->SetAttribute(name, value);
    }
    else if (name == L"normaltextcolor" || name == L"disabledtextcolor" ||
             name == L"prompttext" || name == L"prompttextid" || name == L"promptcolor") {
        editor_->SetAttribute(name, value);
    }
    else {
        HBox::SetAttribute(name, value);
    }
}

} // namespace ui
