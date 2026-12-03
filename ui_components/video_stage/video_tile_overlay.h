#pragma once

#include "duilib/UIlib.h"
#include "video_types.h"
#include <functional>
#include <string>
#include <vector>

namespace nim_video {

// Self-contained Duilib popup menu window (zero dependency on ui_components.lib).
// Auto-clamps to monitor work area and dismisses on click, focus loss, or Esc.
class VideoContextMenuWnd : public ui::WindowImplBase {
public:
    VideoContextMenuWnd() = default;
    ~VideoContextMenuWnd() override = default;

    static void Popup(HWND owner_hwnd, POINT screen_pt, std::vector<VideoMenuItem> items);

    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return L""; }
    std::wstring GetWindowClassName() const override { return L"NimVideoContextMenuWnd"; }

    LRESULT OnKillFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) override;
    LRESULT OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) override;
    LRESULT HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override;

private:
    void BuildMenuDialog();
    void ShowAt(HWND owner_hwnd, POINT screen_pt, std::vector<VideoMenuItem> items);
    std::vector<VideoMenuItem> items_;
    POINT anchor_pt_ = {0, 0};
    bool closing_ = false;
};

// Lightweight transparent Duilib overlay sitting directly over one participant tile
// in VideoStageBox. Drawn by Duilib's PaintChild() after the single composite video blit,
// so buttons, labels, borders, hover toolbars, and context menus work natively with
// zero Win32 airspace occlusion.
class VideoTileOverlay : public ui::Box {
public:
    using ActionCallback = std::function<void(const std::string& user_id, VideoTileAction action)>;
    using ClickCallback = std::function<void(const std::string& user_id)>;
    using ContextMenuCallback = std::function<void(const std::string& user_id, POINT screen_pt)>;
    using HoverCallback = std::function<void(const std::string& user_id, bool hovered)>;
    using CustomBinder = std::function<void(VideoTileOverlay* overlay, const VideoParticipantInfo& info)>;

    VideoTileOverlay();
    ~VideoTileOverlay() override = default;

    // Initializes child controls from an optional XML template (relative to theme root),
    // or falls back to the built-in dark glass meeting tile overlay if template_xml is empty.
    void BuildOverlayUi(const std::wstring& template_xml);

    // Rebinds this pooled overlay to a participant and refreshes its visual state.
    void BindParticipant(const VideoParticipantInfo& info,
                         bool selected,
                         bool has_video_frame,
                         VideoPixelFormat active_format,
                         const CustomBinder& custom_binder);

    const std::string& UserId() const { return user_id_; }
    bool IsHovered() const { return hovered_; }

    void SetActionCallback(ActionCallback cb) { on_action_ = std::move(cb); }
    void SetClickCallback(ClickCallback cb) { on_click_ = std::move(cb); }
    void SetDoubleClickCallback(ClickCallback cb) { on_double_click_ = std::move(cb); }
    void SetContextMenuCallback(ContextMenuCallback cb) { on_context_menu_ = std::move(cb); }
    void SetHoverCallback(HoverCallback cb) { on_hover_ = std::move(cb); }

    // Programmatic hit-test helpers (also used by automated UI verification).
    ui::Button* GetMuteButton() const { return btn_mute_; }
    ui::Button* GetPinButton() const { return btn_pin_; }
    ui::Button* GetMoreButton() const { return btn_more_; }

    void HandleMessage(ui::EventArgs& event) override;
    void HandleMessageTemplate(ui::EventArgs& msg) override;

private:
    void BuildDefaultUi();
    void WireStandardSubControls();
    void UpdateVisualState();
    void UpdateHoverBarVisibility();
    POINT ClientToScreenPoint(POINT client_pt) const;

    std::string user_id_;
    VideoParticipantInfo info_{};
    bool selected_ = false;
    bool has_video_frame_ = false;
    VideoPixelFormat active_format_ = VideoPixelFormat::Unknown;
    bool hovered_ = false;
    bool ui_built_ = false;

    // Optional named sub-controls (present in both built-in UI and compatible custom XML).
    ui::Box* avatar_box_ = nullptr;
    ui::Label* avatar_initials_ = nullptr;
    ui::Label* avatar_hint_ = nullptr;
    ui::Label* badge_top_left_ = nullptr;
    ui::Box* hover_bar_ = nullptr;
    ui::Button* btn_mute_ = nullptr;
    ui::Button* btn_pin_ = nullptr;
    ui::Button* btn_more_ = nullptr;
    ui::Label* label_mic_dot_ = nullptr;
    ui::Label* label_name_ = nullptr;
    ui::Control* audio_bar_fill_ = nullptr;

    ActionCallback on_action_;
    ClickCallback on_click_;
    ClickCallback on_double_click_;
    ContextMenuCallback on_context_menu_;
    HoverCallback on_hover_;
};

}  // namespace nim_video
