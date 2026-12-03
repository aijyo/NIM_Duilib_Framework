#pragma once

#include "video_types.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nim_video {

// Represents a GPU 2D texture and its SRV passing between stages of a VideoShaderPipeline.
struct ShaderTextureSlot {
    ID3D11Texture2D* texture = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    int width = 0;
    int height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;

    bool IsValid() const {
        return texture != nullptr && srv != nullptr && width > 0 && height > 0;
    }
};

// Runtime HLSL compiler & .cso/.dxbc bytecode loader (dynamically loads d3dcompiler_47.dll).
class VideoShaderCompiler {
public:
    VideoShaderCompiler() = default;
    ~VideoShaderCompiler();
    VideoShaderCompiler(const VideoShaderCompiler&) = delete;
    VideoShaderCompiler& operator=(const VideoShaderCompiler&) = delete;

    struct Macro {
        std::string name;
        std::string value;
    };

    bool CompileHlslSource(const std::string& source,
                           const std::string& entry_point,
                           const std::string& target_profile,
                           const std::vector<Macro>& macros,
                           std::vector<uint8_t>& out_bytecode,
                           std::string* out_error = nullptr);

    bool CompileHlslFile(const std::wstring& file_path,
                         const std::string& entry_point,
                         const std::string& target_profile,
                         const std::vector<Macro>& macros,
                         std::vector<uint8_t>& out_bytecode,
                         std::string* out_error = nullptr);

    static bool LoadBinaryFile(const std::wstring& file_path, std::vector<uint8_t>& out_bytes);

private:
    bool EnsureLoaded();
    HMODULE compiler_module_ = nullptr;
    void* compile_fn_ = nullptr;
};

// Shared per-device context passed into IVideoShaderPass::Execute().
struct VideoShaderPassContext {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    VideoShaderCompiler* compiler = nullptr;
    ID3D11SamplerState* linear_clamp_sampler = nullptr;
    ID3D11SamplerState* point_clamp_sampler = nullptr;
    ID3D11VertexShader* fullscreen_vs = nullptr;
    ID3D11InputLayout* fullscreen_input_layout = nullptr;
    ID3D11Buffer* fullscreen_vb = nullptr;
    std::wstring shader_asset_dir;
    uint64_t frame_index = 0;
    float time_seconds = 0.0f;
};

// Extensible GPU shader pass interface.
// Can operate on single-channel luma textures (e.g., DCC / RAISR super-resolution)
// or full BGRA/RGBA textures (e.g., sharpen, color grading, LUT, blur, custom HLSL).
class IVideoShaderPass {
public:
    virtual ~IVideoShaderPass() = default;
    virtual std::wstring Name() const = 0;
    virtual bool IsEnabled() const { return enabled_; }
    virtual void SetEnabled(bool enabled) { enabled_ = enabled; }

    // Executes the pass on `input` and writes the resulting texture slot to `output`.
    // Return false to gracefully fall through (pipeline keeps `input` as current texture).
    virtual bool Execute(VideoShaderPassContext& ctx,
                         const ShaderTextureSlot& input,
                         ShaderTextureSlot& output) = 0;

    // Called on device lost/reset or stream teardown.
    virtual void ResetResources() = 0;

protected:
    bool enabled_ = true;
};

// Ordered GPU shader pass chain. Can be attached per-stream (Y-plane enhancement)
// or post-composite (full stage RGBA/BGRA effects).
class VideoShaderPipeline {
public:
    VideoShaderPipeline() = default;
    ~VideoShaderPipeline() { ResetResources(); }

    void AddPass(std::shared_ptr<IVideoShaderPass> pass);
    void ClearPasses();
    size_t PassCount() const { return passes_.size(); }
    bool Empty() const { return passes_.empty(); }
    const std::vector<std::shared_ptr<IVideoShaderPass>>& Passes() const { return passes_; }

    // Runs all enabled passes in order. If a pass fails or is disabled, it is skipped.
    // Returns true if at least one pass modified the texture.
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output);

    void ResetResources();
    std::wstring DescribeActivePasses() const;

private:
    std::vector<std::shared_ptr<IVideoShaderPass>> passes_;
};

// ---------------------------------------------------------------------------
// Built-in AlgorithmsUI shader passes (DCC + RAISR) & Custom PS/CS Passes
// ---------------------------------------------------------------------------

// AlgorithmsUI dcc_cs.cso / dcc_cs.hlsl: edge-directed 2x Y super-resolution (Compute Shader).
class DccComputeUpscalePass : public IVideoShaderPass {
public:
    std::wstring Name() const override { return L"DCC CS 2x"; }
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output) override;
    void ResetResources() override;

private:
    bool EnsureShader(VideoShaderPassContext& ctx);
    bool EnsureOutput(ID3D11Device* device, int out_w, int out_h);

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> out_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> out_srv_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> out_uav_;
    int out_w_ = 0;
    int out_h_ = 0;
    bool load_attempted_ = false;
};

// AlgorithmsUI dcc_vs + dcc_ps1 -> dcc_ps2 -> dcc_ps3: 3-pass Pixel Shader 2x upscaler.
class DccPixelUpscalePass : public IVideoShaderPass {
public:
    std::wstring Name() const override { return L"DCC PS 2x"; }
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output) override;
    void ResetResources() override;

private:
    bool EnsureShaders(VideoShaderPassContext& ctx);
    bool EnsureTargets(ID3D11Device* device, int src_w, int src_h);

    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> layout_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps1_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps2_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps3_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb16_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb32_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> grad_tex_, diag_tex_, out_tex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> grad_rtv_, diag_rtv_, out_rtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> grad_srv_, diag_srv_, out_srv_;
    int src_w_ = 0;
    int src_h_ = 0;
    bool load_attempted_ = false;
};

// AlgorithmsUI camera_cs{1,2,3}.cso + camera_{small|large}{1,2,3}.bin
// and screen_cs.cso + screen.bin RAISR Compute Shader pass.
class RaisrUpscalePass : public IVideoShaderPass {
public:
    enum class Mode {
        Camera1x,
        Camera2x,
        Camera3x,
        Screen2x,
    };

    explicit RaisrUpscalePass(Mode mode, bool use_large_weights = false);
    std::wstring Name() const override;
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output) override;
    void ResetResources() override;

private:
    int Factor() const;
    bool EnsureShaderAndWeights(VideoShaderPassContext& ctx);
    bool EnsureTextures(ID3D11Device* device, ID3D11DeviceContext* context, int src_w, int src_h);

    Mode mode_;
    bool use_large_weights_;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> filter_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> filter_srv_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> dst_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> dst_srv_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> dst_uav_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> history_tex_[2];
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> history_uav_[2];
    int history_prev_idx_ = 0;

    int src_w_ = 0;
    int src_h_ = 0;
    bool load_attempted_ = false;
};

// User-extensible generic Pixel Shader pass (load from HLSL source, HLSL file, or CSO bytes).
// Shader contract:
//   Texture2D<float4> srcTex : register(t0);
//   SamplerState srcSampler  : register(s0);
//   cbuffer PassParams       : register(b0) { float4 params[4]; };
//   Pixel input: float4 pos : SV_POSITION, float4 color : COLOR, float2 uv : TEXCOORD0
class CustomPixelShaderPass : public IVideoShaderPass {
public:
    struct ConstantPayload {
        float data[16] = {0};  // 64 bytes (4 x float4)
    };
    using ParamUpdater = std::function<void(const VideoShaderPassContext&,
                                            const ShaderTextureSlot& input,
                                            ConstantPayload& out_params)>;

    CustomPixelShaderPass(std::wstring name,
                          std::string hlsl_source,
                          std::string entry_point = "main",
                          DXGI_FORMAT output_format = DXGI_FORMAT_B8G8R8A8_UNORM);

    static std::shared_ptr<CustomPixelShaderPass> FromHlslFile(
        std::wstring name,
        std::wstring hlsl_path,
        std::string entry_point = "main",
        DXGI_FORMAT output_format = DXGI_FORMAT_B8G8R8A8_UNORM);

    static std::shared_ptr<CustomPixelShaderPass> FromCsoFile(
        std::wstring name,
        std::wstring cso_path,
        DXGI_FORMAT output_format = DXGI_FORMAT_B8G8R8A8_UNORM);

    void SetParamUpdater(ParamUpdater updater) { param_updater_ = std::move(updater); }
    void SetStaticParams(const ConstantPayload& params) { static_params_ = params; }
    void SetOutputScale(float scale_x, float scale_y) { scale_x_ = scale_x; scale_y_ = scale_y; }

    std::wstring Name() const override { return name_; }
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output) override;
    void ResetResources() override;

private:
    bool EnsureShader(VideoShaderPassContext& ctx);
    bool EnsureTarget(ID3D11Device* device, int w, int h);

    std::wstring name_;
    std::string hlsl_source_;
    std::wstring file_path_;
    bool is_cso_file_ = false;
    std::string entry_point_;
    DXGI_FORMAT output_format_;
    float scale_x_ = 1.0f;
    float scale_y_ = 1.0f;
    ConstantPayload static_params_{};
    ParamUpdater param_updater_;

    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> out_tex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> out_rtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> out_srv_;
    int out_w_ = 0;
    int out_h_ = 0;
    bool load_attempted_ = false;
};

// User-extensible generic Compute Shader pass (for custom CS algorithms).
class CustomComputeShaderPass : public IVideoShaderPass {
public:
    struct ConstantPayload {
        float data[16] = {0};
    };
    using ParamUpdater = std::function<void(const VideoShaderPassContext&,
                                            const ShaderTextureSlot& input,
                                            ConstantPayload& out_params)>;

    CustomComputeShaderPass(std::wstring name,
                            std::string hlsl_source,
                            int group_size_x = 16,
                            int group_size_y = 16,
                            std::string entry_point = "main",
                            DXGI_FORMAT output_format = DXGI_FORMAT_B8G8R8A8_UNORM);

    void SetParamUpdater(ParamUpdater updater) { param_updater_ = std::move(updater); }
    void SetStaticParams(const ConstantPayload& params) { static_params_ = params; }
    void SetOutputScale(float scale_x, float scale_y) { scale_x_ = scale_x; scale_y_ = scale_y; }

    std::wstring Name() const override { return name_; }
    bool Execute(VideoShaderPassContext& ctx,
                 const ShaderTextureSlot& input,
                 ShaderTextureSlot& output) override;
    void ResetResources() override;

private:
    bool EnsureShader(VideoShaderPassContext& ctx);
    bool EnsureTarget(ID3D11Device* device, int w, int h);

    std::wstring name_;
    std::string hlsl_source_;
    std::string entry_point_;
    int group_size_x_;
    int group_size_y_;
    DXGI_FORMAT output_format_;
    float scale_x_ = 1.0f;
    float scale_y_ = 1.0f;
    ConstantPayload static_params_{};
    ParamUpdater param_updater_;

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> out_tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> out_srv_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> out_uav_;
    int out_w_ = 0;
    int out_h_ = 0;
    bool load_attempted_ = false;
};

// Factory helpers for built-in presets.
std::shared_ptr<IVideoShaderPass> CreateEnhancePresetPass(VideoEnhancePreset preset,
                                                          bool use_large_weights = false);
std::shared_ptr<IVideoShaderPass> CreatePostEffectPresetPass(VideoPostEffectPreset preset);

// Locates a file inside shader_asset_dir across common sub-layouts
// (e.g., <dir>/<rel>, <dir>/dcc_hlsl/<rel>, <dir>/compiled/<name>, etc.).
std::wstring ResolveShaderAssetPath(const std::wstring& root_dir,
                                    const std::vector<std::wstring>& relative_candidates);

}  // namespace nim_video
