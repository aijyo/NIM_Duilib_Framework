#include "video_stage_box.h"
#include <algorithm>
#include <cmath>

namespace nim_video {
namespace {

DWORD ParseColorArgb(const std::wstring& s, DWORD fallback) {
    if (s.empty()) return fallback;
    DWORD c = ui::GlobalManager::GetTextColor(s);
    return c != 0 ? c : fallback;
}

// Dedicated no-op Layout for VideoStageBox so Duilib's Box::SetPos() / Arrange()
// never resets our pooled VideoTileOverlay children back to (0, 0).
class VideoStageControlLayout : public ui::Layout {
public:
    ui::CSize ArrangeChild(const std::vector<ui::Control*>& /*items*/, ui::UiRect rc) override {
        return ui::CSize(rc.GetWidth(), rc.GetHeight());
    }
};

}  // namespace

ui::Control* CreateVideoStageControl(const std::wstring& class_name) {
    if (class_name == L"VideoStageBox") {
        return new VideoStageBox();
    }
    return nullptr;
}

VideoStageBox::VideoStageBox()
    : ui::Box(new VideoStageControlLayout()),
      layout_engine_(std::make_unique<DefaultVideoLayoutEngine>()) {
    SetMouseEnabled(true);
    SetMouseChildEnabled(true);
    SetKeyboardEnabled(true);
    fps_window_start_ms_ = ::GetTickCount64();
}

VideoStageBox::~VideoStageBox() {
    StopFrameTimer();
    DetachHostSyncFilter();
    frame_hub_.Clear();
    if (presenter_) {
        presenter_->Reset();
        presenter_.reset();
    }
}

void VideoStageBox::SetWindow(ui::Window* pManager, ui::Box* pParent, bool bInit) {
    if (synced_host_window_ != pManager) {
        DetachHostSyncFilter();
    }
    __super::SetWindow(pManager, pParent, bInit);
    if (pManager) {
        AttachHostSyncFilter(pManager);
        StartFrameTimer();
        SyncDirectCompBounds();
    } else {
        StopFrameTimer();
    }
}

void VideoStageBox::AttachHostSyncFilter(ui::Window* window) {
    if (!window || synced_host_window_ == window) return;
    DetachHostSyncFilter();
    window->AddMessageFilter(this);
    synced_host_window_ = window;
}

void VideoStageBox::DetachHostSyncFilter() {
    if (synced_host_window_) {
        synced_host_window_->RemoveMessageFilter(this);
        synced_host_window_ = nullptr;
    }
}

RECT VideoStageBox::ComputeStageScreenRect() const {
    RECT r = {m_rcItem.left, m_rcItem.top, m_rcItem.right, m_rcItem.bottom};
    if (GetWindow() && GetWindow()->GetHWND()) {
        POINT tl = {r.left, r.top};
        POINT br = {r.right, r.bottom};
        ::ClientToScreen(GetWindow()->GetHWND(), &tl);
        ::ClientToScreen(GetWindow()->GetHWND(), &br);
        r = {tl.x, tl.y, br.x, br.y};
    }
    return r;
}

D3D11DirectCompPresenter* VideoStageBox::AsDirectCompPresenter() const {
    if (!presenter_ || presenter_->BackendType() != VideoBackendType::D3D11DirectComp) return nullptr;
    return static_cast<D3D11DirectCompPresenter*>(presenter_.get());
}

void VideoStageBox::SyncDirectCompBounds() {
    if (auto* dcomp = AsDirectCompPresenter()) {
        dcomp->SyncHostBounds(ComputeStageScreenRect(), IsVisible());
    }
}

LRESULT VideoStageBox::MessageHandler(UINT uMsg, WPARAM wParam, LPARAM /*lParam*/, BOOL& bHandled) {
    bHandled = FALSE;
    switch (uMsg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            if (!host_hidden_) {
                host_hidden_ = true;
                NotifyEffectiveVisibleUsers();
            }
        } else if (wParam == SIZE_RESTORED || wParam == SIZE_MAXIMIZED) {
            if (host_hidden_) {
                host_hidden_ = false;
                composite_dirty_ = true;
                NotifyEffectiveVisibleUsers();
                Invalidate();
            }
        }
        SyncDirectCompBounds();
        break;
    case WM_SHOWWINDOW: {
        const bool now_hidden = (wParam == FALSE);
        if (host_hidden_ != now_hidden) {
            host_hidden_ = now_hidden;
            if (!host_hidden_) composite_dirty_ = true;
            NotifyEffectiveVisibleUsers();
            if (!host_hidden_) Invalidate();
        }
        SyncDirectCompBounds();
        break;
    }
    case WM_MOVE:
    case WM_MOVING:
    case WM_WINDOWPOSCHANGED:
        SyncDirectCompBounds();
        break;
    default:
        break;
    }
    return 0;
}

void VideoStageBox::SetAttribute(const std::wstring& strName, const std::wstring& strValue) {
    if (strName == L"layout") {
        if (strValue == L"speaker") SetLayoutMode(VideoLayoutMode::SpeakerFilmstrip);
        else if (strValue == L"spotlight") SetLayoutMode(VideoLayoutMode::Spotlight);
        else SetLayoutMode(VideoLayoutMode::Grid);
    } else if (strName == L"renderer") {
        if (strValue == L"cpu") SetBackendPreference(VideoBackendPreference::SoftwareCpu);
        else if (strValue == L"dcomp") SetBackendPreference(VideoBackendPreference::D3D11DirectComp);
        else if (strValue == L"d3d11") SetBackendPreference(VideoBackendPreference::D3D11Offscreen);
        else SetBackendPreference(VideoBackendPreference::Auto);
    } else if (strName == L"targetfps") {
        SetTargetFps(_wtoi(strValue.c_str()));
    } else if (strName == L"gap") {
        SetTileGap(_wtoi(strValue.c_str()));
    } else if (strName == L"cornerradius") {
        SetTileCornerRadius(static_cast<float>(_wtof(strValue.c_str())));
    } else if (strName == L"maxperpage") {
        SetMaxTilesPerPage(_wtoi(strValue.c_str()));
    } else if (strName == L"tiletemplate") {
        SetTileOverlayTemplate(strValue);
    } else if (strName == L"stagebkcolor") {
        SetStageBackgroundColor(ParseColorArgb(strValue, stage_bg_argb_));
    } else if (strName == L"shaderdir") {
        SetShaderAssetDirectory(strValue);
    } else {
        __super::SetAttribute(strName, strValue);
    }
}

void VideoStageBox::SetPos(ui::UiRect rc) {
    const bool size_changed = (rc.GetWidth() != m_rcItem.GetWidth() || rc.GetHeight() != m_rcItem.GetHeight());
    const bool origin_changed = (rc.left != m_rcItem.left || rc.top != m_rcItem.top);
    __super::SetPos(rc);
    if (size_changed || layout_dirty_) {
        RebuildLayoutAndOverlays();
        composite_dirty_ = true;
    } else if (origin_changed) {
        ApplyOverlayRects();
    }
    SyncDirectCompBounds();
}

void VideoStageBox::SetVisible_(bool bVisible) {
    __super::SetVisible_(bVisible);
    NotifyEffectiveVisibleUsers();
    SyncDirectCompBounds();
}

void VideoStageBox::SetInternVisible(bool bVisible) {
    __super::SetInternVisible(bVisible);
    NotifyEffectiveVisibleUsers();
    SyncDirectCompBounds();
}

void VideoStageBox::UpsertParticipant(const VideoParticipantInfo& info) {
    if (info.user_id.empty()) return;
    bool found = false;
    for (auto& p : participants_) {
        if (p.user_id == info.user_id) {
            p = info;
            found = true;
            break;
        }
    }
    if (!found) {
        participants_.push_back(info);
        layout_dirty_ = true;
    }
    composite_dirty_ = true;
    if (layout_dirty_) {
        RebuildLayoutAndOverlays();
    } else {
        SyncOverlayStates();
    }
    Invalidate();
}

bool VideoStageBox::RemoveParticipant(const std::string& user_id) {
    auto it = std::remove_if(participants_.begin(), participants_.end(),
                             [&](const VideoParticipantInfo& p) { return p.user_id == user_id; });
    if (it == participants_.end()) return false;
    participants_.erase(it, participants_.end());
    frame_hub_.RemoveStream(user_id);
    stream_pipelines_.erase(user_id);
    last_seen_formats_.erase(user_id);
    if (selected_user_id_ == user_id) selected_user_id_.clear();
    if (layout_config_.primary_user_id == user_id) layout_config_.primary_user_id.clear();

    if (presenter_) {
        std::vector<std::string> ids;
        ids.reserve(participants_.size());
        for (const auto& p : participants_) ids.push_back(p.user_id);
        presenter_->PruneStreams(ids);
    }

    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
    return true;
}

void VideoStageBox::ClearParticipants() {
    participants_.clear();
    frame_hub_.Clear();
    stream_pipelines_.clear();
    last_seen_formats_.clear();
    selected_user_id_.clear();
    layout_config_.primary_user_id.clear();
    if (presenter_) presenter_->PruneStreams({});
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

const VideoParticipantInfo* VideoStageBox::FindParticipant(const std::string& user_id) const {
    for (const auto& p : participants_) {
        if (p.user_id == user_id) return &p;
    }
    return nullptr;
}

bool VideoStageBox::SetParticipantMuted(const std::string& user_id, bool muted) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            if (p.audio_muted == muted) return true;
            p.audio_muted = muted;
            if (muted) {
                p.is_speaking = false;
                p.audio_level = 0.0f;
            }
            SyncOverlayStates();
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::ToggleParticipantMuted(const std::string& user_id) {
    const auto* p = FindParticipant(user_id);
    if (!p) return false;
    return SetParticipantMuted(user_id, !p->audio_muted);
}

bool VideoStageBox::SetParticipantVideoEnabled(const std::string& user_id, bool enabled) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.video_enabled = enabled;
            composite_dirty_ = true;
            SyncOverlayStates();
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::SetParticipantSpeaking(const std::string& user_id, bool speaking, float audio_level) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            const bool new_speaking = speaking && !p.audio_muted;
            const float new_level = p.audio_muted ? 0.0f : audio_level;
            if (p.is_speaking == new_speaking && std::fabs(p.audio_level - new_level) < 0.02f) {
                return true;
            }
            p.is_speaking = new_speaking;
            p.audio_level = new_level;
            SyncOverlayStates();
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::SetParticipantPinned(const std::string& user_id, bool pinned) {
    bool found = false;
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.is_pinned = pinned;
            found = true;
        } else if (pinned) {
            p.is_pinned = false;
        }
    }
    if (!found) return false;
    layout_config_.primary_user_id = pinned ? user_id : "";
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
    return true;
}

bool VideoStageBox::SetParticipantMirror(const std::string& user_id, bool mirror) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.mirror = mirror;
            composite_dirty_ = true;
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::SetParticipantScaleMode(const std::string& user_id, VideoScaleMode mode) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.scale_mode = mode;
            composite_dirty_ = true;
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::SetParticipantRotation(const std::string& user_id, VideoRotation rotation) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.rotation = rotation;
            composite_dirty_ = true;
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::SetParticipantEnhancePreset(const std::string& user_id,
                                                VideoEnhancePreset preset,
                                                bool use_large_weights) {
    for (auto& p : participants_) {
        if (p.user_id == user_id) {
            p.enhance_preset = preset;
            p.use_large_raisr_weights = use_large_weights;
            composite_dirty_ = true;
            SyncOverlayStates();
            Invalidate();
            return true;
        }
    }
    return false;
}

bool VideoStageBox::PushVideoFrame(const std::string& user_id, const VideoFrameView& frame) {
    return frame_hub_.PushFrame(user_id, frame);
}

void VideoStageBox::ClearStreamFrame(const std::string& user_id, bool invalidate) {
    if (user_id.empty()) return;
    frame_hub_.RemoveStream(user_id);
    last_seen_formats_.erase(user_id);
    composite_dirty_ = true;
    if (invalidate) {
        SyncOverlayStates();
        Invalidate();
    }
}

std::vector<std::string> VideoStageBox::GetVisibleUserIds() const {
    std::vector<std::string> ids;
    ids.reserve(layout_result_.placements.size());
    for (const auto& tp : layout_result_.placements) {
        ids.push_back(tp.user_id);
    }
    return ids;
}

ID3D11Device* VideoStageBox::GetD3D11Device() const {
    return presenter_ ? presenter_->GetD3D11Device() : nullptr;
}

void VideoStageBox::SetLayoutMode(VideoLayoutMode mode) {
    if (layout_config_.mode == mode) return;
    layout_config_.mode = mode;
    layout_config_.page_index = 0;
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

void VideoStageBox::SetLayoutEngine(std::unique_ptr<IVideoLayoutEngine> engine) {
    if (!engine) return;
    layout_engine_ = std::move(engine);
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

void VideoStageBox::SetMaxTilesPerPage(int max_tiles) {
    layout_config_.max_tiles_per_page = (std::max)(1, (std::min)(25, max_tiles));
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

void VideoStageBox::SetPageIndex(int page_index) {
    layout_config_.page_index = (std::max)(0, page_index);
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

bool VideoStageBox::NextPage() {
    if (layout_result_.page_index + 1 >= layout_result_.page_count) return false;
    SetPageIndex(layout_result_.page_index + 1);
    return true;
}

bool VideoStageBox::PrevPage() {
    if (layout_result_.page_index <= 0) return false;
    SetPageIndex(layout_result_.page_index - 1);
    return true;
}

void VideoStageBox::SetTileGap(int gap) {
    layout_config_.gap = (std::max)(0, gap);
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

void VideoStageBox::SetTileCornerRadius(float radius) {
    layout_config_.corner_radius = (std::max)(0.0f, radius);
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

void VideoStageBox::SetStageBackgroundColor(DWORD argb) {
    stage_bg_argb_ = argb;
    composite_dirty_ = true;
    Invalidate();
}

void VideoStageBox::SetBackendPreference(VideoBackendPreference pref) {
    if (backend_pref_ == pref && presenter_) return;
    backend_pref_ = pref;
    if (presenter_) {
        presenter_->Reset();
        presenter_.reset();
    }
    EnsurePresenterInitialized();
    layout_dirty_ = true;
    composite_dirty_ = true;
    RebuildLayoutAndOverlays();
    Invalidate();
}

VideoBackendType VideoStageBox::GetActualBackend() const {
    return presenter_ ? presenter_->BackendType() : VideoBackendType::None;
}

void VideoStageBox::SetTargetFps(int fps) {
    target_fps_ = (std::max)(5, (std::min)(120, fps));
    if (timer_running_) {
        StopFrameTimer();
        StartFrameTimer();
    }
}

void VideoStageBox::SetShaderAssetDirectory(const std::wstring& dir) {
    shader_asset_dir_ = dir;
    if (presenter_) presenter_->SetShaderAssetDirectory(dir);
    composite_dirty_ = true;
    Invalidate();
}

void VideoStageBox::SetStreamShaderPipeline(const std::string& user_id,
                                            std::shared_ptr<VideoShaderPipeline> pipeline) {
    if (pipeline && !pipeline->Empty()) {
        stream_pipelines_[user_id] = std::move(pipeline);
    } else {
        stream_pipelines_.erase(user_id);
    }
    composite_dirty_ = true;
    Invalidate();
}

void VideoStageBox::SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline> pipeline) {
    post_pipeline_ = std::move(pipeline);
    if (presenter_) presenter_->SetPostCompositePipeline(post_pipeline_);
    composite_dirty_ = true;
    Invalidate();
}

void VideoStageBox::SetPostEffectPreset(VideoPostEffectPreset preset) {
    post_effect_preset_ = preset;
    auto pass = CreatePostEffectPresetPass(preset);
    if (pass) {
        auto pipe = std::make_shared<VideoShaderPipeline>();
        pipe->AddPass(std::move(pass));
        SetPostCompositePipeline(std::move(pipe));
    } else {
        SetPostCompositePipeline(nullptr);
    }
}

void VideoStageBox::SetTileOverlayTemplate(const std::wstring& xml_path) {
    overlay_template_xml_ = xml_path;
}

void VideoStageBox::SetTileOverlayBinder(VideoTileOverlay::CustomBinder binder) {
    overlay_custom_binder_ = std::move(binder);
    SyncOverlayStates();
}

void VideoStageBox::SetSelectedUser(const std::string& user_id) {
    if (selected_user_id_ == user_id) return;
    selected_user_id_ = user_id;
    SyncOverlayStates();
    Invalidate();
}

void VideoStageBox::EnsurePresenterInitialized() {
    if (presenter_) return;

    // Mode B: Zero-readback DirectComposition + Flip SwapChain + synced transparent Duilib Overlay.
    if (backend_pref_ == VideoBackendPreference::D3D11DirectComp &&
        GetWindow() && GetWindow()->GetHWND()) {
        auto dcomp = std::make_unique<D3D11DirectCompPresenter>(/*allow_warp_fallback=*/true);
        if (dcomp->Initialize()) {
            DirectCompOverlayWnd::Callbacks cbs;
            cbs.on_action = [this](const std::string& uid, VideoTileAction act) {
                HandleTileActionInternal(uid, act);
            };
            cbs.on_click = [this](const std::string& uid) {
                SetSelectedUser(uid);
                if (on_tile_click_) on_tile_click_(uid);
            };
            cbs.on_double_click = [this](const std::string& uid) {
                HandleTileDoubleClickInternal(uid);
            };
            cbs.on_context_menu = [this](const std::string& uid, POINT pt) {
                HandleTileContextMenuInternal(uid, pt);
            };
            cbs.on_key_down = [this](WPARAM vk) {
                ui::EventArgs ev{};
                ev.Type = ui::kEventKeyDown;
                ev.wParam = vk;
                HandleMessage(ev);
            };
            cbs.on_mouse_wheel = [this](int delta) {
                if (delta < 0) NextPage();
                else if (delta > 0) PrevPage();
            };

            if (dcomp->AttachHost(GetWindow()->GetHWND(), ComputeStageScreenRect(),
                                  IsVisible(), std::move(cbs), overlay_template_xml_)) {
                dcomp->SetShaderAssetDirectory(shader_asset_dir_);
                dcomp->SetPostCompositePipeline(post_pipeline_);
                presenter_ = std::move(dcomp);
                stats_.actual_backend = presenter_->BackendType();
                stats_.adapter_name = presenter_->AdapterName();
                stats_.last_gpu_hr = S_OK;
                // Hide in-window overlays because Mode B hosts them in DirectCompOverlayWnd above SwapChain.
                for (auto* tile : overlay_pool_) {
                    if (tile) tile->SetVisible(false);
                }
                SyncOverlayStates();
                if (on_backend_changed_) {
                    on_backend_changed_(stats_.actual_backend, stats_.adapter_name);
                }
                return;
            }
            stats_.last_gpu_hr = dcomp->LastError();
            dcomp->Reset();
        } else {
            stats_.last_gpu_hr = dcomp->LastError();
        }
    }

    // Mode A: Single-texture D3D11 offscreen compositor + double-buffered staging readback.
    if (backend_pref_ != VideoBackendPreference::SoftwareCpu) {
        auto gpu = std::make_unique<D3D11OffscreenDuilibPresenter>(/*allow_warp_fallback=*/true);
        if (gpu->Initialize()) {
            gpu->SetShaderAssetDirectory(shader_asset_dir_);
            gpu->SetPostCompositePipeline(post_pipeline_);
            presenter_ = std::move(gpu);
            stats_.actual_backend = presenter_->BackendType();
            stats_.adapter_name = presenter_->AdapterName();
            stats_.last_gpu_hr = S_OK;
            if (on_backend_changed_) {
                on_backend_changed_(stats_.actual_backend, stats_.adapter_name);
            }
            return;
        }
        stats_.last_gpu_hr = gpu->LastError();
    }

    // Mode C: CPU software fallback.
    SwitchToCpuFallback(stats_.last_gpu_hr);
}

void VideoStageBox::SwitchToCpuFallback(HRESULT reason) {
    auto cpu = std::make_unique<SoftwareCpuPresenter>();
    cpu->Initialize();
    presenter_ = std::move(cpu);
    stats_.actual_backend = VideoBackendType::SoftwareCpu;
    stats_.adapter_name = presenter_->AdapterName();
    stats_.last_gpu_hr = reason;
    if (on_backend_changed_) {
        on_backend_changed_(stats_.actual_backend, stats_.adapter_name);
    }
}

void VideoStageBox::StartFrameTimer() {
    if (timer_running_) return;
    timer_running_ = true;
    const UINT interval_ms = static_cast<UINT>((std::max)(8, 1000 / target_fps_));
    ui::TimerManager::GetInstance()->AddCancelableTimer(
        timer_flag_.GetWeakFlag(),
        [this]() { OnFrameTick(); },
        interval_ms,
        ui::TimerManager::REPEAT_FOREVER);
}

void VideoStageBox::StopFrameTimer() {
    if (!timer_running_) return;
    timer_flag_.Cancel();
    timer_running_ = false;
}

void VideoStageBox::OnFrameTick() {
    if (host_hidden_ || !IsVisible() || !GetWindow() || !GetWindow()->GetHWND()) return;
    if (::IsIconic(GetWindow()->GetHWND())) return;

    const uint64_t rev = frame_hub_.GlobalRevision();
    const bool has_new_frames = (rev != last_hub_revision_);
    if (!has_new_frames && !composite_dirty_ && !layout_dirty_) return;

    if (layout_dirty_) {
        RebuildLayoutAndOverlays();
    }

    last_hub_revision_ = rev;
    if (ExecuteComposite(/*force_sync_readback=*/false)) {
        // Mode B presents directly to GPU SwapChain via DirectComposition with zero host repaint!
        if (!AsDirectCompPresenter()) {
            Invalidate();
        }
    }
}

void VideoStageBox::RebuildLayoutAndOverlays() {
    layout_dirty_ = false;
    const int stage_w = m_rcItem.GetWidth();
    const int stage_h = m_rcItem.GetHeight();
    if (stage_w <= 0 || stage_h <= 0) return;

    VideoLayoutConfig scaled = layout_config_;
    if (ui::DpiManager::GetInstance()->IsAdaptDPI()) {
        ui::DpiManager::GetInstance()->ScaleInt(scaled.padding);
        ui::DpiManager::GetInstance()->ScaleInt(scaled.gap);
        int rad = static_cast<int>(scaled.corner_radius + 0.5f);
        ui::DpiManager::GetInstance()->ScaleInt(rad);
        scaled.corner_radius = static_cast<float>(rad);
    }

    layout_result_ = layout_engine_->Compute(stage_w, stage_h, participants_, scaled);
    layout_config_.page_index = layout_result_.page_index;

    const size_t needed = layout_result_.placements.size();
    while (overlay_pool_.size() < needed) {
        auto* tile = new VideoTileOverlay();
        tile->SetFloat(true);
        tile->SetActionCallback([this](const std::string& uid, VideoTileAction action) {
            HandleTileActionInternal(uid, action);
        });
        tile->SetClickCallback([this](const std::string& uid) {
            SetSelectedUser(uid);
            if (GetWindow()) GetWindow()->SetFocus(this);
            if (on_tile_click_) on_tile_click_(uid);
        });
        tile->SetDoubleClickCallback([this](const std::string& uid) {
            HandleTileDoubleClickInternal(uid);
        });
        tile->SetContextMenuCallback([this](const std::string& uid, POINT screen_pt) {
            HandleTileContextMenuInternal(uid, screen_pt);
        });
        Add(tile);
        tile->BuildOverlayUi(overlay_template_xml_);
        overlay_pool_.push_back(tile);
    }

    ApplyOverlayRects();
    SyncOverlayStates();
    NotifyEffectiveVisibleUsers();
}

void VideoStageBox::NotifyEffectiveVisibleUsers() {
    std::vector<std::string> visible_now = (host_hidden_ || !IsVisible())
                                               ? std::vector<std::string>{}
                                               : GetVisibleUserIds();
    if (visible_now != last_visible_user_ids_) {
        last_visible_user_ids_ = visible_now;
        // Immediately drop off-page / hidden CPU frame buffers and GPU textures so memory
        // stays bounded strictly by currently visible tiles (0 bytes when minimized/hidden).
        frame_hub_.SetAllowedStreams(last_visible_user_ids_);
        if (presenter_) {
            presenter_->PruneStreams(last_visible_user_ids_);
        }
        std::unordered_set<std::string> vis_set(last_visible_user_ids_.begin(), last_visible_user_ids_.end());
        for (auto it = last_seen_formats_.begin(); it != last_seen_formats_.end();) {
            if (vis_set.find(it->first) == vis_set.end()) it = last_seen_formats_.erase(it);
            else ++it;
        }
        if (on_visible_users_changed_) {
            on_visible_users_changed_(last_visible_user_ids_);
        }
    }
}

void VideoStageBox::ApplyOverlayRects() {
    if (AsDirectCompPresenter()) {
        for (auto* tile : overlay_pool_) {
            if (tile && tile->IsVisible()) tile->SetVisible(false);
        }
        return;
    }

    const size_t needed = layout_result_.placements.size();
    for (size_t i = 0; i < overlay_pool_.size(); ++i) {
        VideoTileOverlay* tile = overlay_pool_[i];
        if (i < needed) {
            const auto& tp = layout_result_.placements[i];
            ui::UiRect abs_rc(
                m_rcItem.left + tp.rect.left,
                m_rcItem.top + tp.rect.top,
                m_rcItem.left + tp.rect.right,
                m_rcItem.top + tp.rect.bottom);
            tile->SetVisible(true);
            tile->SetBorderRound({static_cast<int>(tp.corner_radius), static_cast<int>(tp.corner_radius)});
            tile->SetPos(abs_rc);
        } else {
            tile->SetVisible(false);
        }
    }
}

void VideoStageBox::SyncOverlayStates() {
    if (auto* dcomp = AsDirectCompPresenter()) {
        std::unordered_map<std::string, bool> has_frames;
        for (const auto& tp : layout_result_.placements) {
            has_frames[tp.user_id] = (frame_hub_.GetLatestSequence(tp.user_id) > 0);
        }
        dcomp->SyncOverlays(layout_result_.placements, participants_, last_seen_formats_,
                            has_frames, selected_user_id_, overlay_custom_binder_);
        return;
    }

    const size_t count = (std::min)(overlay_pool_.size(), layout_result_.placements.size());
    for (size_t i = 0; i < count; ++i) {
        const auto& tp = layout_result_.placements[i];
        const auto* info = FindParticipant(tp.user_id);
        if (!info) continue;
        const bool has_frame = (frame_hub_.GetLatestSequence(tp.user_id) > 0);
        auto fmt_it = last_seen_formats_.find(tp.user_id);
        VideoPixelFormat fmt = (fmt_it != last_seen_formats_.end()) ? fmt_it->second : VideoPixelFormat::Unknown;
        overlay_pool_[i]->BindParticipant(*info,
                                          selected_user_id_ == tp.user_id,
                                          has_frame,
                                          fmt,
                                          overlay_custom_binder_);
    }
}

bool VideoStageBox::ExecuteComposite(bool force_sync_readback) {
    const int stage_w = m_rcItem.GetWidth();
    const int stage_h = m_rcItem.GetHeight();
    if (stage_w <= 0 || stage_h <= 0) return false;

    EnsurePresenterInitialized();
    if (!presenter_) return false;

    std::vector<CompositeTileInput> tiles;
    tiles.reserve(layout_result_.placements.size());
    bool format_or_presence_changed = false;

    for (const auto& tp : layout_result_.placements) {
        const auto* info = FindParticipant(tp.user_id);
        if (!info) continue;

        CompositeTileInput req;
        req.user_id = tp.user_id;
        req.rect = tp.rect;
        req.corner_radius = tp.corner_radius;
        req.video_enabled = info->video_enabled;
        req.scale_mode = info->scale_mode;
        req.mirror = info->mirror;
        req.rotation = info->rotation;
        req.placeholder_color = info->placeholder_color;
        req.enhance_preset = info->enhance_preset;
        req.use_large_raisr_weights = info->use_large_raisr_weights;

        auto pipe_it = stream_pipelines_.find(tp.user_id);
        if (pipe_it != stream_pipelines_.end()) {
            req.custom_stream_pipeline = pipe_it->second;
        }

        if (info->video_enabled) {
            req.frame = frame_hub_.AcquireLatestFrame(tp.user_id);
            if (req.frame && req.frame->IsValid()) {
                auto& prev_fmt = last_seen_formats_[tp.user_id];
                if (prev_fmt != req.frame->format) {
                    prev_fmt = req.frame->format;
                    format_or_presence_changed = true;
                }
            }
        }
        tiles.push_back(std::move(req));
    }

    double comp_ms = 0.0, read_ms = 0.0;
    bool device_lost = false;
    bool ok = presenter_->Present(stage_w, stage_h, stage_bg_argb_, tiles,
                                  force_sync_readback, &comp_ms, &read_ms, &device_lost);

    if (!ok && device_lost && presenter_->BackendType() == VideoBackendType::D3D11Offscreen) {
        // Attempt in-place GPU device recovery once, otherwise gracefully degrade to Mode C CPU.
        ++stats_.device_recovery_count;
        presenter_->Reset();
        if (presenter_->Initialize()) {
            presenter_->SetShaderAssetDirectory(shader_asset_dir_);
            presenter_->SetPostCompositePipeline(post_pipeline_);
            ok = presenter_->Present(stage_w, stage_h, stage_bg_argb_, tiles,
                                     force_sync_readback, &comp_ms, &read_ms, &device_lost);
        }
        if (!ok) {
            SwitchToCpuFallback(presenter_->LastError());
            ok = presenter_->Present(stage_w, stage_h, stage_bg_argb_, tiles,
                                     force_sync_readback, &comp_ms, &read_ms, &device_lost);
        }
    }

    if (!ok) return false;
    composite_dirty_ = false;
    if (format_or_presence_changed) {
        SyncOverlayStates();
    }

    // Telemetry update.
    stats_.actual_backend = presenter_->BackendType();
    stats_.adapter_name = presenter_->AdapterName();
    stats_.last_composite_ms = comp_ms;
    stats_.last_readback_ms = read_ms;
    stats_.canvas_width = stage_w;
    stats_.canvas_height = stage_h;
    stats_.visible_tile_count = static_cast<int>(tiles.size());
    stats_.total_participant_count = static_cast<int>(participants_.size());
    stats_.composite_frame_count++;
    stats_.active_shader_summary = presenter_->DescribeActiveShaders(tiles);

    ++fps_window_frames_;
    const ULONGLONG now = ::GetTickCount64();
    const ULONGLONG elapsed = now - fps_window_start_ms_;
    if (elapsed >= 500) {
        stats_.composite_fps = (static_cast<double>(fps_window_frames_) * 1000.0) / static_cast<double>(elapsed);
        fps_window_frames_ = 0;
        fps_window_start_ms_ = now;
        if (on_stats_updated_) on_stats_updated_(stats_);
    }
    return true;
}

bool VideoStageBox::ForceCompositeNow(bool sync_readback) {
    if (layout_dirty_) RebuildLayoutAndOverlays();
    last_hub_revision_ = frame_hub_.GlobalRevision();
    return ExecuteComposite(sync_readback);
}

const uint8_t* VideoStageBox::GetComposedPixels(int* out_w, int* out_h, int* out_stride) const {
    return presenter_ ? presenter_->GetComposedPixels(out_w, out_h, out_stride) : nullptr;
}

VideoTileOverlay* VideoStageBox::FindOverlayByUserId(const std::string& user_id) const {
    if (auto* dcomp = AsDirectCompPresenter()) {
        return dcomp->FindOverlayByUserId(user_id);
    }
    for (auto* tile : overlay_pool_) {
        if (tile && tile->IsVisible() && tile->UserId() == user_id) return tile;
    }
    return nullptr;
}

void VideoStageBox::Paint(ui::IRenderContext* pRender, const ui::UiRect& rcPaint) {
    if (layout_dirty_) {
        RebuildLayoutAndOverlays();
    }
    if (!presenter_ || composite_dirty_) {
        const bool need_sync = (backend_pref_ != VideoBackendPreference::D3D11DirectComp);
        ExecuteComposite(need_sync);
    }
    if (presenter_) {
        const bool opaque = ((stage_bg_argb_ >> 24) & 0xFF) == 0xFF;
        presenter_->Blit(pRender, m_rcItem, rcPaint, opaque);
    }
    // PaintChild() will be invoked right after Paint() by Duilib to draw VideoTileOverlay controls!
}

void VideoStageBox::HandleMessage(ui::EventArgs& event) {
    if (event.Type == ui::kEventKeyDown) {
        if (event.wParam == 'M' && !selected_user_id_.empty()) {
            HandleTileActionInternal(selected_user_id_, VideoTileAction::ToggleMute);
            return;
        }
        if (event.wParam == VK_LEFT) {
            PrevPage();
            return;
        }
        if (event.wParam == VK_RIGHT) {
            NextPage();
            return;
        }
        if (event.wParam == VK_ESCAPE && layout_config_.mode == VideoLayoutMode::Spotlight) {
            SetLayoutMode(pre_spotlight_mode_);
            return;
        }
    } else if (event.Type == ui::kEventMouseScrollWheel) {
        const int delta = static_cast<short>(HIWORD(event.wParam));
        if (delta < 0) NextPage();
        else if (delta > 0) PrevPage();
        return;
    }
    __super::HandleMessage(event);
}

void VideoStageBox::HandleTileActionInternal(const std::string& user_id, VideoTileAction action) {
    switch (action) {
    case VideoTileAction::ToggleMute:
        ToggleParticipantMuted(user_id);
        break;
    case VideoTileAction::TogglePin: {
        const auto* p = FindParticipant(user_id);
        if (p) SetParticipantPinned(user_id, !p->is_pinned);
        break;
    }
    case VideoTileAction::ToggleMirror: {
        const auto* p = FindParticipant(user_id);
        if (p) SetParticipantMirror(user_id, !p->mirror);
        break;
    }
    case VideoTileAction::CycleScaleMode: {
        const auto* p = FindParticipant(user_id);
        if (p) {
            VideoScaleMode next = (p->scale_mode == VideoScaleMode::AspectFit)
                                      ? VideoScaleMode::AspectFill
                                      : VideoScaleMode::AspectFit;
            SetParticipantScaleMode(user_id, next);
        }
        break;
    }
    case VideoTileAction::CycleEnhancePreset: {
        const auto* p = FindParticipant(user_id);
        if (p) {
            int next_idx = (static_cast<int>(p->enhance_preset) + 1) % 7;
            SetParticipantEnhancePreset(user_id, static_cast<VideoEnhancePreset>(next_idx));
        }
        break;
    }
    case VideoTileAction::RemoveParticipant:
        RemoveParticipant(user_id);
        break;
    default:
        break;
    }

    if (on_tile_action_) {
        on_tile_action_(user_id, action);
    }
}

void VideoStageBox::HandleTileDoubleClickInternal(const std::string& user_id) {
    SetSelectedUser(user_id);
    if (on_tile_double_click_) {
        on_tile_double_click_(user_id);
        return;
    }
    if (layout_config_.mode == VideoLayoutMode::Spotlight &&
        layout_config_.primary_user_id == user_id) {
        SetLayoutMode(pre_spotlight_mode_);
    } else {
        pre_spotlight_mode_ = layout_config_.mode;
        layout_config_.primary_user_id = user_id;
        SetLayoutMode(VideoLayoutMode::Spotlight);
    }
}

std::vector<VideoMenuItem> VideoStageBox::BuildDefaultContextMenu(const std::string& user_id) {
    std::vector<VideoMenuItem> items;
    const auto* p = FindParticipant(user_id);
    if (!p) return items;

    items.push_back({
        "mute",
        p->audio_muted ? L"Unmute Participant" : L"Mute Participant",
        p->audio_muted,
        true,
        false,
        [this, user_id]() { HandleTileActionInternal(user_id, VideoTileAction::ToggleMute); }
    });
    items.push_back({
        "pin",
        p->is_pinned ? L"Unpin Video" : L"Pin / Spotlight Video",
        p->is_pinned,
        true,
        false,
        [this, user_id]() { HandleTileActionInternal(user_id, VideoTileAction::TogglePin); }
    });
    items.push_back({"sep1", L"", false, true, true, nullptr});
    items.push_back({
        "scale",
        p->scale_mode == VideoScaleMode::AspectFill ? L"Switch to Aspect Fit" : L"Switch to Aspect Fill (Crop)",
        p->scale_mode == VideoScaleMode::AspectFill,
        true,
        false,
        [this, user_id]() { HandleTileActionInternal(user_id, VideoTileAction::CycleScaleMode); }
    });
    items.push_back({
        "mirror",
        L"Mirror Video Horizontally",
        p->mirror,
        true,
        false,
        [this, user_id]() { HandleTileActionInternal(user_id, VideoTileAction::ToggleMirror); }
    });
    items.push_back({
        "camera",
        p->video_enabled ? L"Hide Video Feed" : L"Show Video Feed",
        !p->video_enabled,
        true,
        false,
        [this, user_id, cur = p->video_enabled]() { SetParticipantVideoEnabled(user_id, !cur); }
    });
    items.push_back({"sep2", L"", false, true, true, nullptr});

    // AlgorithmsUI Shader Enhancement quick-picks
    const VideoEnhancePreset presets[] = {
        VideoEnhancePreset::None,
        VideoEnhancePreset::DccCompute2x,
        VideoEnhancePreset::DccPixel2x,
        VideoEnhancePreset::CameraRaisr2x,
        VideoEnhancePreset::ScreenRaisr2x,
    };
    for (VideoEnhancePreset pr : presets) {
        items.push_back({
            std::string("sr_") + std::to_string(static_cast<int>(pr)),
            std::wstring(L"Shader SR: ") + VideoEnhancePresetName(pr),
            p->enhance_preset == pr,
            true,
            false,
            [this, user_id, pr]() { SetParticipantEnhancePreset(user_id, pr); }
        });
    }

    items.push_back({"sep3", L"", false, true, true, nullptr});
    items.push_back({
        "remove",
        L"Remove Participant",
        false,
        true,
        false,
        [this, user_id]() { HandleTileActionInternal(user_id, VideoTileAction::RemoveParticipant); }
    });
    return items;
}

void VideoStageBox::HandleTileContextMenuInternal(const std::string& user_id, POINT screen_pt) {
    SetSelectedUser(user_id);
    std::vector<VideoMenuItem> items = BuildDefaultContextMenu(user_id);
    bool handled_externally = false;
    if (on_context_menu_) {
        on_context_menu_(user_id, screen_pt, items, handled_externally);
    }
    if (!handled_externally && !items.empty() && GetWindow() && GetWindow()->GetHWND()) {
        VideoContextMenuWnd::Popup(GetWindow()->GetHWND(), screen_pt, std::move(items));
    }
}

}  // namespace nim_video
