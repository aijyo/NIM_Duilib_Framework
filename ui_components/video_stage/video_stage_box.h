#pragma once

#include "duilib/UIlib.h"
#include "video_frame_hub.h"
#include "video_layout.h"
#include "video_dcomp_presenter.h"
#include "video_presenter.h"
#include "video_shader_pipeline.h"
#include "video_tile_overlay.h"
#include "video_types.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nim_video {

// Multi-participant GPU/CPU video stage control for NIM_Duilib_Framework.
// Renders ALL visible participant video streams into ONE shared GPU texture (Mode A)
// or CPU fallback surface (Mode C), then lets Duilib's native PaintChild() render
// pooled transparent VideoTileOverlay controls (mute button, badges, hover toolbar,
// context menu, keyboard/mouse events) directly on top with zero airspace occlusion.
class VideoStageBox : public ui::Box, public ui::IUIMessageFilter {
public:
    using TileActionCallback = std::function<void(const std::string& user_id, VideoTileAction action)>;
    using TileClickCallback = std::function<void(const std::string& user_id)>;
    using TileContextMenuBuilder = std::function<void(const std::string& user_id,
                                                      POINT screen_pt,
                                                      std::vector<VideoMenuItem>& items,
                                                      bool& handled_externally)>;
    using BackendChangedCallback = std::function<void(VideoBackendType backend, const std::wstring& adapter_name)>;
    using StatsCallback = std::function<void(const VideoStageStats& stats)>;
    using VisibleUsersChangedCallback = std::function<void(const std::vector<std::string>& visible_user_ids)>;

    VideoStageBox();
    ~VideoStageBox() override;

    // -----------------------------------------------------------------------
    // Participant & Stream Management (UI Thread unless noted)
    // -----------------------------------------------------------------------
    void UpsertParticipant(const VideoParticipantInfo& info);
    bool RemoveParticipant(const std::string& user_id);
    void ClearParticipants();
    const VideoParticipantInfo* FindParticipant(const std::string& user_id) const;
    const std::vector<VideoParticipantInfo>& Participants() const { return participants_; }

    // Convenience mutators (UI thread).
    bool SetParticipantMuted(const std::string& user_id, bool muted);
    bool ToggleParticipantMuted(const std::string& user_id);
    bool SetParticipantVideoEnabled(const std::string& user_id, bool enabled);
    bool SetParticipantSpeaking(const std::string& user_id, bool speaking, float audio_level = 0.0f);
    bool SetParticipantPinned(const std::string& user_id, bool pinned);
    bool SetParticipantMirror(const std::string& user_id, bool mirror);
    bool SetParticipantScaleMode(const std::string& user_id, VideoScaleMode mode);
    bool SetParticipantRotation(const std::string& user_id, VideoRotation rotation);
    bool SetParticipantEnhancePreset(const std::string& user_id, VideoEnhancePreset preset,
                                     bool use_large_weights = false);

    // Thread-safe: push raw CPU video frame (I420/I420A/NV12/NV12A/NV21/BGRA32/RGBA32/PackedYuv)
    // OR D3D11Texture2D / DXGI Shared HANDLE from ANY decoder/capture thread.
    bool PushVideoFrame(const std::string& user_id, const VideoFrameView& frame);

    // Clears cached frame & format state for a single participant (UI thread),
    // e.g. when switching sources so the tile displays a clean waiting state until the new stream arrives.
    void ClearStreamFrame(const std::string& user_id, bool invalidate = true);

    // Returns the ordered list of user_ids currently placed on the visible page/layout.
    std::vector<std::string> GetVisibleUserIds() const;

    // Exposes the active D3D11 device (Mode A) so callers can create same-device textures
    // or verify shared handle compatibility. Returns nullptr in Mode C.
    ID3D11Device* GetD3D11Device() const;

    // -----------------------------------------------------------------------
    // Layout & Pagination
    // -----------------------------------------------------------------------
    void SetLayoutMode(VideoLayoutMode mode);
    VideoLayoutMode GetLayoutMode() const { return layout_config_.mode; }
    void SetLayoutEngine(std::unique_ptr<IVideoLayoutEngine> engine);
    void SetMaxTilesPerPage(int max_tiles);
    void SetPageIndex(int page_index);
    bool NextPage();
    bool PrevPage();
    int GetPageIndex() const { return layout_result_.page_index; }
    int GetPageCount() const { return layout_result_.page_count; }
    void SetTileGap(int gap);
    void SetTileCornerRadius(float radius);
    void SetStageBackgroundColor(DWORD argb);

    // -----------------------------------------------------------------------
    // Rendering Backend & Programmable Shader Pipeline
    // -----------------------------------------------------------------------
    void SetBackendPreference(VideoBackendPreference pref);
    VideoBackendPreference GetBackendPreference() const { return backend_pref_; }
    VideoBackendType GetActualBackend() const;

    void SetTargetFps(int fps);
    int GetTargetFps() const { return target_fps_; }

    // Directory containing AlgorithmsUI shaders (dcc_hlsl/compiled/*.cso, dcc_hlsl/hlsl/*.hlsl, weights/*.bin).
    void SetShaderAssetDirectory(const std::wstring& dir);

    // Attach custom per-stream GPU shader pipeline (runs on that user's texture before compositing).
    void SetStreamShaderPipeline(const std::string& user_id, std::shared_ptr<VideoShaderPipeline> pipeline);

    // Attach/preset post-composite GPU shader pipeline (runs on the whole composed stage texture).
    void SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline> pipeline);
    void SetPostEffectPreset(VideoPostEffectPreset preset);
    VideoPostEffectPreset GetPostEffectPreset() const { return post_effect_preset_; }

    // -----------------------------------------------------------------------
    // Overlay Customization & Interaction Callbacks
    // -----------------------------------------------------------------------
    void SetTileOverlayTemplate(const std::wstring& xml_path);
    void SetTileOverlayBinder(VideoTileOverlay::CustomBinder binder);
    void SetSelectedUser(const std::string& user_id);
    const std::string& SelectedUser() const { return selected_user_id_; }

    void AttachTileAction(TileActionCallback cb) { on_tile_action_ = std::move(cb); }
    void AttachTileClick(TileClickCallback cb) { on_tile_click_ = std::move(cb); }
    void AttachTileDoubleClick(TileClickCallback cb) { on_tile_double_click_ = std::move(cb); }
    void AttachTileContextMenu(TileContextMenuBuilder cb) { on_context_menu_ = std::move(cb); }
    void AttachBackendChanged(BackendChangedCallback cb) { on_backend_changed_ = std::move(cb); }
    void AttachStatsUpdated(StatsCallback cb) { on_stats_updated_ = std::move(cb); }
    void AttachVisibleUsersChanged(VisibleUsersChangedCallback cb) { on_visible_users_changed_ = std::move(cb); }

    // Forces an immediate composite + synchronous readback (useful for deterministic tests/snapshots).
    bool ForceCompositeNow(bool sync_readback = true);
    const uint8_t* GetComposedPixels(int* out_w, int* out_h, int* out_stride) const;
    VideoStageStats GetStats() const { return stats_; }
    VideoTileOverlay* FindOverlayByUserId(const std::string& user_id) const;

    // -----------------------------------------------------------------------
    // ui::Box overrides
    // -----------------------------------------------------------------------
    void SetWindow(ui::Window* pManager, ui::Box* pParent, bool bInit = true) override;
    void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
    void SetPos(ui::UiRect rc) override;
    void SetVisible_(bool bVisible) override;
    void SetInternVisible(bool bVisible = true) override;
    void Paint(ui::IRenderContext* pRender, const ui::UiRect& rcPaint) override;
    void HandleMessage(ui::EventArgs& event) override;
    UINT GetControlFlags() const override { return UIFLAG_TABSTOP; }

    // Pure observer for syncing Mode B's owned DirectComposition surface & overlay bounds.
    LRESULT MessageHandler(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) override;

private:
    void AttachHostSyncFilter(ui::Window* window);
    void DetachHostSyncFilter();
    RECT ComputeStageScreenRect() const;
    D3D11DirectCompPresenter* AsDirectCompPresenter() const;
    void SyncDirectCompBounds();
    void ApplyOverlayRects();
    void EnsurePresenterInitialized();
    void SwitchToCpuFallback(HRESULT reason);
    void StartFrameTimer();
    void StopFrameTimer();
    void OnFrameTick();
    void RebuildLayoutAndOverlays();
    void NotifyEffectiveVisibleUsers();
    void SyncOverlayStates();
    bool ExecuteComposite(bool force_sync_readback);
    void HandleTileActionInternal(const std::string& user_id, VideoTileAction action);
    void HandleTileDoubleClickInternal(const std::string& user_id);
    void HandleTileContextMenuInternal(const std::string& user_id, POINT screen_pt);
    std::vector<VideoMenuItem> BuildDefaultContextMenu(const std::string& user_id);

    VideoFrameHub frame_hub_;
    std::unique_ptr<IVideoLayoutEngine> layout_engine_;
    VideoLayoutConfig layout_config_{};
    VideoLayoutResult layout_result_{};

    std::vector<VideoParticipantInfo> participants_;
    std::unordered_map<std::string, VideoPixelFormat> last_seen_formats_;
    std::unordered_map<std::string, std::shared_ptr<VideoShaderPipeline>> stream_pipelines_;
    std::shared_ptr<VideoShaderPipeline> post_pipeline_;
    VideoPostEffectPreset post_effect_preset_ = VideoPostEffectPreset::None;

    VideoBackendPreference backend_pref_ = VideoBackendPreference::Auto;
    std::unique_ptr<IVideoPresenter> presenter_;
    std::wstring shader_asset_dir_;
    DWORD stage_bg_argb_ = 0xFF10141D;
    int target_fps_ = 30;
    bool layout_dirty_ = true;
    bool composite_dirty_ = true;
    uint64_t last_hub_revision_ = 0;

    // Pooled overlay children (at most max_tiles_per_page).
    std::wstring overlay_template_xml_;
    VideoTileOverlay::CustomBinder overlay_custom_binder_;
    std::vector<VideoTileOverlay*> overlay_pool_;
    std::string selected_user_id_;
    VideoLayoutMode pre_spotlight_mode_ = VideoLayoutMode::Grid;

    // Callbacks
    TileActionCallback on_tile_action_;
    TileClickCallback on_tile_click_;
    TileClickCallback on_tile_double_click_;
    TileContextMenuBuilder on_context_menu_;
    BackendChangedCallback on_backend_changed_;
    StatsCallback on_stats_updated_;
    VisibleUsersChangedCallback on_visible_users_changed_;
    std::vector<std::string> last_visible_user_ids_;
    bool host_hidden_ = false;

    // Frame pacing & telemetry
    nbase::WeakCallbackFlag timer_flag_;
    bool timer_running_ = false;
    ui::Window* synced_host_window_ = nullptr;
    VideoStageStats stats_{};
    ULONGLONG fps_window_start_ms_ = 0;
    uint32_t fps_window_frames_ = 0;
};

// Factory callback for GlobalManager::Startup or WindowImplBase::CreateControl.
// Recognizes tag <VideoStageBox>.
ui::Control* CreateVideoStageControl(const std::wstring& class_name);

}  // namespace nim_video
