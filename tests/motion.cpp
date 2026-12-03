#include "ui_components/motion/motion.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "Motion: %s\n", message); std::exit(1); }
}

void PumpUntil(const std::function<bool()>& done)
{
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, WM_USER, 0xffff, PM_REMOVE))
            ::DispatchMessage(&msg);
        ::Sleep(2);
    }
    Check(done(), "UI timer deadline");
}

void CheckTimeline()
{
    using ui::MotionEasing;
    ui::MotionTimeline timeline;
    int completions = 0;
    std::vector<double> frames;
    timeline.Play(40, MotionEasing::EaseInOut, [&](double value) { frames.push_back(value); },
        [&] { ++completions; });
    Check(timeline.IsPlaying() && frames == std::vector<double>{0}, "immediate first frame");
    PumpUntil([&] { return !timeline.IsPlaying(); });
    Check(completions == 1 && frames.back() == 1 && std::is_sorted(frames.begin(), frames.end()),
        "eased frames reach their endpoint once");

    timeline.Play(10, MotionEasing::Linear, [&](double value) {
        if (value == 1) timeline.Play(0, MotionEasing::EaseIn, [&](double v) {
            Check(v == 1, "instant frame");
        }, [&] { ++completions; });
    }, [&] { Check(false, "superseded run completed"); });
    PumpUntil([&] { return !timeline.IsPlaying(); });
    Check(completions == 2, "replay from a frame supersedes its predecessor");
    timeline.Play(20, MotionEasing::Linear, [&](double) { timeline.Cancel(); },
        [&] { Check(false, "cancelled initial frame completed"); });
    Check(!timeline.IsPlaying(), "cancellation from initial frame");

    auto owned = std::make_unique<ui::MotionTimeline>();
    owned->Play(10, MotionEasing::Linear, [&](double value) { if (value) owned.reset(); },
        [&] { Check(false, "destroyed run completed"); });
    PumpUntil([&] { return !owned; });
    owned = std::make_unique<ui::MotionTimeline>();
    owned->Play(10, MotionEasing::EaseOut, [](double) {}, [&] {
        owned->Play(0, MotionEasing::EaseInOut, [](double) {}, [&] { owned.reset(); });
    });
    PumpUntil([&] { return !owned; });
}

class MotionWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimMotionTests"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="240,150" shadowattached="false"><VBox>
            <Control height="12"/>
            <MotionBox name="motion" height="60" effect="fade-slide" duration="1000" offsetx="40"
                offsety="0" easing="linear" respectsystemanimations="false" autoplay="true">
                <Box width="100" bkcolor="black"><Button name="action" width="60" height="50"
                    normalcolor="black"/></Box>
            </MotionBox>
            <Button name="next" height="16"><Event type="click" receiver="motion"
                applyattribute="motionaction=&quot;play&quot;"/></Button>
            <AttentionButton name="reminder" attention="true" width="80" height="26" margin="12,8,0,0" normalcolor="black"/>
        </VBox></Window>)";
    }
};

void CheckButtonReminder(MotionWindow& host, const ui::UiRect& windowRect)
{
    auto* button = dynamic_cast<ui::AttentionButton*>(host.FindControl(L"reminder"));
    Check(button && !dynamic_cast<ui::AttentionButton*>(host.FindControl(L"next")),
          "XML creates separate attention and ordinary button types");
    const auto face = button->GetPos();
    const ui::CPoint outside((face.left + face.right) / 2, face.top - 2);
    ui::RenderContext_GdiPlus render;
    render.Resize(windowRect.GetWidth(), windowRect.GetHeight());
    const auto haloVisible = [&] {
        render.DrawColor(windowRect, 0xffffffff);
        button->AlphaPaint(&render, windowRect);
        return ::GetPixel(render.GetDC(), outside.x, outside.y) != RGB(255, 255, 255);
    };
    PumpUntil(haloVisible);
    button->SetAttention(true);
    Check(haloVisible(), "repeating a request preserves the current halo");
    Check(button->GetPos().Equal(face) && host.FindControl(outside) != button,
          "button glow leaves layout and hit testing unchanged");
    const auto clicks = std::make_shared<int>(0);
    button->AttachClick([clicks](ui::EventArgs*) { ++*clicks; return true; });
    ui::EventArgs key;
    key.Type = ui::kEventKeyDown;
    key.chKey = VK_RETURN;
    button->HandleMessage(key);
    Check(*clicks == 1 && !haloVisible(), "Enter removes the halo and delivers one click");
    button->SetAttention(true);
    PumpUntil(haloVisible);
    button->SetEnabled(false);
    button->SetEnabled(true);
    Check(!haloVisible(), "disabling the button dismisses its second reminder");
    button->SetAttention(true);
    PumpUntil(haloVisible);
    button->SetInternVisible(false);
    button->SetInternVisible(true);
    Check(!haloVisible(), "a hidden reminder does not reappear with its parent");
    button->SetVisible_(false);
    button->SetAttention(true);
    Check(!haloVisible(), "a request can wait for the first visible paint");
    button->SetVisible_(true);
    PumpUntil(haloVisible);
    button->SetAttention(false);
    Check(!haloVisible(), "explicitly cancelling the reminder clears the halo");
}

void CheckBox()
{
    auto host = new MotionWindow;
    HWND hwnd = host->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create test window");
    auto box = dynamic_cast<ui::MotionBox*>(host->FindControl(L"motion"));
    auto child = host->FindControl(L"action");
    auto next = dynamic_cast<ui::Button*>(host->FindControl(L"next"));
    Check(box && child && next, "XML factory and regular child lookup");
    const ui::UiRect windowRect(0, 0, 240, 150);
    host->GetRoot()->SetPos(windowRect);
    Check(box->IsPlaying() && box->GetEffect() == ui::MotionEffect::FadeSlide &&
        box->GetEasing() == ui::MotionEasing::Linear && box->GetDuration() == 1000, "XML and autoplay");
    box->Stop();
    const ui::UiRect rest = child->GetPos();
    const int nextAtRest = next->GetPos().top;
    int done = 0;
    box->SetCompleteCallback([&] { ++done; });
    next->Activate();
    Check(box->GetProgress() == 0 && child->GetPos().left > rest.left &&
        host->FindControl(ui::CPoint(child->GetPos().left + 3, rest.top + 3)) != child,
        "transparent starting position is not clickable");
    PumpUntil([&] { return box->GetProgress() >= 0.12; });
    const double progress = box->GetProgress();
    const ui::UiRect moved = child->GetPos();
    Check(progress < 1 && moved.left > rest.left && next->GetPos().top == nextAtRest &&
        host->FindControl(ui::CPoint(moved.left + 3, moved.top + 3)) == child &&
        host->FindControl(ui::CPoint(rest.left + 1, rest.top + 3)) != child,
        "moving child hit target follows painted position while siblings retain layout");
    ui::RenderContext_GdiPlus render;
    render.Resize(240, 150);
    render.DrawColor(windowRect, 0xffffffff);
    box->AlphaPaint(&render, windowRect);
    const COLORREF pixel = ::GetPixel(render.GetDC(), moved.left + 3, moved.top + 3);
    const int expected = static_cast<int>(std::lround(255 * (1 - progress)));
    Check(std::abs(GetRValue(pixel) - expected) <= 4, "overlapping child backgrounds have one group opacity");

    box->SetAttribute(L"motionaction", L"stop");
    Check(!box->IsPlaying() && done == 0 && child->GetPos().Equal(rest), "stop restores fixed geometry");
    box->SetDuration(45);
    box->SetAttribute(L"motionaction", L"hide");
    Check(box->IsPlaying() && box->IsVisible(), "exit keeps layout while playing");
    PumpUntil([&] { return !box->IsPlaying(); });
    host->GetRoot()->SetPos(windowRect);
    Check(done == 1 && !box->IsVisible() && box->GetProgress() == 0 && next->GetPos().top < nextAtRest,
        "exit hides only on completion and releases layout");
    box->SetVisible(true);
    host->GetRoot()->SetPos(windowRect);
    Check(box->IsVisible() && box->GetProgress() == 1 && child->GetPos().Equal(rest),
        "regular show restores content after exit");
    box->PlayOut();
    box->SetMotionEnabled(false);
    Check(done == 2 && !box->IsVisible() && !box->IsPlaying(), "switching motion off finishes an exit");
    box->Play();
    Check(done == 3 && box->GetProgress() == 1 && box->IsVisible(), "instant entry re-shows content");
    box->SetMotionEnabled(true);
    box->Play();
    box->SetInternVisible(false);
    Check(!box->IsPlaying() && done == 3 && box->GetProgress() == 1, "parent hide cancels active run");
    box->SetInternVisible(true);
    CheckButtonReminder(*host, windowRect);
    box->SetDuration(20);
    box->Play();
    ::DestroyWindow(hwnd);
    ui::MotionTimeline wait;
    wait.Play(60, ui::MotionEasing::Linear, [](double) {});
    PumpUntil([&] { return !wait.IsPlaying(); });
    Check(done == 3, "destroying the host cancels delayed completion");
}

} // namespace

void RunMotionTests()
{
    CheckTimeline();
    CheckBox();
    std::puts("PASS: UI motion timeline, reentrant playback, group fade, moving hit targets, exit and lifetime");
}
