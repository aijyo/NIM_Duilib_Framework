#pragma once
#include "Button.h"
#include "../Animation/MotionTimeline.h"

namespace ui {

class UILIB_API AttentionButton : public Button {
public:
    AttentionButton() = default;
    AttentionButton(const AttentionButton& other);

    // The next eligible paint starts one reminder. Repeated requests keep the same run.
    void SetAttention(bool requested);
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void Activate() override;
    void AlphaPaint(IRenderContext* render, const UiRect& paint) override;
    void SetPos(UiRect rect) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetEnabled(bool enabled) override;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
    void SetWindow(Window* window) override;

private:
    // Started stays latched after the last beat until the reminder is dismissed.
    enum class ReminderState { Idle, Pending, Started };
    void PaintHalo(IRenderContext* render, const UiRect& paint);
    void InvalidateHalo(const UiRect* nextPosition = nullptr) const;

    ReminderState reminder_ = ReminderState::Idle;
    bool reduced_ = false;
    double strength_ = 0;
    MotionTimeline timeline_;
};

} // namespace ui
