#include "video_presenter.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace nim_video {
namespace {

using SteadyClock = std::chrono::steady_clock;

inline double ElapsedMs(SteadyClock::time_point start) {
    return std::chrono::duration<double, std::milli>(SteadyClock::now() - start).count();
}

inline uint8_t ClampByte(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

struct YuvCoeffsInt {
    int y_off;
    int cy;
    int cr_r;
    int cb_g;
    int cr_g;
    int cb_b;
};

inline YuvCoeffsInt GetYuvCoeffs(VideoColorSpace cs) {
    // 10-bit fixed point (scale = 1024)
    switch (cs) {
    case VideoColorSpace::BT601_Limited:
        return {16, 1192, 1634, -401, -833, 2065};
    case VideoColorSpace::BT601_Full:
        return {0, 1024, 1436, -352, -731, 1815};
    case VideoColorSpace::BT709_Limited:
        return {16, 1192, 1836, -218, -546, 2163};
    case VideoColorSpace::BT709_Full:
    default:
        return {0, 1024, 1613, -192, -479, 1900};
    }
}

inline void YuvToRgbCpuFast(uint8_t y_u8, uint8_t u_u8, uint8_t v_u8, const YuvCoeffsInt& c,
                            uint8_t& out_r, uint8_t& out_g, uint8_t& out_b) {
    const int y = (static_cast<int>(y_u8) - c.y_off) * c.cy + 512;
    const int cb = static_cast<int>(u_u8) - 128;
    const int cr = static_cast<int>(v_u8) - 128;
    out_r = ClampByte((y + c.cr_r * cr) >> 10);
    out_g = ClampByte((y + c.cb_g * cb + c.cr_g * cr) >> 10);
    out_b = ClampByte((y + c.cb_b * cb) >> 10);
}

inline float RoundedRectCoverageCpu(float px, float py, float w, float h, float radius) {
    const float r = (std::min)(radius, (std::min)(w, h) * 0.5f);
    if (r <= 0.5f) return 1.0f;
    const float hx = w * 0.5f;
    const float hy = h * 0.5f;
    const float qx = std::fabs(px - hx) - (hx - r);
    const float qy = std::fabs(py - hy) - (hy - r);
    const float mx = (std::max)(qx, 0.0f);
    const float my = (std::max)(qy, 0.0f);
    const float dist = std::sqrt(mx * mx + my * my) + (std::min)((std::max)(qx, qy), 0.0f) - r;
    const float cov = 0.5f - dist;
    return cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
}

inline uint32_t PackPremulBgra(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const uint32_t pr = (static_cast<uint32_t>(r) * a + 127u) / 255u;
    const uint32_t pg = (static_cast<uint32_t>(g) * a + 127u) / 255u;
    const uint32_t pb = (static_cast<uint32_t>(b) * a + 127u) / 255u;
    return (static_cast<uint32_t>(a) << 24) | (pr << 16) | (pg << 8) | pb;
}

inline uint32_t BlendPremulOver(uint32_t dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (sa == 255) return PackPremulBgra(sr, sg, sb, 255);
    if (sa == 0) return dst;
    const uint32_t inv = 255u - sa;
    const uint32_t db = dst & 0xFF;
    const uint32_t dg = (dst >> 8) & 0xFF;
    const uint32_t dr = (dst >> 16) & 0xFF;
    const uint32_t da = (dst >> 24) & 0xFF;
    const uint32_t out_b = (static_cast<uint32_t>(sb) * sa + db * inv + 127u) / 255u;
    const uint32_t out_g = (static_cast<uint32_t>(sg) * sa + dg * inv + 127u) / 255u;
    const uint32_t out_r = (static_cast<uint32_t>(sr) * sa + dr * inv + 127u) / 255u;
    const uint32_t out_a = sa + (da * inv + 127u) / 255u;
    return (out_a << 24) | (out_r << 16) | (out_g << 8) | out_b;
}

}  // namespace

// ---------------------------------------------------------------------------
// PremulDibSurface
// ---------------------------------------------------------------------------

bool PremulDibSurface::Resize(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    if (IsValid() && width_ == width && height_ == height) return true;
    Reset();

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;  // Top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    bitmap_ = ::CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap_ || !bits) {
        Reset();
        return false;
    }

    dc_ = ::CreateCompatibleDC(nullptr);
    if (!dc_) {
        Reset();
        return false;
    }
    old_bitmap_ = ::SelectObject(dc_, bitmap_);
    pixels_ = static_cast<uint8_t*>(bits);
    width_ = width;
    height_ = height;
    return true;
}

void PremulDibSurface::Reset() {
    if (dc_) {
        if (old_bitmap_) {
            ::SelectObject(dc_, old_bitmap_);
            old_bitmap_ = nullptr;
        }
        ::DeleteDC(dc_);
        dc_ = nullptr;
    }
    if (bitmap_) {
        ::DeleteObject(bitmap_);
        bitmap_ = nullptr;
    }
    pixels_ = nullptr;
    width_ = height_ = 0;
}

void PremulDibSurface::BlitTo(ui::IRenderContext* target,
                              const ui::UiRect& dest_rect,
                              const ui::UiRect& clip_rect,
                              bool opaque) const {
    if (!target || !IsValid()) return;
    ui::UiRect draw = dest_rect;
    draw.Intersect(clip_rect);
    if (draw.GetWidth() <= 0 || draw.GetHeight() <= 0) return;

    const int src_x = draw.left - dest_rect.left;
    const int src_y = draw.top - dest_rect.top;
    const int w = (std::min)(draw.GetWidth(), width_ - src_x);
    const int h = (std::min)(draw.GetHeight(), height_ - src_y);
    if (w <= 0 || h <= 0) return;

    if (opaque) {
        target->BitBlt(draw.left, draw.top, w, h, dc_, src_x, src_y, SRCCOPY);
    } else {
        target->AlphaBlend(draw.left, draw.top, w, h, dc_, src_x, src_y, w, h, 255);
    }
}

// ---------------------------------------------------------------------------
// Mode A: D3D11OffscreenDuilibPresenter
// ---------------------------------------------------------------------------

D3D11OffscreenDuilibPresenter::D3D11OffscreenDuilibPresenter(bool allow_warp_fallback)
    : allow_warp_fallback_(allow_warp_fallback) {}

bool D3D11OffscreenDuilibPresenter::Initialize() {
    Reset();
    return compositor_.Initialize(allow_warp_fallback_);
}

void D3D11OffscreenDuilibPresenter::Reset() {
    staging_[0].Reset();
    staging_[1].Reset();
    staging_w_ = staging_h_ = 0;
    write_index_ = 0;
    has_previous_frame_ = false;
    dib_.Reset();
    compositor_.Reset();
}

bool D3D11OffscreenDuilibPresenter::EnsureStagingTextures(int width, int height) {
    if (staging_[0] && staging_[1] && staging_w_ == width && staging_h_ == height) return true;
    staging_[0].Reset();
    staging_[1].Reset();
    has_previous_frame_ = false;
    write_index_ = 0;

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    for (int i = 0; i < 2; ++i) {
        if (FAILED(compositor_.Device()->CreateTexture2D(&td, nullptr, staging_[i].GetAddressOf()))) {
            staging_[0].Reset();
            staging_[1].Reset();
            return false;
        }
    }
    staging_w_ = width;
    staging_h_ = height;
    return true;
}

bool D3D11OffscreenDuilibPresenter::Present(int canvas_w,
                                            int canvas_h,
                                            DWORD stage_bg_argb,
                                            const std::vector<CompositeTileInput>& tiles,
                                            bool force_sync_readback,
                                            double* out_composite_ms,
                                            double* out_readback_ms,
                                            bool* out_device_lost) {
    if (out_device_lost) *out_device_lost = false;
    if (!compositor_.IsInitialized() || canvas_w <= 0 || canvas_h <= 0) return false;
    if (!dib_.Resize(canvas_w, canvas_h)) return false;

    const auto t0 = SteadyClock::now();
    ShaderTextureSlot composed{};
    bool device_lost = false;
    if (!compositor_.Composite(canvas_w, canvas_h, stage_bg_argb, tiles, composed, &device_lost)) {
        if (out_device_lost) *out_device_lost = device_lost;
        return false;
    }
    if (!composed.IsValid() || composed.width != canvas_w || composed.height != canvas_h) return false;
    if (out_composite_ms) *out_composite_ms = ElapsedMs(t0);

    if (!EnsureStagingTextures(canvas_w, canvas_h)) return false;

    const auto t1 = SteadyClock::now();
    ID3D11DeviceContext* ctx = compositor_.Context();
    ctx->CopyResource(staging_[write_index_].Get(), composed.texture);

    // Ping-pong async readback: read the previously completed staging texture in steady state
    // to eliminate GPU pipeline stalls; on first frame / resize / sync test, read immediately.
    const int read_index = (has_previous_frame_ && !force_sync_readback) ? (1 - write_index_) : write_index_;

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    HRESULT hr = ctx->Map(staging_[read_index].Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            if (out_device_lost) *out_device_lost = true;
        }
        return false;
    }

    ::GdiFlush();
    const uint8_t* src = static_cast<const uint8_t*>(mapped.pData);
    uint8_t* dst = dib_.Pixels();
    const size_t row_bytes = static_cast<size_t>(canvas_w) * 4;
    if (mapped.RowPitch == row_bytes) {
        std::memcpy(dst, src, row_bytes * static_cast<size_t>(canvas_h));
    } else {
        for (int y = 0; y < canvas_h; ++y) {
            std::memcpy(dst + static_cast<size_t>(y) * row_bytes,
                        src + static_cast<size_t>(y) * mapped.RowPitch,
                        row_bytes);
        }
    }
    ctx->Unmap(staging_[read_index].Get(), 0);

    write_index_ = 1 - write_index_;
    has_previous_frame_ = true;
    if (out_readback_ms) *out_readback_ms = ElapsedMs(t1);
    return true;
}

void D3D11OffscreenDuilibPresenter::Blit(ui::IRenderContext* target,
                                         const ui::UiRect& dest_rect,
                                         const ui::UiRect& clip_rect,
                                         bool stage_opaque) const {
    dib_.BlitTo(target, dest_rect, clip_rect, stage_opaque);
}

const uint8_t* D3D11OffscreenDuilibPresenter::GetComposedPixels(int* out_w, int* out_h, int* out_stride) const {
    if (!dib_.IsValid()) return nullptr;
    if (out_w) *out_w = dib_.Width();
    if (out_h) *out_h = dib_.Height();
    if (out_stride) *out_stride = dib_.Stride();
    return dib_.Pixels();
}

// ---------------------------------------------------------------------------
// Mode C: SoftwareCpuPresenter
// ---------------------------------------------------------------------------

bool SoftwareCpuPresenter::Present(int canvas_w,
                                   int canvas_h,
                                   DWORD stage_bg_argb,
                                   const std::vector<CompositeTileInput>& tiles,
                                   bool /*force_sync_readback*/,
                                   double* out_composite_ms,
                                   double* out_readback_ms,
                                   bool* out_device_lost) {
    if (out_device_lost) *out_device_lost = false;
    if (canvas_w <= 0 || canvas_h <= 0 || !dib_.Resize(canvas_w, canvas_h)) return false;

    const auto t0 = SteadyClock::now();
    ::GdiFlush();

    uint32_t* canvas = reinterpret_cast<uint32_t*>(dib_.Pixels());
    const uint8_t bg_a = static_cast<uint8_t>((stage_bg_argb >> 24) & 0xFF);
    const uint8_t bg_r = static_cast<uint8_t>((stage_bg_argb >> 16) & 0xFF);
    const uint8_t bg_g = static_cast<uint8_t>((stage_bg_argb >> 8) & 0xFF);
    const uint8_t bg_b = static_cast<uint8_t>(stage_bg_argb & 0xFF);
    const uint32_t bg_packed = PackPremulBgra(bg_r, bg_g, bg_b, bg_a);
    std::fill_n(canvas, static_cast<size_t>(canvas_w) * static_cast<size_t>(canvas_h), bg_packed);

    for (const auto& tile : tiles) {
        const int x0 = (std::max)(0, static_cast<int>(tile.rect.left));
        const int y0 = (std::max)(0, static_cast<int>(tile.rect.top));
        const int x1 = (std::min)(canvas_w, static_cast<int>(tile.rect.right));
        const int y1 = (std::min)(canvas_h, static_cast<int>(tile.rect.bottom));
        const int tw = static_cast<int>(tile.rect.right - tile.rect.left);
        const int th = static_cast<int>(tile.rect.bottom - tile.rect.top);
        if (x0 >= x1 || y0 >= y1 || tw <= 0 || th <= 0) continue;

        const uint8_t ph_a = static_cast<uint8_t>((tile.placeholder_color >> 24) & 0xFF);
        const uint8_t ph_r = static_cast<uint8_t>((tile.placeholder_color >> 16) & 0xFF);
        const uint8_t ph_g = static_cast<uint8_t>((tile.placeholder_color >> 8) & 0xFF);
        const uint8_t ph_b = static_cast<uint8_t>(tile.placeholder_color & 0xFF);

        const VideoFrameBuffer* f = (tile.video_enabled && tile.frame && tile.frame->IsValid() &&
                                     tile.frame->format != VideoPixelFormat::D3D11Texture2D)
                                        ? tile.frame
                                        : nullptr;

        float uv_sx = 1.0f, uv_sy = 1.0f, uv_ox = 0.0f, uv_oy = 0.0f;
        if (f) {
            int sw = f->width, sh = f->height;
            if (tile.rotation == VideoRotation::Deg90 || tile.rotation == VideoRotation::Deg270) {
                std::swap(sw, sh);
            }
            if (tile.scale_mode != VideoScaleMode::Stretch && sw > 0 && sh > 0) {
                const float sa = static_cast<float>(sw) / static_cast<float>(sh);
                const float da = static_cast<float>(tw) / static_cast<float>(th);
                if (tile.scale_mode == VideoScaleMode::AspectFit) {
                    if (da > sa) uv_sx = da / sa;
                    else uv_sy = sa / da;
                } else {
                    if (da > sa) uv_sy = sa / da;
                    else uv_sx = da / sa;
                }
                uv_ox = (1.0f - uv_sx) * 0.5f;
                uv_oy = (1.0f - uv_sy) * 0.5f;
            }
        }

        const int rot = (static_cast<int>(tile.rotation) / 90) & 3;
        const int cw = f ? (f->width + 1) / 2 : 0;
        const int ch = f ? (f->height + 1) / 2 : 0;
        const float ftw = static_cast<float>(tw);
        const float fth = static_cast<float>(th);
        const float inv_tw = 1.0f / ftw;
        const float inv_th = 1.0f / fth;
        const float r_eff = (std::min)(tile.corner_radius, (std::min)(ftw, fth) * 0.5f);
        const bool has_round = (r_eff > 0.5f);
        const float corner_margin = r_eff + 1.0f;
        const YuvCoeffsInt yuv_c = f ? GetYuvCoeffs(f->color_space) : YuvCoeffsInt{};
        const uint32_t ph_opaque = (ph_a == 255) ? (0xFF000000u | (static_cast<uint32_t>(ph_r) << 16) |
                                                    (static_cast<uint32_t>(ph_g) << 8) | ph_b)
                                                 : PackPremulBgra(ph_r, ph_g, ph_b, ph_a);

        for (int py = y0; py < y1; ++py) {
            const float ly = static_cast<float>(py - tile.rect.top) + 0.5f;
            const float v_norm = ly * inv_th;
            const bool in_corner_y = has_round && (ly < corner_margin || ly > fth - corner_margin);
            uint32_t* row = canvas + static_cast<size_t>(py) * canvas_w;

            // Precompute placeholder row color once per scanline when no video frame is present.
            uint8_t grad_r = ph_r, grad_g = ph_g, grad_b = ph_b;
            if (!f) {
                const float grad = 1.06f - 0.16f * v_norm;
                grad_r = ClampByte(static_cast<int>(ph_r * grad));
                grad_g = ClampByte(static_cast<int>(ph_g * grad));
                grad_b = ClampByte(static_cast<int>(ph_b * grad));
            }
            const uint32_t grad_packed = (ph_a == 255)
                ? (0xFF000000u | (static_cast<uint32_t>(grad_r) << 16) | (static_cast<uint32_t>(grad_g) << 8) | grad_b)
                : PackPremulBgra(grad_r, grad_g, grad_b, ph_a);

            const float sv_base = v_norm * uv_sy + uv_oy;

            for (int px = x0; px < x1; ++px) {
                const float lx = static_cast<float>(px - tile.rect.left) + 0.5f;
                float cov = 1.0f;
                if (in_corner_y && (lx < corner_margin || lx > ftw - corner_margin)) {
                    cov = RoundedRectCoverageCpu(lx, ly, ftw, fth, r_eff);
                    if (cov <= 0.001f) continue;
                }

                uint8_t r = grad_r, g = grad_g, b = grad_b, a = ph_a;
                if (f) {
                    float su = (lx * inv_tw) * uv_sx + uv_ox;
                    float sv = sv_base;
                    if (su >= 0.0f && su <= 1.0f && sv >= 0.0f && sv <= 1.0f) {
                        if (tile.mirror) su = 1.0f - su;
                        if (rot != 0) {
                            if (rot == 1) { float t = su; su = sv; sv = 1.0f - t; }
                            else if (rot == 2) { su = 1.0f - su; sv = 1.0f - sv; }
                            else { float t = su; su = 1.0f - sv; sv = t; }
                        }

                        const int sx = (std::min)(f->width - 1, (std::max)(0, static_cast<int>(su * f->width)));
                        const int sy = (std::min)(f->height - 1, (std::max)(0, static_cast<int>(sv * f->height)));
                        const int csx = (std::min)(cw - 1, sx >> 1);
                        const int csy = (std::min)(ch - 1, sy >> 1);

                        uint8_t va = 255;
                        switch (f->format) {
                        case VideoPixelFormat::I420:
                        case VideoPixelFormat::I420A: {
                            uint8_t yv = f->planes[0][static_cast<size_t>(sy) * f->strides[0] + sx];
                            uint8_t uv = f->planes[1][static_cast<size_t>(csy) * f->strides[1] + csx];
                            uint8_t vv = f->planes[2][static_cast<size_t>(csy) * f->strides[2] + csx];
                            YuvToRgbCpuFast(yv, uv, vv, yuv_c, r, g, b);
                            if (f->format == VideoPixelFormat::I420A) {
                                float at = f->planes[3][static_cast<size_t>(sy) * f->strides[3] + sx] * (1.0f / 255.0f);
                                float fused = 1.0f - (1.0f - at) * (1.0f - f->alpha_blend);
                                va = ClampByte(static_cast<int>(fused * 255.0f + 0.5f));
                            }
                            break;
                        }
                        case VideoPixelFormat::NV12:
                        case VideoPixelFormat::NV12A:
                        case VideoPixelFormat::NV21: {
                            uint8_t yv = f->planes[0][static_cast<size_t>(sy) * f->strides[0] + sx];
                            const uint8_t* chp = f->planes[1].data() + static_cast<size_t>(csy) * f->strides[1] + csx * 2;
                            uint8_t uv = (f->format == VideoPixelFormat::NV21) ? chp[1] : chp[0];
                            uint8_t vv = (f->format == VideoPixelFormat::NV21) ? chp[0] : chp[1];
                            YuvToRgbCpuFast(yv, uv, vv, yuv_c, r, g, b);
                            if (f->format == VideoPixelFormat::NV12A) {
                                float at = f->planes[2][static_cast<size_t>(sy) * f->strides[2] + sx] * (1.0f / 255.0f);
                                float fused = 1.0f - (1.0f - at) * (1.0f - f->alpha_blend);
                                va = ClampByte(static_cast<int>(fused * 255.0f + 0.5f));
                            }
                            break;
                        }
                        case VideoPixelFormat::BGRA32: {
                            const uint8_t* p = f->planes[0].data() + static_cast<size_t>(sy) * f->strides[0] + sx * 4;
                            b = p[0]; g = p[1]; r = p[2]; va = p[3];
                            break;
                        }
                        case VideoPixelFormat::RGBA32: {
                            const uint8_t* p = f->planes[0].data() + static_cast<size_t>(sy) * f->strides[0] + sx * 4;
                            r = p[0]; g = p[1]; b = p[2]; va = p[3];
                            break;
                        }
                        case VideoPixelFormat::PackedYuvG_BR: {
                            const uint8_t* p0 = f->planes[0].data() + static_cast<size_t>(sy) * f->strides[0] + sx * 4;
                            const uint8_t* p1 = f->planes[1].data() + static_cast<size_t>(csy) * f->strides[1] + csx * 4;
                            YuvToRgbCpuFast(p0[1], p1[2], p1[0], yuv_c, r, g, b);
                            break;
                        }
                        case VideoPixelFormat::PackedYuvR_GA: {
                            const uint8_t* p0 = f->planes[0].data() + static_cast<size_t>(sy) * f->strides[0] + sx * 4;
                            const uint8_t* p1 = f->planes[1].data() + static_cast<size_t>(csy) * f->strides[1] + csx * 4;
                            YuvToRgbCpuFast(p0[0], p1[1], p1[3], yuv_c, r, g, b);
                            break;
                        }
                        default:
                            break;
                        }

                        if (va < 255) {
                            const uint32_t inv = 255u - va;
                            r = static_cast<uint8_t>((r * va + ph_r * inv + 127u) / 255u);
                            g = static_cast<uint8_t>((g * va + ph_g * inv + 127u) / 255u);
                            b = static_cast<uint8_t>((b * va + ph_b * inv + 127u) / 255u);
                        }
                        if (cov >= 0.999f) {
                            row[px] = 0xFF000000u | (static_cast<uint32_t>(r) << 16) |
                                      (static_cast<uint32_t>(g) << 8) | b;
                            continue;
                        }
                        a = 255;
                    } else if (cov >= 0.999f && ph_a == 255) {
                        row[px] = ph_opaque;
                        continue;
                    } else {
                        r = ph_r; g = ph_g; b = ph_b;
                    }
                } else if (cov >= 0.999f && ph_a == 255) {
                    row[px] = grad_packed;
                    continue;
                }

                const uint8_t final_a = ClampByte(static_cast<int>(a * cov + 0.5f));
                row[px] = BlendPremulOver(row[px], r, g, b, final_a);
            }
        }
    }

    if (out_composite_ms) *out_composite_ms = ElapsedMs(t0);
    if (out_readback_ms) *out_readback_ms = 0.0;
    return true;
}

void SoftwareCpuPresenter::Blit(ui::IRenderContext* target,
                                const ui::UiRect& dest_rect,
                                const ui::UiRect& clip_rect,
                                bool stage_opaque) const {
    dib_.BlitTo(target, dest_rect, clip_rect, stage_opaque);
}

const uint8_t* SoftwareCpuPresenter::GetComposedPixels(int* out_w, int* out_h, int* out_stride) const {
    if (!dib_.IsValid()) return nullptr;
    if (out_w) *out_w = dib_.Width();
    if (out_h) *out_h = dib_.Height();
    if (out_stride) *out_stride = dib_.Stride();
    return dib_.Pixels();
}

}  // namespace nim_video
