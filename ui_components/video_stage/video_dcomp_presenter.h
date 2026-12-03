#pragma once

#include "duilib/UIlib.h"
#include "video_d3d11_compositor.h"
#include "video_layout.h"
#include "video_presenter.h"
#include "video_tile_overlay.h"
#include "video_types.h"
#include <dcomp.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nim_video {

// Transparent layered Duilib overlay window owned by Mode B's DComp surface window.
// Hosts pooled VideoTileOverlay controls strictly above the GPU SwapChain with zero
// airspace occlusion and zero per-frame repaints during steady video playback.
class DirectCompOverlayWnd : public ui::WindowImplBase {
public:
    struct Callbacks {
        std::function<void(const std::string&, VideoTileAction)> on_action;
        std::function<void(const std::string&)> on_click;
        std::function<void(const std::string&)> on_double_click;
        std::function<void(const std::string&, POINT)> on_context_menu;
        std::function<void(WPARAM)> on_key_down;
        std::function<void(int)> on_mouse_wheel;
        std::function<void()> on_destroyed;
    };

    DirectCompOverlayWnd(Callbacks callbacks, std::wstring template_xml);
    ~DirectCompOverlayWnd() override = default;

    bool CreateOwned(HWND owner_hwnd, const RECT& screen_rect);
    void DestroySafe();

    void SyncOverlays(const std::vector<TilePlacement>& placements,
                      const std::vector<VideoParticipantInfo>& participants,
                      const std::unordered_map<std::string, VideoPixelFormat>& formats,
                      const std::unordered_map<std::string, bool>& has_frames,
                      const std::string& selected_user_id,
                      const VideoTileOverlay::CustomBinder& custom_binder);

    VideoTileOverlay* FindOverlayByUserId(const std::string& user_id) const;

    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return L""; }
    std::wstring GetWindowClassName() const override { return L"NimVideoDCompOverlayWnd"; }

    LRESULT HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
    void OnFinalMessage(HWND hWnd) override;

private:
    void BuildRootContainer();

    Callbacks callbacks_;
    std::wstring template_xml_;
    ui::Box* root_box_ = nullptr;
    std::vector<VideoTileOverlay*> overlay_pool_;
    bool destroyed_ = false;
};

// Mode B: Zero-readback D3D11 Flip-Model SwapChain + DirectComposition presenter
// paired with a synchronized transparent Duilib Overlay window for buttons/menus/events.
class D3D11DirectCompPresenter : public IVideoPresenter {
public:
    explicit D3D11DirectCompPresenter(bool allow_warp_fallback = true);
    ~D3D11DirectCompPresenter() override { Reset(); }

    VideoBackendType BackendType() const override { return VideoBackendType::D3D11DirectComp; }
    std::wstring AdapterName() const override { return compositor_.AdapterName(); }
    HRESULT LastError() const override { return last_hr_; }

    bool Initialize() override;
    void Reset() override;

    // Must be called when attaching to a host window so Mode B creates its owned
    // DirectComposition video surface and transparent interactive overlay window.
    bool AttachHost(HWND host_hwnd,
                    const RECT& stage_screen_rect,
                    bool visible,
                    DirectCompOverlayWnd::Callbacks overlay_callbacks,
                    const std::wstring& overlay_template_xml);

    // Keeps the owned DComp video surface and overlay window aligned with VideoStageBox.
    void SyncHostBounds(const RECT& stage_screen_rect, bool visible);

    void SyncOverlays(const std::vector<TilePlacement>& placements,
                      const std::vector<VideoParticipantInfo>& participants,
                      const std::unordered_map<std::string, VideoPixelFormat>& formats,
                      const std::unordered_map<std::string, bool>& has_frames,
                      const std::string& selected_user_id,
                      const VideoTileOverlay::CustomBinder& custom_binder);

    VideoTileOverlay* FindOverlayByUserId(const std::string& user_id) const;
    bool HasOverlayWindow() const { return overlay_wnd_ != nullptr && overlay_wnd_->GetHWND() != nullptr; }

    void SetShaderAssetDirectory(const std::wstring& dir) override { compositor_.SetShaderAssetDirectory(dir); }
    void SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline> pipeline) override {
        compositor_.SetPostCompositePipeline(std::move(pipeline));
    }
    void PruneStreams(const std::vector<std::string>& active_ids) override {
        compositor_.PruneStreams(active_ids);
    }
    ID3D11Device* GetD3D11Device() const override { return compositor_.Device(); }

    bool Present(int canvas_w,
                 int canvas_h,
                 DWORD stage_bg_argb,
                 const std::vector<CompositeTileInput>& tiles,
                 bool force_sync_readback,
                 double* out_composite_ms,
                 double* out_readback_ms,
                 bool* out_device_lost) override;

    // Mode B presents directly via DirectComposition; host stage rect only fills background.
    void Blit(ui::IRenderContext* target,
              const ui::UiRect& dest_rect,
              const ui::UiRect& clip_rect,
              bool stage_opaque) const override;

    const uint8_t* GetComposedPixels(int* out_w, int* out_h, int* out_stride) const override;
    std::wstring DescribeActiveShaders(const std::vector<CompositeTileInput>& tiles) const override {
        return compositor_.DescribeActiveShaders(tiles);
    }

private:
    bool LoadDCompRuntime();
    bool EnsureSurfaceWindow(HWND host_hwnd, const RECT& screen_rect);
    bool EnsureDCompPipeline(int width, int height);
    bool ResizeSwapChainIfNeeded(int width, int height);
    void ReadbackDiagnosticSnapshot(ID3D11Texture2D* src_tex, int w, int h);

    bool allow_warp_fallback_ = true;
    VideoD3D11Compositor compositor_;
    HRESULT last_hr_ = S_OK;

    void* dcomp_create_fn_ = nullptr;
    HWND host_hwnd_ = nullptr;
    HWND surface_hwnd_ = nullptr;
    DirectCompOverlayWnd* overlay_wnd_ = nullptr;
    RECT last_screen_rect_ = {0, 0, 0, 0};
    bool last_visible_ = false;

    Microsoft::WRL::ComPtr<IDCompositionDevice> dcomp_device_;
    Microsoft::WRL::ComPtr<IDCompositionTarget> dcomp_target_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> dcomp_visual_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain_;
    int swap_w_ = 0;
    int swap_h_ = 0;

    // Only allocated when force_sync_readback == true (automated self-test snapshot).
    Microsoft::WRL::ComPtr<ID3D11Texture2D> diag_staging_;
    std::vector<uint8_t> diag_pixels_;
    int diag_w_ = 0;
    int diag_h_ = 0;
};

}  // namespace nim_video
