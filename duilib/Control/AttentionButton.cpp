#include "StdAfx.h"
#include <cmath>

namespace ui {
namespace {

constexpr int kBeatMs = 600;
constexpr int kIntervalMs = 2600;
constexpr int kDurationMs = 2 * kIntervalMs + kBeatMs;

double Pulse(double time, double start, double peak, double end)
{
    const double t = time < peak ? (time - start) / (peak - start) : (end - time) / (end - peak);
    return t <= 0 ? 0 : t * t * (3 - 2 * t);
}

int HaloWidth()
{
    int width = 5;
    return DpiManager::GetInstance()->ScaleInt(width);
}

UiRect Expanded(UiRect rect, int x, int y)
{
    rect.Inflate({x, y, x, y});
    return rect;
}

void AddRoundRect(IPath& path, const UiRect& rect, CSize corner)
{
    const int w = (std::min)(static_cast<int>(corner.cx), rect.GetWidth());
    const int h = (std::min)(static_cast<int>(corner.cy), rect.GetHeight());
    path.StartFigure();
    if (w <= 0 || h <= 0) {
        path.AddRect(rect);
    } else {
        path.AddArc(rect.left, rect.top, w, h, 180, 90);
        path.AddArc(rect.right - w, rect.top, w, h, 270, 90);
        path.AddArc(rect.right - w, rect.bottom - h, w, h, 0, 90);
        path.AddArc(rect.left, rect.bottom - h, w, h, 90, 90);
    }
    path.CloseFigure();
}

// A band leaves the existing button face, icons and label entirely in their normal paint pass.
void PaintBand(IRenderContext* render, const UiRect& face, CSize corner, int x, int y, DWORD color, double opacity)
{
    if ((x <= 0 && y <= 0) || opacity <= 0) return;
    const auto alpha = static_cast<DWORD>(std::lround((color >> 24) * opacity));
    if (alpha == 0) return;
    auto path = GlobalManager::CreatePath();
    path->SetFillMode(IPath::FillModeAlternate);
    CSize outerCorner = corner;
    if (corner.cx > 0 && corner.cy > 0) {
        outerCorner.cx += 2 * x;
        outerCorner.cy += 2 * y;
    }
    AddRoundRect(*path, Expanded(face, x, y), outerCorner);
    AddRoundRect(*path, face, corner);
    render->FillPath(path.get(), GlobalManager::CreateBrush((color & 0x00ffffff) | (alpha << 24)).get());
}

} // namespace

AttentionButton::AttentionButton(const AttentionButton& other)
    : Button(other), reminder_(other.reminder_ == ReminderState::Idle ? ReminderState::Idle : ReminderState::Pending)
{
}

void AttentionButton::SetAttention(bool requested)
{
    if (requested) {
        if (reminder_ != ReminderState::Idle) return;
        reminder_ = ReminderState::Pending;
        Invalidate();
    } else if (reminder_ != ReminderState::Idle) {
        InvalidateHalo();
        timeline_.Cancel();
        reminder_ = ReminderState::Idle;
        strength_ = 0;
    }
}

void AttentionButton::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"attention") SetAttention(value == L"true");
    else Button::SetAttribute(name, value);
}

void AttentionButton::Activate()
{
    if (!IsActivatable()) return;
    SetAttention(false);
    Button::Activate();
}

void AttentionButton::AlphaPaint(IRenderContext* render, const UiRect& paint)
{
    if (reminder_ == ReminderState::Pending || strength_ > 0) PaintHalo(render, paint);
    Button::AlphaPaint(render, paint);
}

void AttentionButton::SetPos(UiRect rect)
{
    InvalidateHalo(&rect);
    Button::SetPos(rect);
}

void AttentionButton::SetVisible_(bool visible)
{
    if (!visible && reminder_ == ReminderState::Started) SetAttention(false);
    Button::SetVisible_(visible);
}

void AttentionButton::SetInternVisible(bool visible)
{
    if (!visible && reminder_ == ReminderState::Started) SetAttention(false);
    Button::SetInternVisible(visible);
}

void AttentionButton::SetEnabled(bool enabled)
{
    if (!enabled && reminder_ == ReminderState::Started) SetAttention(false);
    Button::SetEnabled(enabled);
}

void AttentionButton::SetWindow(Window* window, Box* parent, bool init)
{
    if (GetWindow() && GetWindow() != window) SetAttention(false);
    Button::SetWindow(window, parent, init);
}

void AttentionButton::SetWindow(Window* window)
{
    if (GetWindow() && GetWindow() != window) SetAttention(false);
    Button::SetWindow(window);
}

void AttentionButton::InvalidateHalo(const UiRect* nextPosition) const
{
    if (reminder_ != ReminderState::Started) return;
    Window* window = GetWindow();
    if (!window || !window->GetHWND()) return;
    UiRect dirty = GetPos();
    if (nextPosition) {
        if (!strength_ || dirty.Equal(*nextPosition)) return;
        dirty.Union(*nextPosition);
    }
    const CPoint scroll = GetScrollOffset();
    dirty.Offset(-scroll.x, -scroll.y);
    const int pad = HaloWidth() + 1;
    window->Invalidate(Expanded(dirty, pad, pad));
}

void AttentionButton::PaintHalo(IRenderContext* render, const UiRect& paint)
{
    if (!IsEnabled() || !IsVisible() || !GetAlpha() || !GetWindow()) return;
    const UiRect face = GetPos();
    if (face.IsRectEmpty()) return;
    const int halo = HaloWidth();
    const UiRect bounds = Expanded(face, halo + 1, halo + 1);
    UiRect dirty;
    if (!::IntersectRect(&dirty, &paint, &bounds)) return;

    if (reminder_ == ReminderState::Pending) {
        reminder_ = ReminderState::Started;
        GlobalManager::AddDefaultTextColor(L"button_attention", 0xff467cdd);
        reduced_ = !MotionTimeline::SystemAllowsAnimation();
        if (reduced_) {
            strength_ = 0.65;
            InvalidateHalo();
        } else {
            timeline_.Play(kDurationMs, MotionEasing::Linear, [this](double t) {
                const double ms = std::fmod(t * kDurationMs, kIntervalMs);
                const double next = ms < 208 ? Pulse(ms, 0, 104, 208) : 0.56 * Pulse(ms, 208, 364, kBeatMs);
                if (strength_ != next) {
                    strength_ = next;
                    InvalidateHalo();
                }
            });
        }
    }
    if (strength_ == 0) return;
    AutoClip clip(render, dirty);
    const auto corner = GetBorderRound();
    const double alpha = GetAlpha() / 255.0;
    const int spread = static_cast<int>(std::lround(halo * strength_));
    PaintBand(render, face, corner, spread, spread, GlobalManager::GetTextColor(L"button_attention"),
              (reduced_ ? 0.44 : 0.34 * strength_) * alpha);
    if (reduced_) return;

    auto fill = GetStateColor(GetState());
    if (fill.empty()) fill = GetStateColor(kControlStateNormal);
    if (fill.empty()) fill = GetBkColor();
    if (!fill.empty()) {
        const double amount = 0.0225 * strength_; // 4.5% total at the first peak.
        const int x = (std::min)(halo, static_cast<int>(std::lround(face.GetWidth() * amount)));
        const int y = (std::min)(halo, static_cast<int>(std::lround(face.GetHeight() * amount)));
        PaintBand(render, face, corner, x, y, GlobalManager::GetTextColor(fill), alpha);
    }
}
} // namespace ui
