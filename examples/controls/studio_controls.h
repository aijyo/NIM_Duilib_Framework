#pragma once
#include "ui_components/advanced_controls.h"

namespace gallery
{
ui::Control *CreateStudioControl(const std::wstring &type);

class VolumeDial : public ui::Control
{
  public:
    void SetValue(int value);
    int Value() const
    {
        return value_;
    }
    UINT GetControlFlags() const override;
    void HandleMessage(ui::EventArgs &event) override;
    void Paint(ui::IRenderContext *render, const ui::UiRect &paint) override;
    std::function<void(int)> changed;

  private:
    int value_ = 70;
};

class ValidationBubble : public ui::Control
{
  public:
    void Show(ui::Control *editor, const std::wstring &message);
    void Dismiss();
    void Paint(ui::IRenderContext *render, const ui::UiRect &paint) override;

  private:
    ui::Control *editor_ = nullptr;
    std::wstring message_;
    ui::MotionTimeline shake_;
};

class CourseSkeleton : public ui::Control
{
  public:
    void Load(std::function<void()> ready);
    void Paint(ui::IRenderContext *render, const ui::UiRect &paint) override;

  private:
    ui::MotionTimeline sweep_;
    double progress_ = 0;
};

class GuideLayer : public ui::Button
{
  public:
    using Step = std::pair<ui::Control *, std::wstring>;
    void Start(std::vector<Step> steps);
    void Advance();
    void HandleMessage(ui::EventArgs &event) override;
    void Paint(ui::IRenderContext *render, const ui::UiRect &paint) override;

  private:
    void Finish();
    std::vector<Step> steps_;
    size_t current_ = 0;
    ui::Control *previous_focus_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> previous_life_;
    ui::UiRect next_, skip_;
};

class ChartTools : public ui::Control
{
  public:
    void Paint(ui::IRenderContext *render, const ui::UiRect &paint) override;
    ui::Control *FindControl(ui::FINDCONTROLPROC proc, LPVOID data, UINT flags, ui::CPoint scroll = {}) override;
    void HandleMessage(ui::EventArgs &event) override;
    std::function<void(int)> action;

  private:
    int Hit(ui::CPoint point) const;
    bool open_ = false;
};

void BindFilterFold(ui::Window *window, const wchar_t *toggle, const wchar_t *panel, int expandedHeight,
                    ui::MotionTimeline &motion);
} // namespace gallery
