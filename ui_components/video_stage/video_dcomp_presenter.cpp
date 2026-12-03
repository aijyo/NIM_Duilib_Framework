#include "video_dcomp_presenter.h"
#include <algorithm>
#include <chrono>
#include <cstring>

namespace nim_video {
namespace {

using SteadyClock = std::chrono::steady_clock;

inline double ElapsedMs(SteadyClock::time_point start) {
    return std::chrono::duration<double, std::milli>(SteadyClock::now() - start).count();
}

class OverlayNoOpLayout : public ui::Layout {
public:
    ui::CSize ArrangeChild(const std::vector<ui::Control*>& /*items*/, ui::UiRect rc) override {
        return ui::CSize(rc.GetWidth(), rc.GetHeight());
    }
};

constexpr const wchar_t* kDCompSurfaceClassName = L"NimVideoDCompSurfaceWnd";

bool EnsureSurfaceClassRegistered() {
    static bool registered = []() {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ::DefWindowProcW;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.lpszClassName = kDCompSurfaceClassName;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    return registered;
}

HMODULE LoadSystemModuleSafe(const wchar_t* name) {
    wchar_t path[MAX_PATH] = {};
    UINT len = ::GetSystemDirectoryW(path, _countof(path));
    if (len > 0 && len < _countof(path) - 2) {
        std::wstring full(path, len);
        full.push_back(L'\\');
        full.append(name);
        HMODULE mod = ::LoadLibraryW(full.c_str());
        if (mod) return mod;
    }
    return ::LoadLibraryW(name);
}

}  // namespace

// ---------------------------------------------------------------------------
// DirectCompOverlayWnd
// ---------------------------------------------------------------------------

DirectCompOverlayWnd::DirectCompOverlayWnd(Callbacks callbacks, std::wstring template_xml)
    : callbacks_(std::move(callbacks)),
      template_xml_(std::move(template_xml)) {
    SetShadowAttached(false);
}

bool DirectCompOverlayWnd::CreateOwned(HWND owner_hwnd, const RECT& screen_rect) {
    const DWORD style = WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    const DWORD ex_style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    const int w = (std::max)(1, static_cast<int>(screen_rect.right - screen_rect.left));
    const int h = (std::max)(1, static_cast<int>(screen_rect.bottom - screen_rect.top));
    ui::UiRect rc(screen_rect.left, screen_rect.top, screen_rect.left + w, screen_rect.top + h);
    HWND hwnd = Create(owner_hwnd, L"NimVideoDCompOverlay", style, ex_style, /*isLayeredWindow=*/true, rc);
    return hwnd != nullptr;
}

void DirectCompOverlayWnd::DestroySafe() {
    if (destroyed_) return;
    destroyed_ = true;
    callbacks_.on_destroyed = nullptr;  // Avoid re-entrancy back into caller
    if (GetHWND() && ::IsWindow(GetHWND())) {
        ::DestroyWindow(GetHWND());
    }
}

void DirectCompOverlayWnd::BuildRootContainer() {
    Init(GetHWND());
    root_box_ = new ui::Box(new OverlayNoOpLayout());
    // Alpha = 1/255 (visually invisible, yet hit-testable across the full video stage so
    // clicks, hovers, right-click menus, and wheel scrolling hit VideoTileOverlay cleanly).
    root_box_->SetBkColor(L"#01000000");
    root_box_->SetMouseEnabled(true);
    root_box_->SetMouseChildEnabled(true);
    root_box_->SetKeyboardEnabled(true);
    AttachDialog(root_box_);
}

LRESULT DirectCompOverlayWnd::HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_CREATE) {
        BuildRootContainer();
        return 0;
    }
    if (uMsg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (uMsg == WM_KEYDOWN) {
        if (callbacks_.on_key_down) {
            callbacks_.on_key_down(wParam);
            return 0;
        }
    }
    if (uMsg == WM_MOUSEWHEEL) {
        if (callbacks_.on_mouse_wheel) {
            callbacks_.on_mouse_wheel(static_cast<short>(HIWORD(wParam)));
            return 0;
        }
    }
    return __super::HandleMessage(uMsg, wParam, lParam);
}

void DirectCompOverlayWnd::OnFinalMessage(HWND hWnd) {
    destroyed_ = true;
    auto cb = std::move(callbacks_.on_destroyed);
    if (cb) cb();
    __super::OnFinalMessage(hWnd);
}

void DirectCompOverlayWnd::SyncOverlays(
    const std::vector<TilePlacement>& placements,
    const std::vector<VideoParticipantInfo>& participants,
    const std::unordered_map<std::string, VideoPixelFormat>& formats,
    const std::unordered_map<std::string, bool>& has_frames,
    const std::string& selected_user_id,
    const VideoTileOverlay::CustomBinder& custom_binder) {
    if (!root_box_ || destroyed_) return;

    const size_t needed = placements.size();
    while (overlay_pool_.size() < needed) {
        auto* tile = new VideoTileOverlay();
        tile->SetFloat(true);
        tile->SetActionCallback([this](const std::string& uid, VideoTileAction action) {
            if (callbacks_.on_action) callbacks_.on_action(uid, action);
        });
        tile->SetClickCallback([this](const std::string& uid) {
            if (callbacks_.on_click) callbacks_.on_click(uid);
        });
        tile->SetDoubleClickCallback([this](const std::string& uid) {
            if (callbacks_.on_double_click) callbacks_.on_double_click(uid);
        });
        tile->SetContextMenuCallback([this](const std::string& uid, POINT pt) {
            if (callbacks_.on_context_menu) callbacks_.on_context_menu(uid, pt);
        });
        root_box_->Add(tile);
        tile->BuildOverlayUi(template_xml_);
        overlay_pool_.push_back(tile);
    }

    for (size_t i = 0; i < overlay_pool_.size(); ++i) {
        VideoTileOverlay* tile = overlay_pool_[i];
        if (i < needed) {
            const auto& tp = placements[i];
            ui::UiRect local_rc(tp.rect.left, tp.rect.top, tp.rect.right, tp.rect.bottom);
            if (!tile->IsVisible()) tile->SetVisible(true);
            tile->SetBorderRound({static_cast<int>(tp.corner_radius), static_cast<int>(tp.corner_radius)});
            if (tile->GetPos() != local_rc) {
                tile->SetPos(local_rc);
            }
            const VideoParticipantInfo* info = nullptr;
            for (const auto& p : participants) {
                if (p.user_id == tp.user_id) { info = &p; break; }
            }
            if (info) {
                auto fit = formats.find(tp.user_id);
                auto hit = has_frames.find(tp.user_id);
                VideoPixelFormat fmt = (fit != formats.end()) ? fit->second : VideoPixelFormat::Unknown;
                bool has_frame = (hit != has_frames.end()) ? hit->second : false;
                tile->BindParticipant(*info, selected_user_id == tp.user_id, has_frame, fmt, custom_binder);
            }
        } else if (tile->IsVisible()) {
            tile->SetVisible(false);
        }
    }
}

VideoTileOverlay* DirectCompOverlayWnd::FindOverlayByUserId(const std::string& user_id) const {
    for (auto* tile : overlay_pool_) {
        if (tile && tile->IsVisible() && tile->UserId() == user_id) return tile;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Mode B: D3D11DirectCompPresenter
// ---------------------------------------------------------------------------

D3D11DirectCompPresenter::D3D11DirectCompPresenter(bool allow_warp_fallback)
    : allow_warp_fallback_(allow_warp_fallback) {}

bool D3D11DirectCompPresenter::LoadDCompRuntime() {
    if (dcomp_create_fn_) return true;
    static HMODULE dcomp_mod = LoadSystemModuleSafe(L"dcomp.dll");
    if (!dcomp_mod) {
        last_hr_ = HRESULT_FROM_WIN32(::GetLastError());
        return false;
    }
    dcomp_create_fn_ = reinterpret_cast<void*>(::GetProcAddress(dcomp_mod, "DCompositionCreateDevice"));
    if (!dcomp_create_fn_) {
        last_hr_ = E_NOINTERFACE;
        return false;
    }
    return true;
}

bool D3D11DirectCompPresenter::Initialize() {
    Reset();
    if (!LoadDCompRuntime()) return false;
    if (!compositor_.Initialize(allow_warp_fallback_)) {
        last_hr_ = compositor_.LastError();
        return false;
    }

    using DCompCreateDeviceFn = HRESULT(WINAPI*)(IDXGIDevice*, REFIID, void**);
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_dev;
    last_hr_ = compositor_.Device()->QueryInterface(__uuidof(IDXGIDevice),
                                                    reinterpret_cast<void**>(dxgi_dev.GetAddressOf()));
    if (FAILED(last_hr_) || !dxgi_dev) return false;

    auto create_fn = reinterpret_cast<DCompCreateDeviceFn>(dcomp_create_fn_);
    last_hr_ = create_fn(dxgi_dev.Get(), __uuidof(IDCompositionDevice),
                         reinterpret_cast<void**>(dcomp_device_.GetAddressOf()));
    if (FAILED(last_hr_) || !dcomp_device_) {
        Reset();
        return false;
    }
    return true;
}

void D3D11DirectCompPresenter::Reset() {
    if (overlay_wnd_) {
        auto* wnd = overlay_wnd_;
        overlay_wnd_ = nullptr;
        wnd->DestroySafe();
    }
    diag_staging_.Reset();
    diag_pixels_.clear();
    diag_w_ = diag_h_ = 0;

    if (dcomp_visual_) dcomp_visual_->SetContent(nullptr);
    if (dcomp_target_) dcomp_target_->SetRoot(nullptr);
    if (dcomp_device_) dcomp_device_->Commit();

    swap_chain_.Reset();
    dcomp_visual_.Reset();
    dcomp_target_.Reset();
    dcomp_device_.Reset();
    swap_w_ = swap_h_ = 0;

    if (surface_hwnd_ && ::IsWindow(surface_hwnd_)) {
        ::DestroyWindow(surface_hwnd_);
    }
    surface_hwnd_ = nullptr;
    host_hwnd_ = nullptr;
    last_visible_ = false;
    last_screen_rect_ = {0, 0, 0, 0};

    compositor_.Reset();
}

bool D3D11DirectCompPresenter::EnsureSurfaceWindow(HWND host_hwnd, const RECT& screen_rect) {
    if (surface_hwnd_ && ::IsWindow(surface_hwnd_)) return true;
    if (!EnsureSurfaceClassRegistered()) return false;

    const int w = (std::max)(1, static_cast<int>(screen_rect.right - screen_rect.left));
    const int h = (std::max)(1, static_cast<int>(screen_rect.bottom - screen_rect.top));

    const DWORD style = WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    const DWORD ex_style = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    surface_hwnd_ = ::CreateWindowExW(ex_style, kDCompSurfaceClassName, L"", style,
                                      screen_rect.left, screen_rect.top, w, h,
                                      host_hwnd, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    if (!surface_hwnd_) {
        last_hr_ = HRESULT_FROM_WIN32(::GetLastError());
        return false;
    }
    return true;
}

bool D3D11DirectCompPresenter::EnsureDCompPipeline(int width, int height) {
    if (!dcomp_device_ || !surface_hwnd_ || !compositor_.Device()) return false;
    if (swap_chain_ && dcomp_target_ && dcomp_visual_) {
        return ResizeSwapChainIfNeeded(width, height);
    }

    last_hr_ = dcomp_device_->CreateTargetForHwnd(surface_hwnd_, TRUE, dcomp_target_.GetAddressOf());
    if (FAILED(last_hr_)) return false;
    last_hr_ = dcomp_device_->CreateVisual(dcomp_visual_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_dev;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory2;
    last_hr_ = compositor_.Device()->QueryInterface(__uuidof(IDXGIDevice),
                                                    reinterpret_cast<void**>(dxgi_dev.GetAddressOf()));
    if (FAILED(last_hr_)) return false;
    last_hr_ = dxgi_dev->GetAdapter(adapter.GetAddressOf());
    if (FAILED(last_hr_)) return false;
    last_hr_ = adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(factory2.GetAddressOf()));
    if (FAILED(last_hr_)) return false;

    DXGI_SWAP_CHAIN_DESC1 scd = {};
    scd.Width = static_cast<UINT>((std::max)(1, width));
    scd.Height = static_cast<UINT>((std::max)(1, height));
    scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    last_hr_ = factory2->CreateSwapChainForComposition(compositor_.Device(), &scd, nullptr,
                                                       swap_chain_.GetAddressOf());
    if (FAILED(last_hr_) || !swap_chain_) return false;

    last_hr_ = dcomp_visual_->SetContent(swap_chain_.Get());
    if (FAILED(last_hr_)) return false;
    last_hr_ = dcomp_target_->SetRoot(dcomp_visual_.Get());
    if (FAILED(last_hr_)) return false;
    last_hr_ = dcomp_device_->Commit();
    if (FAILED(last_hr_)) return false;

    swap_w_ = static_cast<int>(scd.Width);
    swap_h_ = static_cast<int>(scd.Height);
    return true;
}

bool D3D11DirectCompPresenter::ResizeSwapChainIfNeeded(int width, int height) {
    if (!swap_chain_) return false;
    width = (std::max)(1, width);
    height = (std::max)(1, height);
    if (swap_w_ == width && swap_h_ == height) return true;

    last_hr_ = swap_chain_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height),
                                          DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(last_hr_)) return false;
    swap_w_ = width;
    swap_h_ = height;
    return true;
}

bool D3D11DirectCompPresenter::AttachHost(HWND host_hwnd,
                                          const RECT& stage_screen_rect,
                                          bool visible,
                                          DirectCompOverlayWnd::Callbacks overlay_callbacks,
                                          const std::wstring& overlay_template_xml) {
    if (!host_hwnd || !::IsWindow(host_hwnd)) return false;
    host_hwnd_ = host_hwnd;

    if (!EnsureSurfaceWindow(host_hwnd, stage_screen_rect)) return false;
    const int w = (std::max)(1, static_cast<int>(stage_screen_rect.right - stage_screen_rect.left));
    const int h = (std::max)(1, static_cast<int>(stage_screen_rect.bottom - stage_screen_rect.top));
    if (!EnsureDCompPipeline(w, h)) return false;

    if (!overlay_wnd_) {
        overlay_callbacks.on_destroyed = [this]() { overlay_wnd_ = nullptr; };
        overlay_wnd_ = new DirectCompOverlayWnd(std::move(overlay_callbacks), overlay_template_xml);
        if (!overlay_wnd_->CreateOwned(surface_hwnd_, stage_screen_rect)) {
            delete overlay_wnd_;
            overlay_wnd_ = nullptr;
            return false;
        }
    }

    SyncHostBounds(stage_screen_rect, visible);
    return true;
}

void D3D11DirectCompPresenter::SyncHostBounds(const RECT& stage_screen_rect, bool visible) {
    if (!surface_hwnd_ || !::IsWindow(surface_hwnd_)) return;

    const int w = static_cast<int>(stage_screen_rect.right - stage_screen_rect.left);
    const int h = static_cast<int>(stage_screen_rect.bottom - stage_screen_rect.top);
    const bool show = visible && w > 0 && h > 0 &&
                      host_hwnd_ && ::IsWindowVisible(host_hwnd_) && !::IsIconic(host_hwnd_);

    const bool rect_changed = !::EqualRect(&last_screen_rect_, &stage_screen_rect);
    const bool vis_changed = (last_visible_ != show);
    if (!rect_changed && !vis_changed) return;

    last_screen_rect_ = stage_screen_rect;
    last_visible_ = show;

    if (!show) {
        if (overlay_wnd_ && overlay_wnd_->GetHWND()) {
            ::ShowWindow(overlay_wnd_->GetHWND(), SW_HIDE);
        }
        ::ShowWindow(surface_hwnd_, SW_HIDE);
        return;
    }

    UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW;
    HDWP hdwp = ::BeginDeferWindowPos(overlay_wnd_ && overlay_wnd_->GetHWND() ? 2 : 1);
    if (hdwp) {
        hdwp = ::DeferWindowPos(hdwp, surface_hwnd_, nullptr,
                                stage_screen_rect.left, stage_screen_rect.top, w, h, flags);
        if (hdwp && overlay_wnd_ && overlay_wnd_->GetHWND()) {
            hdwp = ::DeferWindowPos(hdwp, overlay_wnd_->GetHWND(), nullptr,
                                    stage_screen_rect.left, stage_screen_rect.top, w, h, flags);
        }
        if (hdwp) ::EndDeferWindowPos(hdwp);
    } else {
        ::SetWindowPos(surface_hwnd_, nullptr, stage_screen_rect.left, stage_screen_rect.top, w, h, flags);
        if (overlay_wnd_ && overlay_wnd_->GetHWND()) {
            ::SetWindowPos(overlay_wnd_->GetHWND(), nullptr, stage_screen_rect.left, stage_screen_rect.top, w, h, flags);
        }
    }
}

void D3D11DirectCompPresenter::SyncOverlays(
    const std::vector<TilePlacement>& placements,
    const std::vector<VideoParticipantInfo>& participants,
    const std::unordered_map<std::string, VideoPixelFormat>& formats,
    const std::unordered_map<std::string, bool>& has_frames,
    const std::string& selected_user_id,
    const VideoTileOverlay::CustomBinder& custom_binder) {
    if (overlay_wnd_) {
        overlay_wnd_->SyncOverlays(placements, participants, formats, has_frames, selected_user_id, custom_binder);
    }
}

VideoTileOverlay* D3D11DirectCompPresenter::FindOverlayByUserId(const std::string& user_id) const {
    return overlay_wnd_ ? overlay_wnd_->FindOverlayByUserId(user_id) : nullptr;
}

void D3D11DirectCompPresenter::ReadbackDiagnosticSnapshot(ID3D11Texture2D* src_tex, int w, int h) {
    if (!src_tex || !compositor_.Device() || !compositor_.Context() || w <= 0 || h <= 0) return;
    if (!diag_staging_ || diag_w_ != w || diag_h_ != h) {
        diag_staging_.Reset();
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(compositor_.Device()->CreateTexture2D(&td, nullptr, diag_staging_.GetAddressOf()))) return;
        diag_w_ = w;
        diag_h_ = h;
    }

    ID3D11DeviceContext* ctx = compositor_.Context();
    ctx->CopyResource(diag_staging_.Get(), src_tex);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(ctx->Map(diag_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
    const size_t row_bytes = static_cast<size_t>(w) * 4;
    diag_pixels_.resize(row_bytes * static_cast<size_t>(h));
    const uint8_t* src = static_cast<const uint8_t*>(mapped.pData);
    for (int y = 0; y < h; ++y) {
        std::memcpy(diag_pixels_.data() + static_cast<size_t>(y) * row_bytes,
                    src + static_cast<size_t>(y) * mapped.RowPitch,
                    row_bytes);
    }
    ctx->Unmap(diag_staging_.Get(), 0);
}

bool D3D11DirectCompPresenter::Present(int canvas_w,
                                       int canvas_h,
                                       DWORD stage_bg_argb,
                                       const std::vector<CompositeTileInput>& tiles,
                                       bool force_sync_readback,
                                       double* out_composite_ms,
                                       double* out_readback_ms,
                                       bool* out_device_lost) {
    if (out_device_lost) *out_device_lost = false;
    if (!compositor_.IsInitialized() || canvas_w <= 0 || canvas_h <= 0) return false;
    if (surface_hwnd_ && !EnsureDCompPipeline(canvas_w, canvas_h)) return false;

    const auto t0 = SteadyClock::now();
    ShaderTextureSlot composed{};
    bool device_lost = false;
    if (!compositor_.Composite(canvas_w, canvas_h, stage_bg_argb, tiles, composed, &device_lost)) {
        if (out_device_lost) *out_device_lost = device_lost;
        last_hr_ = compositor_.LastError();
        return false;
    }
    if (!composed.IsValid()) return false;

    if (swap_chain_) {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> backbuf;
        last_hr_ = swap_chain_->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                          reinterpret_cast<void**>(backbuf.GetAddressOf()));
        if (FAILED(last_hr_) || !backbuf) {
            if (last_hr_ == DXGI_ERROR_DEVICE_REMOVED || last_hr_ == DXGI_ERROR_DEVICE_RESET) {
                if (out_device_lost) *out_device_lost = true;
            }
            return false;
        }
        compositor_.Context()->CopyResource(backbuf.Get(), composed.texture);
        last_hr_ = swap_chain_->Present(0, 0);
        if (FAILED(last_hr_)) {
            if (last_hr_ == DXGI_ERROR_DEVICE_REMOVED || last_hr_ == DXGI_ERROR_DEVICE_RESET) {
                if (out_device_lost) *out_device_lost = true;
            }
            return false;
        }
        if (dcomp_device_) {
            dcomp_device_->Commit();
        }
    }

    if (out_composite_ms) *out_composite_ms = ElapsedMs(t0);

    // Zero CPU readback on normal playback frames! Only perform optional diagnostic readback
    // when explicitly requested by self-test/snapshot verification.
    if (force_sync_readback) {
        const auto t1 = SteadyClock::now();
        ReadbackDiagnosticSnapshot(composed.texture, canvas_w, canvas_h);
        if (out_readback_ms) *out_readback_ms = ElapsedMs(t1);
    } else if (out_readback_ms) {
        *out_readback_ms = 0.0;
    }
    return true;
}

void D3D11DirectCompPresenter::Blit(ui::IRenderContext* target,
                                    const ui::UiRect& dest_rect,
                                    const ui::UiRect& clip_rect,
                                    bool /*stage_opaque*/) const {
    if (!target) return;
    ui::UiRect draw = dest_rect;
    draw.Intersect(clip_rect);
    if (draw.GetWidth() <= 0 || draw.GetHeight() <= 0) return;
    // DirectComposition presents the GPU surface directly on top of the host stage rect.
    target->DrawColor(draw, 0xFF0B0F17);
}

const uint8_t* D3D11DirectCompPresenter::GetComposedPixels(int* out_w, int* out_h, int* out_stride) const {
    if (diag_pixels_.empty() || diag_w_ <= 0 || diag_h_ <= 0) return nullptr;
    if (out_w) *out_w = diag_w_;
    if (out_h) *out_h = diag_h_;
    if (out_stride) *out_stride = diag_w_ * 4;
    return diag_pixels_.data();
}

}  // namespace nim_video
