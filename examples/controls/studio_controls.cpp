#include "stdafx.h"
#include "studio_controls.h"
#include "gallery_resources.h"
#include <cmath>

namespace gallery
{
namespace
{
using namespace ui;
constexpr double pi = 3.141592653589793;
DWORD Color(const wchar_t *key)
{
    return GlobalManager::GetTextColor(key);
}
int Bound(int v, int lo, int hi)
{
    return (std::max)(lo, (std::min)(v, hi));
}
int Duration(int ms)
{
    BOOL enabled = TRUE;
    return ::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled ? 0 : ms;
}
void Text(IRenderContext *r, UiRect rect, const std::wstring &s, const wchar_t *color,
          const wchar_t *font = L"system_bold_14", UINT align = DT_CENTER | DT_VCENTER)
{
    r->DrawText(rect, s, Color(color), font, align | DT_SINGLELINE | DT_END_ELLIPSIS);
}
void Round(IRenderContext *r, UiRect rect, int radius, const wchar_t *color)
{
    if (rect.IsRectEmpty())
        return;
    const int d = (std::min)(2 * radius, (std::min)(rect.GetWidth(), rect.GetHeight()));
    auto path = GlobalManager::CreatePath();
    path->AddArc(rect.left, rect.top, d, d, 180, 90);
    path->AddArc(rect.right - d, rect.top, d, d, 270, 90);
    path->AddArc(rect.right - d, rect.bottom - d, d, d, 0, 90);
    path->AddArc(rect.left, rect.bottom - d, d, d, 90, 90);
    path->CloseFigure();
    r->FillPath(path.get(), GlobalManager::CreateBrush(Color(color)).get());
}
void Polygon(IRenderContext *r, const CPoint *points, int count, const wchar_t *color)
{
    auto path = GlobalManager::CreatePath();
    path->AddPolygon(points, count);
    r->FillPath(path.get(), GlobalManager::CreateBrush(Color(color)).get());
}
class StudioCheckBox : public CheckBox
{
    void PaintStatusImage(IRenderContext *r) override
    {
        const auto rc = GetPos();
        int x = rc.left + 1, y = (rc.top + rc.bottom) / 2 - 8;
        UiRect mark{x, y, x + 16, y + 16};
        if (IsSelected())
        {
            Round(r, mark, 4, L"studio_primary");
            auto pen = GlobalManager::CreatePen(Color(L"studio_onaccent"), 2);
            r->DrawLine(pen.get(), x + 3, y + 8, x + 6, y + 11);
            r->DrawLine(pen.get(), x + 6, y + 11, x + 13, y + 4);
        }
        else
            r->DrawRoundRect(mark, {4, 4}, 1, Color(L"workspace_muted"));
    }
};
class StudioOption : public Option
{
    void PaintStatusImage(IRenderContext *r) override
    {
        const auto rc = GetPos();
        int x = rc.left + 1, y = (rc.top + rc.bottom) / 2 - 8;
        r->DrawEllipse({x, y, x + 16, y + 16}, 1, Color(IsSelected() ? L"workspace_accent" : L"workspace_muted"));
        if (IsSelected())
            r->FillEllipse({x + 4, y + 4, x + 12, y + 12}, Color(L"workspace_accent"));
    }
};
class HeartButton : public Button
{
  public:
    void SetText(const std::wstring &text) override
    {
        if (text == L"收藏课程" || text == L"取消收藏")
            active_ = (text == L"取消收藏");
        Button::SetText(text);
    }
    void Activate() override
    {
        if (!IsEnabled())
            return;
        active_ = !active_;
        beat_.Play(Duration(620), MotionEasing::Linear, [this](double t) {
            const double wave = std::sin(t * pi * 2);
            pulse_ = wave * wave * (1 - t);
            Invalidate();
        });
        Button::Activate();
    }
    void PaintText(IRenderContext *r) override
    {
        auto rc = GetPos();
        const int cx = rc.left + 19, cy = (rc.top + rc.bottom) / 2, n = 7 + static_cast<int>(5 * pulse_);
        auto path = GlobalManager::CreatePath();
        path->AddBezier(cx, cy + n, cx - 2 * n, cy - n / 4, cx - n, cy - 2 * n, cx, cy - n / 2);
        path->AddBezier(cx, cy - n / 2, cx + n, cy - 2 * n, cx + 2 * n, cy - n / 4, cx, cy + n);
        path->CloseFigure();
        r->FillPath(path.get(),
                    GlobalManager::CreateBrush(Color(active_ ? L"studio_alert" : L"workspace_muted")).get());
        rc.left += 35;
        Text(r, rc, GetText(), L"workspace_ink", L"system_14", DT_LEFT | DT_VCENTER);
    }

  private:
    MotionTimeline beat_;
    double pulse_ = 0;
    bool active_ = false;
};

class ConnectionButton : public Button
{
  public:
    void Activate() override
    {
        if (!IsEnabled())
            return;
        motion_.Cancel();
        if (state_ == 0)
        {
            state_ = 1;
            motion_.Play(
                Duration(3000), MotionEasing::Linear,
                [this](double t) {
                    pulse_ = (1 - std::cos(t * 6 * pi)) / 2;
                    Invalidate();
                },
                [this]() {
                    state_ = 2;
                    Invalidate();
                });
        }
        else
        {
            state_ = 0;
            Invalidate();
        }
        Button::Activate();
    }
    void PaintText(IRenderContext *r) override
    {
        auto rc = GetPos();
        int x = rc.left + 20, y = (rc.top + rc.bottom) / 2;
        const int radius = state_ == 1 ? 5 + static_cast<int>(5 * pulse_) : 6;
        if (state_ == 1)
            r->FillEllipse({x - radius, y - radius, x + radius, y + radius}, Color(L"workspace_mint"));
        r->FillEllipse({x - 4, y - 4, x + 4, y + 4}, Color(state_ == 2   ? L"studio_success"
                                                           : state_ == 1 ? L"workspace_accent"
                                                                         : L"workspace_muted"));
        rc.left += 35;
        Text(r, rc,
             state_ == 2   ? L"已连接"
             : state_ == 1 ? L"正在连接…"
                           : L"连接",
             L"workspace_ink", L"system_14", DT_LEFT | DT_VCENTER);
    }

  private:
    int state_ = 0;
    double pulse_ = 0;
    MotionTimeline motion_;
};
class QuoteButton : public Button
{
  public:
    void Activate() override
    {
        if (!IsEnabled())
            return;
        static const double quotes[] = {103.45, 99.68, 105.12, 101.25};
        const double start = value_, goal = quotes[next_++ % _countof(quotes)];
        rising_ = goal >= start;
        motion_.Play(Duration(680), MotionEasing::EaseOut, [this, start, goal](double t) {
            value_ = start + (goal - start) * t;
            Invalidate();
        });
        Button::Activate();
    }
    void PaintText(IRenderContext *r) override
    {
        Text(r, GetPos(), nbase::StringPrintf(L"%.2f", value_),
             motion_.IsPlaying() ? (rising_ ? L"studio_success" : L"studio_alert") : L"workspace_ink",
             L"system_bold_20");
    }

  private:
    unsigned next_ = 0;
    double value_ = 101.25;
    bool rising_ = false;
    MotionTimeline motion_;
};
} // namespace

UINT VolumeDial::GetControlFlags() const
{
    return UIFLAG_TABSTOP;
}
void VolumeDial::SetValue(int value)
{
    value = Bound(value, 0, 100);
    if (value == value_)
        return;
    value_ = value;
    Invalidate();
    if (changed)
        changed(value);
}
void VolumeDial::HandleMessage(ui::EventArgs &e)
{
    if (!IsEnabled())
        return;
    if (e.Type == ui::kEventKeyDown)
    {
        if (e.wParam == VK_LEFT || e.wParam == VK_DOWN)
        {
            SetValue(value_ - 1);
            return;
        }
        if (e.wParam == VK_RIGHT || e.wParam == VK_UP)
        {
            SetValue(value_ + 1);
            return;
        }
        if (e.wParam == VK_HOME || e.wParam == VK_END)
        {
            SetValue(e.wParam == VK_HOME ? 0 : 100);
            return;
        }
    }
    const bool down = e.Type == ui::kEventMouseButtonDown || e.Type == ui::kEventPointDown;
    const bool up = e.Type == ui::kEventMouseButtonUp || e.Type == ui::kEventPointUp;
    const bool move = e.Type == ui::kEventMouseMove || e.Type == ui::kEventPointMove;
    if (down || (IsMouseFocused() && (up || move)))
    {
        if (down)
        {
            SetFocus();
            SetMouseFocused(true);
        }
        auto rc = GetPos();
        ui::CPoint pt = e.ptMouse;
        pt.Offset(GetScrollOffset());
        double angle = std::atan2(pt.y - (rc.top + rc.bottom) / 2., pt.x - (rc.left + rc.right) / 2.) * 180 / pi;
        double turn = std::fmod(angle - 135.0 + 360.0, 360.0);
        if (turn > 270.0)
            turn = turn < 315.0 ? 270.0 : 0.0;
        SetValue(static_cast<int>(std::lround(turn * 100.0 / 270.0)));
        if (up)
            SetMouseFocused(false);
        return;
    }
    Control::HandleMessage(e);
}
void VolumeDial::Paint(ui::IRenderContext *r, const ui::UiRect &)
{
    auto rc = GetPos();
    int size = (std::min)(rc.GetWidth(), rc.GetHeight()) - 14;
    if (size <= 4)
        return;
    int x = (rc.left + rc.right - size) / 2, y = (rc.top + rc.bottom - size) / 2;
    auto arc = [&](double sweep, const wchar_t *color) {
        if (sweep <= 0)
            return;
        auto path = ui::GlobalManager::CreatePath();
        path->AddArc(x, y, size, size, 135, static_cast<float>(sweep));
        auto pen = ui::GlobalManager::CreatePen(Color(color), 6);
        pen->SetStartCap(ui::IPen::LineCapRound);
        pen->SetEndCap(ui::IPen::LineCapRound);
        r->DrawPath(path.get(), pen.get());
    };
    arc(270, L"workspace_line");
    arc(value_ * 2.7, L"workspace_accent");
    Text(r, rc, std::to_wstring(value_) + L"%", L"workspace_ink");
    if (IsFocused())
        r->DrawRoundRect(rc, {6, 6}, 1, Color(L"workspace_accent"));
}

void ValidationBubble::Show(ui::Control *editor, const std::wstring &message)
{
    Dismiss();
    editor_ = editor;
    message_ = message;
    SetMouseEnabled(false);
    SetVisible_(true);
    shake_.Play(Duration(380), ui::MotionEasing::Linear, [this](double t) {
        editor_->SetRenderOffsetX(static_cast<int>(std::lround(7 * std::sin(t * 6 * pi) * (1 - t))));
    });
    Invalidate();
}
void ValidationBubble::Dismiss()
{
    shake_.Cancel();
    if (editor_)
        editor_->SetRenderOffsetX(0);
    editor_ = nullptr;
    SetVisible_(false);
}
void ValidationBubble::Paint(ui::IRenderContext *r, const ui::UiRect &)
{
    if (!editor_)
        return;
    auto bounds = GetPos(), anchor = editor_->GetPos();
    const int width = (std::min)(bounds.GetWidth() - 8,
                                 r->MeasureText(Caption(message_), L"system_14", DT_SINGLELINE).GetWidth() + 28);
    if (width < 1)
        return;
    int x = Bound(anchor.left, bounds.left + 4, bounds.right - width - 4);
    bool below = anchor.top - bounds.top < 47;
    int y = below ? anchor.bottom + 8 : anchor.top - 43;
    ui::UiRect box(x, y, x + width, y + 35);
    Round(r, box, 7, L"preset_error_bg");
    int tip = Bound(anchor.left + 22, x + 10, x + width - 10), base = below ? box.top : box.bottom;
    ui::CPoint points[] = {{tip - 7, base}, {tip, base + (below ? -8 : 8)}, {tip + 7, base}};
    Polygon(r, points, 3, L"preset_error_bg");
    Text(r, box, message_, L"preset_error_ink", L"system_14");
}

void CourseSkeleton::Load(std::function<void()> ready)
{
    SetVisible_(true);
    sweep_.Play(
        Duration(1250), ui::MotionEasing::Linear,
        [this](double t) {
            progress_ = t;
            Invalidate();
        },
        [this, ready]() {
            SetVisible_(false);
            if (ready)
                ready();
        });
}
void CourseSkeleton::Paint(ui::IRenderContext *r, const ui::UiRect &)
{
    auto rc = GetPos();
    r->DrawColor(rc, Color(L"workspace_panel"));
    int cols = (std::max)(1, rc.GetWidth() / 210), w = rc.GetWidth() / cols;
    for (int y = rc.top; y + 65 < rc.bottom; y += 92)
        for (int i = 0; i < cols; ++i)
        {
            int x = rc.left + i * w;
            ui::UiRect card(x + 4, y + 4, x + w - 6, (std::min)(y + 84, static_cast<int>(rc.bottom)));
            Round(r, card, 8, L"studio_surface");
            for (int row = 0; row < 2; ++row)
            {
                ui::UiRect line(x + 17, y + 23 + row * 22, x + (row ? w / 2 : w * 3 / 4), y + 32 + row * 22);
                Round(r, line, 4, L"workspace_line");
                int shine = x - 35 + static_cast<int>(std::fmod(progress_ * 2, 1.) * (w + 35));
                ui::UiRect lit((std::max)(static_cast<int>(line.left), shine), line.top,
                               (std::min)(static_cast<int>(line.right), shine + 32), line.bottom);
                Round(r, lit, 4, L"workspace_tint");
            }
        }
}

void BindFilterFold(ui::Window *window, const wchar_t *toggle, const wchar_t *name, int height,
                    ui::MotionTimeline &motion)
{
    auto *panel = window->FindControl(name);
    auto *button = static_cast<ui::Button *>(window->FindControl(toggle));
    button->AttachClick(
        [panel, button, height, &motion, open = panel->GetFixedHeight() > 0](ui::EventArgs *) mutable {
            open = !open;
            const int from = panel->GetFixedHeight(), to = open ? height : 0;
            button->SetText(open ? L"收起筛选" : L"展开筛选");
            motion.Play(Duration(260), ui::MotionEasing::EaseInOut, [panel, from, to](double t) {
                panel->SetFixedHeight(static_cast<int>(std::lround(from + (to - from) * t)), false);
            });
            return true;
        });
}

void GuideLayer::Start(std::vector<Step> steps)
{
    if (steps.empty())
        return;
    steps_ = std::move(steps);
    current_ = 0;
    previous_focus_ = GetWindow()->GetFocus();
    if (previous_focus_)
        previous_life_ = previous_focus_->GetWeakFlag();
    SetVisible_(true);
    SetFocus();
    Invalidate();
}
void GuideLayer::Finish()
{
    SetVisible_(false);
    steps_.clear();
    if (previous_focus_ && !previous_life_.expired())
        previous_focus_->SetFocus();
    previous_focus_ = nullptr;
}
void GuideLayer::Advance()
{
    if (++current_ >= steps_.size())
        Finish();
    else
        Invalidate();
}
void GuideLayer::HandleMessage(ui::EventArgs &e)
{
    if (e.Type == ui::kEventKeyDown)
    {
        if (e.wParam == VK_ESCAPE)
        {
            Finish();
            return;
        }
        if (e.wParam == VK_RETURN || e.wParam == VK_SPACE)
        {
            Advance();
            return;
        }
    }
    if (e.Type == ui::kEventMouseButtonUp || e.Type == ui::kEventPointUp)
    {
        if (skip_.IsPointIn(e.ptMouse))
            Finish();
        else if (next_.IsPointIn(e.ptMouse))
            Advance();
        return;
    }
    Button::HandleMessage(e);
}
void GuideLayer::Paint(ui::IRenderContext *r, const ui::UiRect &)
{
    if (current_ >= steps_.size())
        return;
    auto bounds = GetPos(), hole = steps_[current_].first->GetPos();
    hole.Inflate({4, 4, 4, 4});
    auto mask = ui::GlobalManager::CreatePath();
    mask->SetFillMode(ui::IPath::FillModeAlternate);
    mask->AddRect(bounds);
    mask->AddRect(hole);
    r->FillPath(mask.get(), ui::GlobalManager::CreateBrush(0xAD152337).get());
    r->DrawRoundRect(hole, {4, 4}, 2, Color(L"workspace_accent"));
    int w = (std::min)(294, bounds.GetWidth() - 16), x = Bound(hole.left, bounds.left + 8, bounds.right - w - 8);
    int y = hole.bottom + 112 < bounds.bottom ? hole.bottom + 10 : hole.top - 106;
    y = Bound(y, bounds.top + 6, bounds.bottom - 98);
    ui::UiRect card(x, y, x + w, y + 96);
    Round(r, card, 10, L"studio_surface");
    Text(r, {x + 14, y + 8, x + w - 12, y + 43},
         std::to_wstring(current_ + 1) + L"/" + std::to_wstring(steps_.size()) + L"   " +
             Caption(steps_[current_].second),
         L"workspace_ink", L"system_bold_14", DT_LEFT | DT_VCENTER);
    skip_ = {x + 12, y + 49, x + 85, y + 82};
    next_ = {x + w - 111, y + 49, x + w - 12, y + 82};
    Text(r, skip_, L"跳过", L"workspace_muted");
    Round(r, next_, 6, L"studio_primary");
    Text(r, next_, current_ + 1 < steps_.size() ? L"下一步" : L"完成", L"studio_onaccent");
}

int ChartTools::Hit(ui::CPoint pt) const
{
    auto rc = GetPos();
    int y = (rc.top + rc.bottom) / 2;
    int dx = rc.right - pt.x, dy = pt.y - y;
    if (dx >= 0 && dx <= 22 && dx * dx + dy * dy <= 22 * 22)
        return 0;
    if (open_ && dx >= 22 && dx < 136 && std::abs(dy) < 18)
    {
        int cornerX = dx - Bound(dx, 29, 129), cornerY = dy - Bound(dy, -11, 11);
        if (cornerX * cornerX + cornerY * cornerY <= 49)
            return 1 + (135 - dx) / 38;
    }
    return -1;
}
ui::Control *ChartTools::FindControl(ui::FINDCONTROLPROC proc, LPVOID data, UINT flags, ui::CPoint scroll)
{
    if ((flags & UIFIND_HITTEST) && Hit(*static_cast<ui::CPoint *>(data)) < 0)
        return nullptr;
    return Control::FindControl(proc, data, flags, scroll);
}
void ChartTools::HandleMessage(ui::EventArgs &e)
{
    if (e.Type == ui::kEventMouseButtonUp || e.Type == ui::kEventPointUp)
    {
        int hit = Hit(e.ptMouse);
        if (hit == 0)
        {
            open_ = !open_;
            Invalidate();
        }
        else if (hit > 0 && action)
            action(hit);
        return;
    }
    Control::HandleMessage(e);
}
void ChartTools::Paint(ui::IRenderContext *r, const ui::UiRect &)
{
    auto rc = GetPos();
    int y = (rc.top + rc.bottom) / 2, x = rc.right;
    auto handle = ui::GlobalManager::CreatePath();
    handle->AddPie(x - 22, y - 22, 44, 44, 90, 180);
    r->FillPath(handle.get(), ui::GlobalManager::CreateBrush(Color(L"studio_primary")).get());
    Text(r, {x - 19, y - 18, x - 1, y + 18}, open_ ? L"›" : L"‹", L"studio_onaccent", L"system_bold_18");
    if (!open_)
        return;
    Round(r, {x - 136, y - 18, x - 22, y + 18}, 7, L"workspace_tint");
    const wchar_t *tools[] = {L"+", L"−", L"↺"};
    for (int i = 0; i < 3; ++i)
        Text(r, {x - 136 + i * 38, y - 18, x - 98 + i * 38, y + 18}, tools[i], L"workspace_accent",
             L"system_bold_18");
}
ui::Control *CreateStudioControl(const std::wstring &type)
{
    if (type == L"StudioCheckBox")
        return new StudioCheckBox;
    if (type == L"StudioOption")
        return new StudioOption;
    if (type == L"HeartButton")
        return new HeartButton;
    if (type == L"ConnectionButton")
        return new ConnectionButton;
    if (type == L"QuoteButton")
        return new QuoteButton;
    if (type == L"VolumeDial")
        return new VolumeDial;
    if (type == L"ValidationBubble")
        return new ValidationBubble;
    if (type == L"CourseSkeleton")
        return new CourseSkeleton;
    if (type == L"GuideLayer")
        return new GuideLayer;
    if (type == L"ChartTools")
        return new ChartTools;
    return nim_comp::CreateAdvancedControl(type);
}
} // namespace gallery
