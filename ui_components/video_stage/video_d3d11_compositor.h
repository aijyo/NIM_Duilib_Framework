#pragma once

#include "video_frame_hub.h"
#include "video_layout.h"
#include "video_shader_pipeline.h"
#include "video_types.h"
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nim_video {

struct CompositeTileInput {
    std::string user_id;
    RECT rect = {0, 0, 0, 0};
    float corner_radius = 8.0f;
    bool video_enabled = true;
    VideoScaleMode scale_mode = VideoScaleMode::AspectFit;
    bool mirror = false;
    VideoRotation rotation = VideoRotation::Deg0;
    DWORD placeholder_color = 0xFF1F2633;
    VideoEnhancePreset enhance_preset = VideoEnhancePreset::None;
    bool use_large_raisr_weights = false;
    std::shared_ptr<VideoShaderPipeline> custom_stream_pipeline;
    const VideoFrameBuffer* frame = nullptr;
};

// Single-canvas D3D11 multi-stream compositor.
// Uploads dirty participant frames, optionally executes per-stream shader passes
// (e.g., AlgorithmsUI DCC / RAISR), composites all visible tiles into ONE shared
// CompositeRT texture in a single pass, and optionally runs post-composite passes.
class VideoD3D11Compositor {
public:
    VideoD3D11Compositor() = default;
    ~VideoD3D11Compositor() { Reset(); }
    VideoD3D11Compositor(const VideoD3D11Compositor&) = delete;
    VideoD3D11Compositor& operator=(const VideoD3D11Compositor&) = delete;

    bool Initialize(bool allow_warp_fallback = true);
    void Reset();
    bool IsInitialized() const { return device_ != nullptr && context_ != nullptr; }

    ID3D11Device* Device() const { return device_.Get(); }
    ID3D11DeviceContext* Context() const { return context_.Get(); }
    const std::wstring& AdapterName() const { return adapter_name_; }
    HRESULT LastError() const { return last_hr_; }

    void SetShaderAssetDirectory(const std::wstring& dir);
    const std::wstring& ShaderAssetDirectory() const { return shader_asset_dir_; }

    void SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline> pipeline);
    std::shared_ptr<VideoShaderPipeline> PostCompositePipeline() const { return post_pipeline_; }

    // Prunes cached GPU textures for streams no longer in active_ids.
    void PruneStreams(const std::vector<std::string>& active_ids);

    // Composites all tiles into a single BGRA texture of size (canvas_w x canvas_h).
    // Returns true and sets out_result to the final GPU texture slot (either CompositeRT
    // or the post-composite pipeline's output).
    bool Composite(int canvas_w,
                   int canvas_h,
                   DWORD stage_bg_argb,
                   const std::vector<CompositeTileInput>& tiles,
                   ShaderTextureSlot& out_result,
                   bool* out_device_lost = nullptr);

    std::wstring DescribeActiveShaders(const std::vector<CompositeTileInput>& tiles) const;

private:
    struct GpuStreamTextures {
        VideoPixelFormat format = VideoPixelFormat::Unknown;
        int width = 0;
        int height = 0;
        uint64_t uploaded_seq = 0;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> planes[4];
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvs[4];

        // Cached external/shared D3D11 texture views.
        ID3D11Texture2D* external_raw_ptr = nullptr;
        HANDLE external_shared_handle = nullptr;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> opened_shared_tex;
        DXGI_FORMAT external_format = DXGI_FORMAT_UNKNOWN;

        // Per-stream built-in enhancement preset pass (keeps temporal RAISR history).
        VideoEnhancePreset active_preset = VideoEnhancePreset::None;
        bool active_large_weights = false;
        std::shared_ptr<IVideoShaderPass> preset_pass;
    };

    bool LoadRuntime();
    bool CreateDeviceAndContext(bool allow_warp_fallback);
    bool CreatePipelineObjects();
    bool EnsureCompositeTarget(int width, int height);
    bool UploadOrBindStream(GpuStreamTextures& slot, const VideoFrameBuffer& frame);
    bool BindExternalD3D11Texture(GpuStreamTextures& slot, const VideoFrameBuffer& frame);
    void ResetDeviceResources();

    HMODULE d3d11_module_ = nullptr;
    HMODULE dxgi_module_ = nullptr;
    void* create_device_fn_ = nullptr;
    void* create_factory_fn_ = nullptr;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    std::wstring adapter_name_;
    HRESULT last_hr_ = S_OK;

    VideoShaderCompiler compiler_;
    std::wstring shader_asset_dir_;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> fullscreen_vs_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> fullscreen_layout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> fullscreen_vb_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> composite_ps_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> composite_cb_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linear_sampler_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> point_sampler_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> premul_blend_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> composite_tex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> composite_rtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> composite_srv_;
    int composite_w_ = 0;
    int composite_h_ = 0;

    std::unordered_map<std::string, GpuStreamTextures> stream_cache_;
    std::shared_ptr<VideoShaderPipeline> post_pipeline_;
    uint64_t frame_counter_ = 0;
};

}  // namespace nim_video
