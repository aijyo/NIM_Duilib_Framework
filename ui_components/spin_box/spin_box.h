#pragma once

#include "duilib/UIlib.h"

namespace ui {

class SpinBox : public HBox {
public:
    enum class ButtonLayout {
        Stacked,
        Sides
    };

    SpinBox();
    ~SpinBox() override;

    double GetValue() const { return value_; }
    int GetIntValue() const;
    bool SetValue(double value, bool notify = true);

    void SetRange(double minValue, double maxValue);
    double GetMin() const { return min_; }
    double GetMax() const { return max_; }

    void SetStep(double step);
    double GetStep() const { return step_; }

    void SetDecimals(int decimals);
    int GetDecimals() const { return decimals_; }

    void SetWrap(bool wrap);
    bool GetWrap() const { return wrap_; }

    void SetMouseWheelEnabled(bool enabled) { mouse_wheel_ = enabled; }
    bool IsMouseWheelEnabled() const { return mouse_wheel_; }

    void SetPrefix(const std::wstring& prefix);
    const std::wstring& GetPrefix() const { return prefix_text_; }

    void SetSuffix(const std::wstring& suffix);
    const std::wstring& GetSuffix() const { return suffix_text_; }

    void SetButtonLayout(ButtonLayout layout);
    ButtonLayout GetButtonLayout() const { return layout_; }

    void StepBy(int steps);
    void StepUp() { StepBy(1); }
    void StepDown() { StepBy(-1); }
    bool CommitEdit(bool notify = true);

    std::wstring FormatValue(double value) const;
    NumberEdit* GetEditor() const;
    Button* GetUpButton() const;
    Button* GetDownButton() const;

    void AttachValueChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetEnabled(bool enabled) override;
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;

private:
    class Editor;
    class StepButton;

    void Paint(IRenderContext* render, const UiRect& rect) override;
    void PaintBorder(IRenderContext* render) override;
    void HandleMessage(EventArgs& event) override;

    void DoInit() override;
    void RebuildLayout();
    void SyncEditorText();
    void UpdateButtonStates();
    void StopRepeat();
    double Normalize(double value) const;
    bool ParseText(const std::wstring& text, double& out) const;
    bool HandleEditorKey(WPARAM key);

    Editor* editor_;
    Label* prefix_;
    Label* suffix_;
    VBox* button_box_;
    StepButton* up_button_;
    StepButton* down_button_;

    double min_ = 0.0;
    double max_ = 100.0;
    double step_ = 1.0;
    double value_ = 0.0;
    double initial_value_ = 0.0;
    bool has_initial_value_ = false;
    int decimals_ = 0;
    int button_width_ = 24;
    bool custom_button_width_ = false;
    bool wrap_ = false;
    bool mouse_wheel_ = true;
    bool writing_ = false;
    ButtonLayout layout_ = ButtonLayout::Stacked;

    std::wstring prefix_text_;
    std::wstring suffix_text_;
    std::wstring focus_border_;
};

} // namespace ui
