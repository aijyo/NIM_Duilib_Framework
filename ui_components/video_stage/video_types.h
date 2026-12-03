#pragma once

#include <windows.h>
#include <d3d11.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nim_video {

// Pixel formats supported by the multi-stream compositor.
// Includes standard YUV/RGB plus alpha-plane and channel-packed formats
// matching AlgorithmsUI/source/visual_shaders/format_hlsl & i420_hlsl.
enum class VideoPixelFormat {
    Unknown = 0,
    I420,                // 3 planes: Y (W*H), U (W/2*H/2), V (W/2*H/2)
    I420A,               // 4 planes: Y, U, V, Alpha (W*H) + alpha_blend (format_hlsl/1)
    NV12,                // 2 planes: Y (W*H), UV interleaved (W/2*H/2, 2B/px) (format_hlsl/5)
    NV12A,               // 3 planes: Y, UV, Alpha (W*H) + alpha_blend (format_hlsl/4)
    NV21,                // 2 planes: Y (W*H), VU interleaved
    BGRA32,              // 1 plane: B,G,R,A 8-bit/ch
    RGBA32,              // 1 plane: R,G,B,A 8-bit/ch
    PackedYuvG_BR,       // 2 RGBA planes: t0.g = Y, t1.b = U, t1.r = V (format_hlsl/2)
    PackedYuvR_GA,       // 2 RGBA planes: t0.r = Y, t1.g = U, t1.a = V (format_hlsl/3)
    D3D11Texture2D,      // Native ID3D11Texture2D* (same device) or DXGI Shared HANDLE
};

enum class VideoColorSpace {
    BT601_Limited = 0,   // Matches i420_ps09 (studio swing 16..235)
    BT601_Full,          // Matches i420_ps00 & format_hlsl 1..5 (full swing 0..255)
    BT709_Limited,       // HD studio swing
    BT709_Full,          // HD full swing
};

enum class VideoScaleMode {
    AspectFit = 0,       // Preserve aspect ratio with letterbox/pillarbox
    AspectFill,          // Center-crop to fill tile completely
    Stretch,             // Fill tile ignoring aspect ratio
};

enum class VideoRotation {
    Deg0 = 0,
    Deg90 = 90,
    Deg180 = 180,
    Deg270 = 270,
};

enum class VideoLayoutMode {
    Grid = 0,            // Gallery / equal grid with pagination
    SpeakerFilmstrip,    // Primary speaker/pinned/screen-share + thumbnail strip
    Spotlight,           // Single full-stage primary + optional corner PiP
};

enum class VideoBackendPreference {
    Auto = 0,            // Prefer D3D11Offscreen (Mode A), auto-fallback to SoftwareCpu (Mode C)
    D3D11Offscreen,      // Explicitly request Mode A (single CompositeRT + async staging readback)
    D3D11DirectComp,     // Explicitly request Mode B (zero-readback Flip SwapChain + DirectComposition + synced Overlay)
    SoftwareCpu,         // Explicitly request Mode C (CPU software fallback)
};

enum class VideoBackendType {
    None = 0,
    D3D11Offscreen,      // Mode A: Single CompositeRT + double-buffered staging readback
    D3D11DirectComp,     // Mode B: Single CompositeRT -> Flip SwapChain + DirectComposition (zero readback)
    SoftwareCpu,         // Mode C: CPU YUV/RGB compositing fallback
};

// Built-in per-stream enhancement presets backed by AlgorithmsUI visual_shaders
// (and extensible via custom IVideoShaderPass chains).
enum class VideoEnhancePreset {
    None = 0,
    DccCompute2x,        // dcc_cs.cso / dcc_cs.hlsl: edge-directed 2x Y super-resolution
    DccPixel2x,          // dcc_vs + dcc_ps1 -> dcc_ps2 -> dcc_ps3: 3-pass pixel 2x upscaler
    CameraRaisr1x,       // camera_cs1.cso + camera_{small|large}1.bin: 1x learned sharpen
    CameraRaisr2x,       // camera_cs2.cso + camera_{small|large}2.bin: 2x learned SR
    CameraRaisr3x,       // camera_cs3.cso + camera_{small|large}3.bin: 3x learned SR
    ScreenRaisr2x,       // screen_cs.cso + screen.bin: 2x screen/text SR with anti-ringing
};

// Built-in post-composite shader presets applied to the whole composite texture.
enum class VideoPostEffectPreset {
    None = 0,
    UnsharpMask,         // Mild sharpening pass on the composed frame
    WarmCinema,          // Subtle warm color grading + vignette
    Grayscale,           // Monochrome preview
};

enum class VideoTileAction {
    ToggleMute = 0,
    TogglePin,
    ToggleMirror,
    CycleScaleMode,
    CycleEnhancePreset,
    OpenContextMenu,
    RemoveParticipant,
};

// Non-owning view passed into PushVideoFrame() from any decoder/RTC thread.
struct VideoFrameView {
    VideoPixelFormat format = VideoPixelFormat::Unknown;
    VideoColorSpace color_space = VideoColorSpace::BT601_Full;
    int width = 0;
    int height = 0;
    uint64_t timestamp_us = 0;

    // Up to 4 planes (Y, U/UV, V, Alpha).
    const uint8_t* planes[4] = {nullptr, nullptr, nullptr, nullptr};
    int strides[4] = {0, 0, 0, 0};

    // Optional alpha-plane fusion factor (0.0 = use alpha plane directly, 1.0 = force opaque;
    // matches format_hlsl/1 & format_hlsl/4: out_a = 1 - (1 - tex_a) * (1 - alpha_blend)).
    float alpha_blend = 0.0f;

    // For VideoPixelFormat::D3D11Texture2D:
    // Either provide a same-device ID3D11Texture2D* (AddRef'd internally during copy/bind)
    // OR a DXGI legacy/NT shared handle (shared_handle != nullptr).
    ID3D11Texture2D* d3d11_texture = nullptr;
    UINT d3d11_subresource = 0;
    HANDLE shared_handle = nullptr;
    bool is_nt_shared_handle = false;
    DXGI_FORMAT d3d11_format = DXGI_FORMAT_UNKNOWN;

    static VideoFrameView FromI420(const uint8_t* y, int y_stride,
                                   const uint8_t* u, int u_stride,
                                   const uint8_t* v, int v_stride,
                                   int w, int h,
                                   VideoColorSpace cs = VideoColorSpace::BT601_Full,
                                   uint64_t ts_us = 0) {
        VideoFrameView f;
        f.format = VideoPixelFormat::I420;
        f.color_space = cs;
        f.width = w;
        f.height = h;
        f.timestamp_us = ts_us;
        f.planes[0] = y; f.strides[0] = y_stride;
        f.planes[1] = u; f.strides[1] = u_stride;
        f.planes[2] = v; f.strides[2] = v_stride;
        return f;
    }

    static VideoFrameView FromI420A(const uint8_t* y, int y_stride,
                                    const uint8_t* u, int u_stride,
                                    const uint8_t* v, int v_stride,
                                    const uint8_t* a, int a_stride,
                                    int w, int h,
                                    float alpha_blend = 0.0f,
                                    VideoColorSpace cs = VideoColorSpace::BT601_Full,
                                    uint64_t ts_us = 0) {
        VideoFrameView f = FromI420(y, y_stride, u, u_stride, v, v_stride, w, h, cs, ts_us);
        f.format = VideoPixelFormat::I420A;
        f.planes[3] = a; f.strides[3] = a_stride;
        f.alpha_blend = alpha_blend;
        return f;
    }

    static VideoFrameView FromNV12(const uint8_t* y, int y_stride,
                                   const uint8_t* uv, int uv_stride,
                                   int w, int h,
                                   VideoColorSpace cs = VideoColorSpace::BT601_Full,
                                   uint64_t ts_us = 0) {
        VideoFrameView f;
        f.format = VideoPixelFormat::NV12;
        f.color_space = cs;
        f.width = w;
        f.height = h;
        f.timestamp_us = ts_us;
        f.planes[0] = y;  f.strides[0] = y_stride;
        f.planes[1] = uv; f.strides[1] = uv_stride;
        return f;
    }

    static VideoFrameView FromNV12A(const uint8_t* y, int y_stride,
                                    const uint8_t* uv, int uv_stride,
                                    const uint8_t* a, int a_stride,
                                    int w, int h,
                                    float alpha_blend = 0.0f,
                                    VideoColorSpace cs = VideoColorSpace::BT601_Full,
                                    uint64_t ts_us = 0) {
        VideoFrameView f = FromNV12(y, y_stride, uv, uv_stride, w, h, cs, ts_us);
        f.format = VideoPixelFormat::NV12A;
        f.planes[2] = a; f.strides[2] = a_stride;
        f.alpha_blend = alpha_blend;
        return f;
    }

    static VideoFrameView FromNV21(const uint8_t* y, int y_stride,
                                   const uint8_t* vu, int vu_stride,
                                   int w, int h,
                                   VideoColorSpace cs = VideoColorSpace::BT601_Full,
                                   uint64_t ts_us = 0) {
        VideoFrameView f = FromNV12(y, y_stride, vu, vu_stride, w, h, cs, ts_us);
        f.format = VideoPixelFormat::NV21;
        return f;
    }

    static VideoFrameView FromBGRA32(const uint8_t* bgra, int stride,
                                     int w, int h, uint64_t ts_us = 0) {
        VideoFrameView f;
        f.format = VideoPixelFormat::BGRA32;
        f.width = w;
        f.height = h;
        f.timestamp_us = ts_us;
        f.planes[0] = bgra;
        f.strides[0] = stride;
        return f;
    }

    static VideoFrameView FromRGBA32(const uint8_t* rgba, int stride,
                                     int w, int h, uint64_t ts_us = 0) {
        VideoFrameView f = FromBGRA32(rgba, stride, w, h, ts_us);
        f.format = VideoPixelFormat::RGBA32;
        return f;
    }

    static VideoFrameView FromD3D11Texture(ID3D11Texture2D* tex, int w, int h,
                                           UINT subresource = 0,
                                           VideoColorSpace cs = VideoColorSpace::BT709_Limited,
                                           uint64_t ts_us = 0) {
        VideoFrameView f;
        f.format = VideoPixelFormat::D3D11Texture2D;
        f.color_space = cs;
        f.width = w;
        f.height = h;
        f.timestamp_us = ts_us;
        f.d3d11_texture = tex;
        f.d3d11_subresource = subresource;
        return f;
    }

    static VideoFrameView FromSharedHandle(HANDLE shared_handle, int w, int h,
                                           bool is_nt_handle = false,
                                           VideoColorSpace cs = VideoColorSpace::BT709_Limited,
                                           uint64_t ts_us = 0) {
        VideoFrameView f;
        f.format = VideoPixelFormat::D3D11Texture2D;
        f.color_space = cs;
        f.width = w;
        f.height = h;
        f.timestamp_us = ts_us;
        f.shared_handle = shared_handle;
        f.is_nt_shared_handle = is_nt_handle;
        return f;
    }
};

struct VideoParticipantInfo {
    std::string user_id;
    std::wstring display_name;
    bool audio_muted = false;
    bool video_enabled = true;
    bool is_speaking = false;
    bool is_pinned = false;
    bool is_screen_share = false;
    bool is_local_self = false;
    float audio_level = 0.0f;  // 0.0 .. 1.0
    VideoScaleMode scale_mode = VideoScaleMode::AspectFit;
    bool mirror = false;
    VideoRotation rotation = VideoRotation::Deg0;
    float corner_radius = -1.0f;  // < 0 inherits stage default
    VideoEnhancePreset enhance_preset = VideoEnhancePreset::None;
    bool use_large_raisr_weights = false;
    DWORD placeholder_color = 0xFF1F2633;  // ARGB
};

struct VideoMenuItem {
    std::string id;
    std::wstring text;
    bool checked = false;
    bool enabled = true;
    bool separator = false;
    std::function<void()> on_click;
};

struct VideoStageStats {
    VideoBackendType actual_backend = VideoBackendType::None;
    std::wstring adapter_name;
    double composite_fps = 0.0;
    double last_composite_ms = 0.0;
    double last_readback_ms = 0.0;
    int canvas_width = 0;
    int canvas_height = 0;
    int visible_tile_count = 0;
    int total_participant_count = 0;
    uint64_t composite_frame_count = 0;
    uint32_t device_recovery_count = 0;
    HRESULT last_gpu_hr = S_OK;
    std::wstring active_shader_summary;
};

inline const wchar_t* VideoEnhancePresetName(VideoEnhancePreset preset) {
    switch (preset) {
    case VideoEnhancePreset::None: return L"Off";
    case VideoEnhancePreset::DccCompute2x: return L"DCC CS 2x";
    case VideoEnhancePreset::DccPixel2x: return L"DCC PS 2x";
    case VideoEnhancePreset::CameraRaisr1x: return L"Camera RAISR 1x";
    case VideoEnhancePreset::CameraRaisr2x: return L"Camera RAISR 2x";
    case VideoEnhancePreset::CameraRaisr3x: return L"Camera RAISR 3x";
    case VideoEnhancePreset::ScreenRaisr2x: return L"Screen RAISR 2x";
    }
    return L"Off";
}

inline const wchar_t* VideoPostEffectPresetName(VideoPostEffectPreset preset) {
    switch (preset) {
    case VideoPostEffectPreset::None: return L"None";
    case VideoPostEffectPreset::UnsharpMask: return L"Unsharp Mask";
    case VideoPostEffectPreset::WarmCinema: return L"Warm Cinema";
    case VideoPostEffectPreset::Grayscale: return L"Grayscale";
    }
    return L"None";
}

inline const wchar_t* VideoPixelFormatName(VideoPixelFormat fmt) {
    switch (fmt) {
    case VideoPixelFormat::I420: return L"I420";
    case VideoPixelFormat::I420A: return L"I420A";
    case VideoPixelFormat::NV12: return L"NV12";
    case VideoPixelFormat::NV12A: return L"NV12A";
    case VideoPixelFormat::NV21: return L"NV21";
    case VideoPixelFormat::BGRA32: return L"BGRA32";
    case VideoPixelFormat::RGBA32: return L"RGBA32";
    case VideoPixelFormat::PackedYuvG_BR: return L"PackedYuv(G/BR)";
    case VideoPixelFormat::PackedYuvR_GA: return L"PackedYuv(R/GA)";
    case VideoPixelFormat::D3D11Texture2D: return L"D3D11Tex";
    case VideoPixelFormat::Unknown: break;
    }
    return L"Unknown";
}

}  // namespace nim_video
