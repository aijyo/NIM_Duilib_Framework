#pragma once

#include "duilib/UIlib.h"
#include "video_d3d11_compositor.h"
#include "video_types.h"
#include <wrl/client.h>
#include <memory>
#include <string>
#include <vector>

namespace nim_video {

// Pluggable presentation backend interface.
// Mode A: D3D11OffscreenDuilibPresenter (single CompositeRT + double-buffered staging readback)
// Mode B: (Reserved for future DirectComposition zero-readback presenter)
// Mode C: SoftwareCpuPresenter (pure CPU fallback)
class IVideoPresenter {
public:
    virtual ~IVideoPresenter() = default;

    virtual VideoBackendType BackendType() const = 0;
    virtual std::wstring AdapterName() const = 0;
    virtual HRESULT LastError() const { return S_OK; }

    virtual bool Initialize() = 0;
    virtual void Reset() = 0;

    virtual void SetShaderAssetDirectory(const std::wstring&) {}
    virtual void SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline>) {}
    virtual void PruneStreams(const std::vector<std::string>&) {}
    virtual ID3D11Device* GetD3D11Device() const { return nullptr; }

    // Composites all visible tiles into the presenter's backing surface.
    virtual bool Present(int canvas_w,
                         int canvas_h,
                         DWORD stage_bg_argb,
                         const std::vector<CompositeTileInput>& tiles,
                         bool force_sync_readback,
                         double* out_composite_ms,
                         double* out_readback_ms,
                         bool* out_device_lost) = 0;

    // Blits the backing surface onto Duilib's IRenderContext inside Paint().
    virtual void Blit(ui::IRenderContext* target,
                      const ui::UiRect& dest_rect,
                      const ui::UiRect& clip_rect,
                      bool stage_opaque) const = 0;

    // Optional read access to the composed 32-bit premultiplied BGRA pixels (for verification/snapshots).
    virtual const uint8_t* GetComposedPixels(int* out_w, int* out_h, int* out_stride) const = 0;
    virtual std::wstring DescribeActiveShaders(const std::vector<CompositeTileInput>& tiles) const = 0;
};

// Shared 32-bit top-down premultiplied BGRA DIB helper used by Mode A & Mode C.
class PremulDibSurface {
public:
    PremulDibSurface() = default;
    ~PremulDibSurface() { Reset(); }
    PremulDibSurface(const PremulDibSurface&) = delete;
    PremulDibSurface& operator=(const PremulDibSurface&) = delete;

    bool Resize(int width, int height);
    void Reset();

    HDC Dc() const { return dc_; }
    uint8_t* Pixels() const { return pixels_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    int Stride() const { return width_ * 4; }
    bool IsValid() const { return dc_ != nullptr && pixels_ != nullptr && width_ > 0 && height_ > 0; }

    void BlitTo(ui::IRenderContext* target,
                const ui::UiRect& dest_rect,
                const ui::UiRect& clip_rect,
                bool opaque) const;

private:
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_bitmap_ = nullptr;
    uint8_t* pixels_ = nullptr;
    int width_ = 0;
    int height_ = 0;
};

// Mode A: D3D11 single-texture GPU compositor + double-buffered staging async readback into Duilib DIB.
class D3D11OffscreenDuilibPresenter : public IVideoPresenter {
public:
    explicit D3D11OffscreenDuilibPresenter(bool allow_warp_fallback = true);
    ~D3D11OffscreenDuilibPresenter() override { Reset(); }

    VideoBackendType BackendType() const override { return VideoBackendType::D3D11Offscreen; }
    std::wstring AdapterName() const override { return compositor_.AdapterName(); }
    HRESULT LastError() const override { return compositor_.LastError(); }

    bool Initialize() override;
    void Reset() override;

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

    void Blit(ui::IRenderContext* target,
              const ui::UiRect& dest_rect,
              const ui::UiRect& clip_rect,
              bool stage_opaque) const override;

    const uint8_t* GetComposedPixels(int* out_w, int* out_h, int* out_stride) const override;
    std::wstring DescribeActiveShaders(const std::vector<CompositeTileInput>& tiles) const override {
        return compositor_.DescribeActiveShaders(tiles);
    }

private:
    bool EnsureStagingTextures(int width, int height);

    bool allow_warp_fallback_ = true;
    VideoD3D11Compositor compositor_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_[2];
    int staging_w_ = 0;
    int staging_h_ = 0;
    int write_index_ = 0;
    bool has_previous_frame_ = false;
    PremulDibSurface dib_;
};

// Mode C: Pure CPU multi-stream compositor fallback (zero D3D11 dependency at runtime).
class SoftwareCpuPresenter : public IVideoPresenter {
public:
    SoftwareCpuPresenter() = default;
    ~SoftwareCpuPresenter() override { Reset(); }

    VideoBackendType BackendType() const override { return VideoBackendType::SoftwareCpu; }
    std::wstring AdapterName() const override { return L"CPU Software Fallback"; }

    bool Initialize() override { return true; }
    void Reset() override { dib_.Reset(); }

    bool Present(int canvas_w,
                 int canvas_h,
                 DWORD stage_bg_argb,
                 const std::vector<CompositeTileInput>& tiles,
                 bool force_sync_readback,
                 double* out_composite_ms,
                 double* out_readback_ms,
                 bool* out_device_lost) override;

    void Blit(ui::IRenderContext* target,
              const ui::UiRect& dest_rect,
              const ui::UiRect& clip_rect,
              bool stage_opaque) const override;

    const uint8_t* GetComposedPixels(int* out_w, int* out_h, int* out_stride) const override;
    std::wstring DescribeActiveShaders(const std::vector<CompositeTileInput>&) const override {
        return L"CPU Fallback";
    }

private:
    PremulDibSurface dib_;
};

}  // namespace nim_video
