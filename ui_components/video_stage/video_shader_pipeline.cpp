#include "video_shader_pipeline.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cstring>
#include <fstream>

namespace nim_video {
namespace {

using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*,
                                      ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
                                      ID3DBlob**, ID3DBlob**);

bool FileExists(const std::wstring& path) {
    DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

HMODULE LoadSystemDll(const wchar_t* name) {
    wchar_t sys_dir[MAX_PATH] = {};
    UINT len = ::GetSystemDirectoryW(sys_dir, _countof(sys_dir));
    if (len > 0 && len < _countof(sys_dir) - 2) {
        std::wstring full(sys_dir, len);
        full.push_back(L'\\');
        full.append(name);
        HMODULE mod = ::LoadLibraryW(full.c_str());
        if (mod) return mod;
    }
    return ::LoadLibraryW(name);
}

bool CreateConstantBuffer(ID3D11Device* device, UINT byte_width, ID3D11Buffer** out_cb) {
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = (byte_width + 15u) & ~15u;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(device->CreateBuffer(&desc, nullptr, out_cb));
}

bool UpdateConstantBuffer(ID3D11DeviceContext* ctx, ID3D11Buffer* cb, const void* data, size_t bytes) {
    if (!ctx || !cb || !data) return false;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, data, bytes);
    ctx->Unmap(cb, 0);
    return true;
}

void DrawFullscreenQuad(VideoShaderPassContext& ctx, int w, int h) {
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(w);
    vp.Height = static_cast<float>(h);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    ctx.context->RSSetViewports(1, &vp);

    UINT stride = sizeof(float) * 10;  // float4 pos + float4 color + float2 uv
    UINT offset = 0;
    ID3D11Buffer* vb = ctx.fullscreen_vb;
    ctx.context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    ctx.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx.context->Draw(4, 0);
}

// Built-in post-effect pixel shaders (operating on premultiplied BGRA).
const char* kUnsharpMaskPs = R"HLSL(
Texture2D<float4> srcTex : register(t0);
SamplerState srcSampler : register(s0);
cbuffer PassParams : register(b0) {
    float4 texelAndStrength; // xy = 1/size, z = strength, w = unused
    float4 reserved[3];
};
float4 main(float4 pos : SV_POSITION, float4 color : COLOR, float2 uv : TEXCOORD0) : SV_TARGET {
    float2 d = texelAndStrength.xy;
    float amount = texelAndStrength.z;
    float4 c = srcTex.Sample(srcSampler, uv);
    float3 blur = (
        srcTex.Sample(srcSampler, uv + float2(-d.x, 0)).rgb +
        srcTex.Sample(srcSampler, uv + float2( d.x, 0)).rgb +
        srcTex.Sample(srcSampler, uv + float2(0, -d.y)).rgb +
        srcTex.Sample(srcSampler, uv + float2(0,  d.y)).rgb
    ) * 0.25;
    float3 sharp = clamp(c.rgb + (c.rgb - blur) * amount, 0.0, c.a);
    return float4(sharp, c.a);
}
)HLSL";

const char* kWarmCinemaPs = R"HLSL(
Texture2D<float4> srcTex : register(t0);
SamplerState srcSampler : register(s0);
cbuffer PassParams : register(b0) {
    float4 params0; // x = vignette strength, y = warmth
    float4 reserved[3];
};
float4 main(float4 pos : SV_POSITION, float4 color : COLOR, float2 uv : TEXCOORD0) : SV_TARGET {
    float4 c = srcTex.Sample(srcSampler, uv);
    float a = max(c.a, 1e-5);
    float3 rgb = c.rgb / a;
    rgb = float3(
        saturate(rgb.r * 1.06 + 0.015),
        saturate(rgb.g * 1.01),
        saturate(rgb.b * 0.91)
    );
    float2 centered = (uv - 0.5) * 2.0;
    float vig = saturate(1.0 - dot(centered, centered) * params0.x);
    rgb *= lerp(1.0, vig, 0.75);
    return float4(rgb * c.a, c.a);
}
)HLSL";

const char* kGrayscalePs = R"HLSL(
Texture2D<float4> srcTex : register(t0);
SamplerState srcSampler : register(s0);
cbuffer PassParams : register(b0) {
    float4 reserved[4];
};
float4 main(float4 pos : SV_POSITION, float4 color : COLOR, float2 uv : TEXCOORD0) : SV_TARGET {
    float4 c = srcTex.Sample(srcSampler, uv);
    float luma = dot(c.rgb, float3(0.2126, 0.7152, 0.0722));
    return float4(luma, luma, luma, c.a);
}
)HLSL";

}  // namespace

// ---------------------------------------------------------------------------
// VideoShaderCompiler
// ---------------------------------------------------------------------------

VideoShaderCompiler::~VideoShaderCompiler() {
    if (compiler_module_) {
        ::FreeLibrary(compiler_module_);
        compiler_module_ = nullptr;
    }
    compile_fn_ = nullptr;
}

bool VideoShaderCompiler::EnsureLoaded() {
    if (compile_fn_) return true;
    compiler_module_ = LoadSystemDll(L"d3dcompiler_47.dll");
    if (!compiler_module_) {
        compiler_module_ = LoadSystemDll(L"d3dcompiler_43.dll");
    }
    if (!compiler_module_) return false;
    compile_fn_ = reinterpret_cast<void*>(::GetProcAddress(compiler_module_, "D3DCompile"));
    return compile_fn_ != nullptr;
}

bool VideoShaderCompiler::CompileHlslSource(const std::string& source,
                                            const std::string& entry_point,
                                            const std::string& target_profile,
                                            const std::vector<Macro>& macros,
                                            std::vector<uint8_t>& out_bytecode,
                                            std::string* out_error) {
    out_bytecode.clear();
    if (!EnsureLoaded()) {
        if (out_error) *out_error = "Failed to load d3dcompiler_47.dll";
        return false;
    }

    std::vector<D3D_SHADER_MACRO> d3d_macros;
    d3d_macros.reserve(macros.size() + 1);
    for (const auto& m : macros) {
        d3d_macros.push_back({m.name.c_str(), m.value.c_str()});
    }
    d3d_macros.push_back({nullptr, nullptr});

    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errs;
    auto fn = reinterpret_cast<D3DCompileFn>(compile_fn_);
    UINT flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hr = fn(source.data(), source.size(), nullptr,
                    macros.empty() ? nullptr : d3d_macros.data(),
                    nullptr, entry_point.c_str(), target_profile.c_str(),
                    flags, 0, code.GetAddressOf(), errs.GetAddressOf());
    if (FAILED(hr) || !code) {
        if (out_error) {
            if (errs && errs->GetBufferPointer()) {
                out_error->assign(static_cast<const char*>(errs->GetBufferPointer()),
                                  errs->GetBufferSize());
            } else {
                *out_error = "D3DCompile failed";
            }
        }
        return false;
    }

    out_bytecode.resize(code->GetBufferSize());
    std::memcpy(out_bytecode.data(), code->GetBufferPointer(), code->GetBufferSize());
    return true;
}

bool VideoShaderCompiler::CompileHlslFile(const std::wstring& file_path,
                                          const std::string& entry_point,
                                          const std::string& target_profile,
                                          const std::vector<Macro>& macros,
                                          std::vector<uint8_t>& out_bytecode,
                                          std::string* out_error) {
    std::vector<uint8_t> raw;
    if (!LoadBinaryFile(file_path, raw) || raw.empty()) {
        if (out_error) *out_error = "Failed to read HLSL file";
        return false;
    }
    std::string src(reinterpret_cast<const char*>(raw.data()), raw.size());
    return CompileHlslSource(src, entry_point, target_profile, macros, out_bytecode, out_error);
}

bool VideoShaderCompiler::LoadBinaryFile(const std::wstring& file_path, std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    if (file_path.empty()) return false;
    std::ifstream ifs(file_path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    std::streamsize sz = ifs.tellg();
    if (sz <= 0) return false;
    ifs.seekg(0, std::ios::beg);
    out_bytes.resize(static_cast<size_t>(sz));
    return static_cast<bool>(ifs.read(reinterpret_cast<char*>(out_bytes.data()), sz));
}

std::wstring ResolveShaderAssetPath(const std::wstring& root_dir,
                                    const std::vector<std::wstring>& relative_candidates) {
    if (root_dir.empty()) return {};
    for (const auto& rel : relative_candidates) {
        std::wstring full = JoinPath(root_dir, rel);
        if (FileExists(full)) return full;
    }
    return {};
}

// ---------------------------------------------------------------------------
// VideoShaderPipeline
// ---------------------------------------------------------------------------

void VideoShaderPipeline::AddPass(std::shared_ptr<IVideoShaderPass> pass) {
    if (pass) passes_.push_back(std::move(pass));
}

void VideoShaderPipeline::ClearPasses() {
    ResetResources();
    passes_.clear();
}

bool VideoShaderPipeline::Execute(VideoShaderPassContext& ctx,
                                  const ShaderTextureSlot& input,
                                  ShaderTextureSlot& output) {
    output = input;
    if (!input.IsValid() || passes_.empty()) return false;

    ShaderTextureSlot current = input;
    bool ran_any = false;
    for (const auto& pass : passes_) {
        if (!pass || !pass->IsEnabled()) continue;
        ShaderTextureSlot next{};
        if (pass->Execute(ctx, current, next) && next.IsValid()) {
            current = next;
            ran_any = true;
        }
    }
    output = current;
    return ran_any;
}

void VideoShaderPipeline::ResetResources() {
    for (const auto& pass : passes_) {
        if (pass) pass->ResetResources();
    }
}

std::wstring VideoShaderPipeline::DescribeActivePasses() const {
    std::wstring summary;
    for (const auto& pass : passes_) {
        if (!pass || !pass->IsEnabled()) continue;
        if (!summary.empty()) summary += L" -> ";
        summary += pass->Name();
    }
    return summary;
}

// ---------------------------------------------------------------------------
// DccComputeUpscalePass (dcc_cs.cso / dcc_cs.hlsl)
// ---------------------------------------------------------------------------

bool DccComputeUpscalePass::EnsureShader(VideoShaderPassContext& ctx) {
    if (cs_) return true;
    if (load_attempted_) return false;
    load_attempted_ = true;

    std::vector<uint8_t> bytecode;
    std::wstring cso = ResolveShaderAssetPath(ctx.shader_asset_dir, {
        L"dcc_hlsl\\compiled\\dcc_cs.cso",
        L"compiled\\dcc_cs.cso",
        L"dcc_cs.cso",
    });
    bool ok = !cso.empty() && VideoShaderCompiler::LoadBinaryFile(cso, bytecode);
    if (!ok && ctx.compiler) {
        std::wstring hlsl = ResolveShaderAssetPath(ctx.shader_asset_dir, {
            L"dcc_hlsl\\hlsl\\dcc_cs.hlsl",
            L"hlsl\\dcc_cs.hlsl",
            L"dcc_cs.hlsl",
        });
        if (!hlsl.empty()) {
            ok = ctx.compiler->CompileHlslFile(hlsl, "main", "cs_5_0", {}, bytecode);
        }
    }
    if (!ok || bytecode.empty()) return false;

    if (FAILED(ctx.device->CreateComputeShader(bytecode.data(), bytecode.size(), nullptr, cs_.GetAddressOf()))) {
        return false;
    }
    return CreateConstantBuffer(ctx.device, 16, cb_.GetAddressOf());
}

bool DccComputeUpscalePass::EnsureOutput(ID3D11Device* device, int out_w, int out_h) {
    if (out_tex_ && out_w_ == out_w && out_h_ == out_h) return true;
    out_uav_.Reset();
    out_srv_.Reset();
    out_tex_.Reset();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(out_w);
    td.Height = static_cast<UINT>(out_h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    if (FAILED(device->CreateTexture2D(&td, nullptr, out_tex_.GetAddressOf()))) return false;
    if (FAILED(device->CreateShaderResourceView(out_tex_.Get(), nullptr, out_srv_.GetAddressOf()))) return false;
    if (FAILED(device->CreateUnorderedAccessView(out_tex_.Get(), nullptr, out_uav_.GetAddressOf()))) return false;
    out_w_ = out_w;
    out_h_ = out_h;
    return true;
}

bool DccComputeUpscalePass::Execute(VideoShaderPassContext& ctx,
                                    const ShaderTextureSlot& input,
                                    ShaderTextureSlot& output) {
    if (!input.IsValid() || !EnsureShader(ctx)) return false;
    const int out_w = input.width * 2;
    const int out_h = input.height * 2;
    if (!EnsureOutput(ctx.device, out_w, out_h)) return false;

    int32_t last_pixel[4] = {input.width - 1, input.height - 1, 0, 0};
    UpdateConstantBuffer(ctx.context, cb_.Get(), last_pixel, sizeof(last_pixel));

    ID3D11ShaderResourceView* srvs[1] = {input.srv};
    ID3D11UnorderedAccessView* uavs[1] = {out_uav_.Get()};
    ID3D11Buffer* cbs[1] = {cb_.Get()};

    ctx.context->CSSetShader(cs_.Get(), nullptr, 0);
    ctx.context->CSSetConstantBuffers(0, 1, cbs);
    ctx.context->CSSetShaderResources(0, 1, srvs);
    ctx.context->CSSetUnorderedAccessViews(0, 1, uavs, nullptr);

    const UINT gx = static_cast<UINT>((input.width + 15) / 16);
    const UINT gy = static_cast<UINT>((input.height + 15) / 16);
    ctx.context->Dispatch(gx, gy, 1);

    ID3D11UnorderedAccessView* null_uav[1] = {nullptr};
    ID3D11ShaderResourceView* null_srv[1] = {nullptr};
    ctx.context->CSSetUnorderedAccessViews(0, 1, null_uav, nullptr);
    ctx.context->CSSetShaderResources(0, 1, null_srv);
    ctx.context->CSSetShader(nullptr, nullptr, 0);

    output.texture = out_tex_.Get();
    output.srv = out_srv_.Get();
    output.width = out_w;
    output.height = out_h;
    output.format = DXGI_FORMAT_R32_FLOAT;
    return true;
}

void DccComputeUpscalePass::ResetResources() {
    out_uav_.Reset();
    out_srv_.Reset();
    out_tex_.Reset();
    cb_.Reset();
    cs_.Reset();
    out_w_ = out_h_ = 0;
    load_attempted_ = false;
}

// ---------------------------------------------------------------------------
// DccPixelUpscalePass (dcc_vs + dcc_ps1 -> dcc_ps2 -> dcc_ps3)
// ---------------------------------------------------------------------------

bool DccPixelUpscalePass::EnsureShaders(VideoShaderPassContext& ctx) {
    if (vs_ && ps1_ && ps2_ && ps3_) return true;
    if (load_attempted_) return false;
    load_attempted_ = true;
    if (!ctx.compiler) return false;

    auto compile_stage = [&](const wchar_t* name, const char* profile, std::vector<uint8_t>& bc) -> bool {
        std::wstring path = ResolveShaderAssetPath(ctx.shader_asset_dir, {
            std::wstring(L"dcc_hlsl\\hlsl\\") + name,
            std::wstring(L"hlsl\\") + name,
            name,
        });
        return !path.empty() && ctx.compiler->CompileHlslFile(path, "main", profile, {}, bc);
    };

    std::vector<uint8_t> vs_bc, ps1_bc, ps2_bc, ps3_bc;
    if (!compile_stage(L"dcc_vs.hlsl", "vs_5_0", vs_bc)) return false;
    if (!compile_stage(L"dcc_ps1.hlsl", "ps_5_0", ps1_bc)) return false;
    if (!compile_stage(L"dcc_ps2.hlsl", "ps_5_0", ps2_bc)) return false;
    if (!compile_stage(L"dcc_ps3.hlsl", "ps_5_0", ps3_bc)) return false;

    if (FAILED(ctx.device->CreateVertexShader(vs_bc.data(), vs_bc.size(), nullptr, vs_.GetAddressOf()))) return false;
    D3D11_INPUT_ELEMENT_DESC elems[3] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(ctx.device->CreateInputLayout(elems, 3, vs_bc.data(), vs_bc.size(), layout_.GetAddressOf()))) return false;
    if (FAILED(ctx.device->CreatePixelShader(ps1_bc.data(), ps1_bc.size(), nullptr, ps1_.GetAddressOf()))) return false;
    if (FAILED(ctx.device->CreatePixelShader(ps2_bc.data(), ps2_bc.size(), nullptr, ps2_.GetAddressOf()))) return false;
    if (FAILED(ctx.device->CreatePixelShader(ps3_bc.data(), ps3_bc.size(), nullptr, ps3_.GetAddressOf()))) return false;

    return CreateConstantBuffer(ctx.device, 16, cb16_.GetAddressOf()) &&
           CreateConstantBuffer(ctx.device, 32, cb32_.GetAddressOf());
}

bool DccPixelUpscalePass::EnsureTargets(ID3D11Device* device, int src_w, int src_h) {
    if (out_tex_ && src_w_ == src_w && src_h_ == src_h) return true;
    grad_srv_.Reset(); grad_rtv_.Reset(); grad_tex_.Reset();
    diag_srv_.Reset(); diag_rtv_.Reset(); diag_tex_.Reset();
    out_srv_.Reset();  out_rtv_.Reset();  out_tex_.Reset();

    auto make_rt = [&](int w, int h, DXGI_FORMAT fmt,
                       Microsoft::WRL::ComPtr<ID3D11Texture2D>& tex,
                       Microsoft::WRL::ComPtr<ID3D11RenderTargetView>& rtv,
                       Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& srv) -> bool {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = fmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        return SUCCEEDED(device->CreateTexture2D(&td, nullptr, tex.GetAddressOf())) &&
               SUCCEEDED(device->CreateRenderTargetView(tex.Get(), nullptr, rtv.GetAddressOf())) &&
               SUCCEEDED(device->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf()));
    };

    if (!make_rt(src_w, src_h, DXGI_FORMAT_R16G16B16A16_FLOAT, grad_tex_, grad_rtv_, grad_srv_)) return false;
    if (!make_rt(src_w, src_h, DXGI_FORMAT_R16G16B16A16_FLOAT, diag_tex_, diag_rtv_, diag_srv_)) return false;
    if (!make_rt(src_w * 2, src_h * 2, DXGI_FORMAT_R32_FLOAT, out_tex_, out_rtv_, out_srv_)) return false;
    src_w_ = src_w;
    src_h_ = src_h;
    return true;
}

bool DccPixelUpscalePass::Execute(VideoShaderPassContext& ctx,
                                  const ShaderTextureSlot& input,
                                  ShaderTextureSlot& output) {
    if (!input.IsValid() || !EnsureShaders(ctx)) return false;
    if (!EnsureTargets(ctx.device, input.width, input.height)) return false;

    const float dx = 1.0f / static_cast<float>(input.width);
    const float dy = 1.0f / static_cast<float>(input.height);

    ctx.context->IASetInputLayout(layout_.Get());
    ctx.context->VSSetShader(vs_.Get(), nullptr, 0);
    ctx.context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    ID3D11SamplerState* smp = ctx.point_clamp_sampler;
    ctx.context->PSSetSamplers(8, 1, &smp);

    ID3D11ShaderResourceView* null_srvs[2] = {nullptr, nullptr};
    ID3D11RenderTargetView* null_rtv[1] = {nullptr};

    // Pass 1: gradient
    {
        float cb[4] = {0.0f, 0.0f, dx, dy};
        UpdateConstantBuffer(ctx.context, cb16_.Get(), cb, sizeof(cb));
        ID3D11Buffer* cbs[1] = {cb16_.Get()};
        ID3D11RenderTargetView* rtv = grad_rtv_.Get();
        ID3D11ShaderResourceView* srvs[1] = {input.srv};
        ctx.context->OMSetRenderTargets(1, &rtv, nullptr);
        ctx.context->PSSetShader(ps1_.Get(), nullptr, 0);
        ctx.context->PSSetConstantBuffers(0, 1, cbs);
        ctx.context->PSSetShaderResources(0, 1, srvs);
        DrawFullscreenQuad(ctx, input.width, input.height);
        ctx.context->OMSetRenderTargets(1, null_rtv, nullptr);
        ctx.context->PSSetShaderResources(0, 1, null_srvs);
    }

    // Pass 2: diagonal interpolation
    {
        float cb[4] = {dx, dy, dx * 2.0f, dy * 2.0f};
        UpdateConstantBuffer(ctx.context, cb16_.Get(), cb, sizeof(cb));
        ID3D11Buffer* cbs[1] = {cb16_.Get()};
        ID3D11RenderTargetView* rtv = diag_rtv_.Get();
        ID3D11ShaderResourceView* srvs[2] = {input.srv, grad_srv_.Get()};
        ctx.context->OMSetRenderTargets(1, &rtv, nullptr);
        ctx.context->PSSetShader(ps2_.Get(), nullptr, 0);
        ctx.context->PSSetConstantBuffers(0, 1, cbs);
        ctx.context->PSSetShaderResources(0, 2, srvs);
        DrawFullscreenQuad(ctx, input.width, input.height);
        ctx.context->OMSetRenderTargets(1, null_rtv, nullptr);
        ctx.context->PSSetShaderResources(0, 2, null_srvs);
    }

    // Pass 3: parity reconstruction (2x)
    {
        float cb[8] = {
            dx * 0.25f, dy * 0.25f, dx * 0.75f, dy * 0.75f,
            dx * 1.25f, dy * 1.25f, dx * 1.75f, dy * 1.75f,
        };
        UpdateConstantBuffer(ctx.context, cb32_.Get(), cb, sizeof(cb));
        ID3D11Buffer* cbs[1] = {cb32_.Get()};
        ID3D11RenderTargetView* rtv = out_rtv_.Get();
        ID3D11ShaderResourceView* srvs[1] = {diag_srv_.Get()};
        ctx.context->OMSetRenderTargets(1, &rtv, nullptr);
        ctx.context->PSSetShader(ps3_.Get(), nullptr, 0);
        ctx.context->PSSetConstantBuffers(0, 1, cbs);
        ctx.context->PSSetShaderResources(0, 1, srvs);
        DrawFullscreenQuad(ctx, input.width * 2, input.height * 2);
        ctx.context->OMSetRenderTargets(1, null_rtv, nullptr);
        ctx.context->PSSetShaderResources(0, 1, null_srvs);
    }

    output.texture = out_tex_.Get();
    output.srv = out_srv_.Get();
    output.width = input.width * 2;
    output.height = input.height * 2;
    output.format = DXGI_FORMAT_R32_FLOAT;
    return true;
}

void DccPixelUpscalePass::ResetResources() {
    grad_srv_.Reset(); grad_rtv_.Reset(); grad_tex_.Reset();
    diag_srv_.Reset(); diag_rtv_.Reset(); diag_tex_.Reset();
    out_srv_.Reset();  out_rtv_.Reset();  out_tex_.Reset();
    cb16_.Reset(); cb32_.Reset();
    ps1_.Reset(); ps2_.Reset(); ps3_.Reset();
    layout_.Reset(); vs_.Reset();
    src_w_ = src_h_ = 0;
    load_attempted_ = false;
}

// ---------------------------------------------------------------------------
// RaisrUpscalePass (camera_cs1/2/3 & screen_cs + learned filter weights)
// ---------------------------------------------------------------------------

RaisrUpscalePass::RaisrUpscalePass(Mode mode, bool use_large_weights)
    : mode_(mode), use_large_weights_(use_large_weights) {}

std::wstring RaisrUpscalePass::Name() const {
    switch (mode_) {
    case Mode::Camera1x: return L"Camera RAISR 1x";
    case Mode::Camera2x: return L"Camera RAISR 2x";
    case Mode::Camera3x: return L"Camera RAISR 3x";
    case Mode::Screen2x: return L"Screen RAISR 2x";
    }
    return L"RAISR";
}

int RaisrUpscalePass::Factor() const {
    switch (mode_) {
    case Mode::Camera1x: return 1;
    case Mode::Camera2x: return 2;
    case Mode::Camera3x: return 3;
    case Mode::Screen2x: return 2;
    }
    return 2;
}

bool RaisrUpscalePass::EnsureShaderAndWeights(VideoShaderPassContext& ctx) {
    if (cs_ && filter_srv_) return true;
    if (load_attempted_) return false;
    load_attempted_ = true;

    const wchar_t* cso_name = L"camera_cs2.cso";
    const wchar_t* hlsl_name = L"camera_raisr.hlsl";
    const wchar_t* weight_name = use_large_weights_ ? L"camera_large2.bin" : L"camera_small2.bin";
    int filter_w = 52;
    int filter_h = 22;
    std::string factor_str = "2";
    UINT cb_bytes = 16;

    switch (mode_) {
    case Mode::Camera1x:
        cso_name = L"camera_cs1.cso";
        weight_name = use_large_weights_ ? L"camera_large1.bin" : L"camera_small1.bin";
        filter_w = 25; filter_h = 22; factor_str = "1"; cb_bytes = 16;
        break;
    case Mode::Camera2x:
        cso_name = L"camera_cs2.cso";
        weight_name = use_large_weights_ ? L"camera_large2.bin" : L"camera_small2.bin";
        filter_w = 52; filter_h = 22; factor_str = "2"; cb_bytes = 16;
        break;
    case Mode::Camera3x:
        cso_name = L"camera_cs3.cso";
        weight_name = use_large_weights_ ? L"camera_large3.bin" : L"camera_small3.bin";
        filter_w = 117; filter_h = 22; factor_str = "3"; cb_bytes = 16;
        break;
    case Mode::Screen2x:
        cso_name = L"screen_cs.cso";
        hlsl_name = L"screen_raisr.hlsl";
        weight_name = L"screen.bin";
        filter_w = 52; filter_h = 50; factor_str = "2"; cb_bytes = 32;
        break;
    }

    // 1. Load shader bytecode (.cso preferred, fallback to compiling .hlsl with FACTOR macro)
    std::vector<uint8_t> bytecode;
    std::wstring cso_path = ResolveShaderAssetPath(ctx.shader_asset_dir, {
        std::wstring(L"dcc_hlsl\\compiled\\") + cso_name,
        std::wstring(L"compiled\\") + cso_name,
        cso_name,
    });
    bool shader_ok = !cso_path.empty() && VideoShaderCompiler::LoadBinaryFile(cso_path, bytecode);
    if (!shader_ok && ctx.compiler) {
        std::wstring hlsl_path = ResolveShaderAssetPath(ctx.shader_asset_dir, {
            std::wstring(L"dcc_hlsl\\hlsl\\") + hlsl_name,
            std::wstring(L"hlsl\\") + hlsl_name,
            hlsl_name,
        });
        if (!hlsl_path.empty()) {
            shader_ok = ctx.compiler->CompileHlslFile(hlsl_path, "main", "cs_5_0",
                                                      {{"FACTOR", factor_str}}, bytecode);
        }
    }
    if (!shader_ok || bytecode.empty()) return false;

    // 2. Load RAISR filter weights (.bin -> R32_FLOAT 2D texture)
    std::wstring weight_path = ResolveShaderAssetPath(ctx.shader_asset_dir, {
        std::wstring(L"dcc_hlsl\\weights\\") + weight_name,
        std::wstring(L"weights\\") + weight_name,
        weight_name,
    });
    std::vector<uint8_t> weights;
    const size_t expected_bytes = static_cast<size_t>(filter_w) * static_cast<size_t>(filter_h) * sizeof(float);
    if (!VideoShaderCompiler::LoadBinaryFile(weight_path, weights) || weights.size() < expected_bytes) {
        return false;
    }

    D3D11_TEXTURE2D_DESC fdesc = {};
    fdesc.Width = static_cast<UINT>(filter_w);
    fdesc.Height = static_cast<UINT>(filter_h);
    fdesc.MipLevels = 1;
    fdesc.ArraySize = 1;
    fdesc.Format = DXGI_FORMAT_R32_FLOAT;
    fdesc.SampleDesc.Count = 1;
    fdesc.Usage = D3D11_USAGE_IMMUTABLE;
    fdesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init = {};
    init.pSysMem = weights.data();
    init.SysMemPitch = static_cast<UINT>(filter_w * sizeof(float));

    if (FAILED(ctx.device->CreateTexture2D(&fdesc, &init, filter_tex_.GetAddressOf()))) return false;
    if (FAILED(ctx.device->CreateShaderResourceView(filter_tex_.Get(), nullptr, filter_srv_.GetAddressOf()))) return false;
    if (FAILED(ctx.device->CreateComputeShader(bytecode.data(), bytecode.size(), nullptr, cs_.GetAddressOf()))) return false;
    return CreateConstantBuffer(ctx.device, cb_bytes, cb_.GetAddressOf());
}

bool RaisrUpscalePass::EnsureTextures(ID3D11Device* device, ID3D11DeviceContext* context, int src_w, int src_h) {
    if (dst_tex_ && src_w_ == src_w && src_h_ == src_h) return true;
    dst_uav_.Reset(); dst_srv_.Reset(); dst_tex_.Reset();
    for (int i = 0; i < 2; ++i) {
        history_uav_[i].Reset();
        history_tex_[i].Reset();
    }

    const int factor = Factor();
    const int dst_w = src_w * factor;
    const int dst_h = src_h * factor;

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(dst_w);
    td.Height = static_cast<UINT>(dst_h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    if (FAILED(device->CreateTexture2D(&td, nullptr, dst_tex_.GetAddressOf()))) return false;
    if (FAILED(device->CreateShaderResourceView(dst_tex_.Get(), nullptr, dst_srv_.GetAddressOf()))) return false;
    if (FAILED(device->CreateUnorderedAccessView(dst_tex_.Get(), nullptr, dst_uav_.GetAddressOf()))) return false;

    D3D11_TEXTURE2D_DESC hd = td;
    hd.Width = static_cast<UINT>(src_w);
    hd.Height = static_cast<UINT>(src_h);
    hd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(device->CreateTexture2D(&hd, nullptr, history_tex_[i].GetAddressOf()))) return false;
        if (FAILED(device->CreateUnorderedAccessView(history_tex_[i].Get(), nullptr, history_uav_[i].GetAddressOf()))) return false;
    }

    // Initialize previous history to -1.0f so every block runs on the first frame.
    const float neg_one[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
    context->ClearUnorderedAccessViewFloat(history_uav_[0].Get(), neg_one);
    context->ClearUnorderedAccessViewFloat(history_uav_[1].Get(), neg_one);
    history_prev_idx_ = 0;

    src_w_ = src_w;
    src_h_ = src_h;
    return true;
}

bool RaisrUpscalePass::Execute(VideoShaderPassContext& ctx,
                               const ShaderTextureSlot& input,
                               ShaderTextureSlot& output) {
    if (!input.IsValid() || !EnsureShaderAndWeights(ctx)) return false;
    if (!EnsureTextures(ctx.device, ctx.context, input.width, input.height)) return false;

    const int factor = Factor();
    const int dst_w = input.width * factor;
    const int dst_h = input.height * factor;

    if (mode_ == Mode::Screen2x) {
        int32_t cb[8] = {0, 0, input.width, input.height, 0, 0, dst_w, dst_h};
        UpdateConstantBuffer(ctx.context, cb_.Get(), cb, sizeof(cb));
    } else {
        int32_t cb[4] = {input.width, input.height, dst_w, dst_h};
        UpdateConstantBuffer(ctx.context, cb_.Get(), cb, sizeof(cb));
    }

    const int next_idx = 1 - history_prev_idx_;
    ID3D11ShaderResourceView* srvs[2] = {input.srv, filter_srv_.Get()};
    ID3D11UnorderedAccessView* uavs[3] = {
        dst_uav_.Get(),
        history_uav_[history_prev_idx_].Get(),
        history_uav_[next_idx].Get(),
    };
    ID3D11Buffer* cbs[1] = {cb_.Get()};

    ctx.context->CSSetShader(cs_.Get(), nullptr, 0);
    ctx.context->CSSetConstantBuffers(0, 1, cbs);
    ctx.context->CSSetShaderResources(0, 2, srvs);
    ctx.context->CSSetUnorderedAccessViews(0, 3, uavs, nullptr);

    const UINT gx = static_cast<UINT>((input.width + 15) / 16);
    const UINT gy = static_cast<UINT>((input.height + 15) / 16);
    ctx.context->Dispatch(gx, gy, 1);

    ID3D11UnorderedAccessView* null_uavs[3] = {nullptr, nullptr, nullptr};
    ID3D11ShaderResourceView* null_srvs[2] = {nullptr, nullptr};
    ctx.context->CSSetUnorderedAccessViews(0, 3, null_uavs, nullptr);
    ctx.context->CSSetShaderResources(0, 2, null_srvs);
    ctx.context->CSSetShader(nullptr, nullptr, 0);

    history_prev_idx_ = next_idx;

    output.texture = dst_tex_.Get();
    output.srv = dst_srv_.Get();
    output.width = dst_w;
    output.height = dst_h;
    output.format = DXGI_FORMAT_R32_FLOAT;
    return true;
}

void RaisrUpscalePass::ResetResources() {
    dst_uav_.Reset(); dst_srv_.Reset(); dst_tex_.Reset();
    for (int i = 0; i < 2; ++i) {
        history_uav_[i].Reset();
        history_tex_[i].Reset();
    }
    filter_srv_.Reset();
    filter_tex_.Reset();
    cb_.Reset();
    cs_.Reset();
    src_w_ = src_h_ = 0;
    load_attempted_ = false;
}

// ---------------------------------------------------------------------------
// CustomPixelShaderPass
// ---------------------------------------------------------------------------

CustomPixelShaderPass::CustomPixelShaderPass(std::wstring name,
                                             std::string hlsl_source,
                                             std::string entry_point,
                                             DXGI_FORMAT output_format)
    : name_(std::move(name)),
      hlsl_source_(std::move(hlsl_source)),
      entry_point_(std::move(entry_point)),
      output_format_(output_format) {}

std::shared_ptr<CustomPixelShaderPass> CustomPixelShaderPass::FromHlslFile(
    std::wstring name, std::wstring hlsl_path, std::string entry_point, DXGI_FORMAT output_format) {
    auto pass = std::make_shared<CustomPixelShaderPass>(std::move(name), std::string(), std::move(entry_point), output_format);
    pass->file_path_ = std::move(hlsl_path);
    pass->is_cso_file_ = false;
    return pass;
}

std::shared_ptr<CustomPixelShaderPass> CustomPixelShaderPass::FromCsoFile(
    std::wstring name, std::wstring cso_path, DXGI_FORMAT output_format) {
    auto pass = std::make_shared<CustomPixelShaderPass>(std::move(name), std::string(), "main", output_format);
    pass->file_path_ = std::move(cso_path);
    pass->is_cso_file_ = true;
    return pass;
}

bool CustomPixelShaderPass::EnsureShader(VideoShaderPassContext& ctx) {
    if (ps_) return true;
    if (load_attempted_) return false;
    load_attempted_ = true;

    std::vector<uint8_t> bytecode;
    bool ok = false;
    if (!file_path_.empty()) {
        if (is_cso_file_) {
            ok = VideoShaderCompiler::LoadBinaryFile(file_path_, bytecode);
        } else if (ctx.compiler) {
            ok = ctx.compiler->CompileHlslFile(file_path_, entry_point_, "ps_5_0", {}, bytecode);
        }
    } else if (!hlsl_source_.empty() && ctx.compiler) {
        ok = ctx.compiler->CompileHlslSource(hlsl_source_, entry_point_, "ps_5_0", {}, bytecode);
    }
    if (!ok || bytecode.empty()) return false;

    if (FAILED(ctx.device->CreatePixelShader(bytecode.data(), bytecode.size(), nullptr, ps_.GetAddressOf()))) {
        return false;
    }
    return CreateConstantBuffer(ctx.device, sizeof(ConstantPayload), cb_.GetAddressOf());
}

bool CustomPixelShaderPass::EnsureTarget(ID3D11Device* device, int w, int h) {
    if (out_tex_ && out_w_ == w && out_h_ == h) return true;
    out_srv_.Reset(); out_rtv_.Reset(); out_tex_.Reset();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = output_format_;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, out_tex_.GetAddressOf()))) return false;
    if (FAILED(device->CreateRenderTargetView(out_tex_.Get(), nullptr, out_rtv_.GetAddressOf()))) return false;
    if (FAILED(device->CreateShaderResourceView(out_tex_.Get(), nullptr, out_srv_.GetAddressOf()))) return false;
    out_w_ = w;
    out_h_ = h;
    return true;
}

bool CustomPixelShaderPass::Execute(VideoShaderPassContext& ctx,
                                    const ShaderTextureSlot& input,
                                    ShaderTextureSlot& output) {
    if (!input.IsValid() || !EnsureShader(ctx)) return false;
    const int w = (std::max)(1, static_cast<int>(input.width * scale_x_ + 0.5f));
    const int h = (std::max)(1, static_cast<int>(input.height * scale_y_ + 0.5f));
    if (!EnsureTarget(ctx.device, w, h)) return false;

    ConstantPayload payload = static_params_;
    if (param_updater_) {
        param_updater_(ctx, input, payload);
    }
    UpdateConstantBuffer(ctx.context, cb_.Get(), &payload, sizeof(payload));

    ID3D11RenderTargetView* rtv = out_rtv_.Get();
    ID3D11ShaderResourceView* srvs[1] = {input.srv};
    ID3D11SamplerState* smp = ctx.linear_clamp_sampler;
    ID3D11Buffer* cbs[1] = {cb_.Get()};

    ctx.context->OMSetRenderTargets(1, &rtv, nullptr);
    ctx.context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    ctx.context->IASetInputLayout(ctx.fullscreen_input_layout);
    ctx.context->VSSetShader(ctx.fullscreen_vs, nullptr, 0);
    ctx.context->PSSetShader(ps_.Get(), nullptr, 0);
    ctx.context->PSSetConstantBuffers(0, 1, cbs);
    ctx.context->PSSetShaderResources(0, 1, srvs);
    ctx.context->PSSetSamplers(0, 1, &smp);

    DrawFullscreenQuad(ctx, w, h);

    ID3D11RenderTargetView* null_rtv[1] = {nullptr};
    ID3D11ShaderResourceView* null_srv[1] = {nullptr};
    ctx.context->OMSetRenderTargets(1, null_rtv, nullptr);
    ctx.context->PSSetShaderResources(0, 1, null_srv);

    output.texture = out_tex_.Get();
    output.srv = out_srv_.Get();
    output.width = w;
    output.height = h;
    output.format = output_format_;
    return true;
}

void CustomPixelShaderPass::ResetResources() {
    out_srv_.Reset(); out_rtv_.Reset(); out_tex_.Reset();
    cb_.Reset();
    ps_.Reset();
    out_w_ = out_h_ = 0;
    load_attempted_ = false;
}

// ---------------------------------------------------------------------------
// CustomComputeShaderPass
// ---------------------------------------------------------------------------

CustomComputeShaderPass::CustomComputeShaderPass(std::wstring name,
                                                 std::string hlsl_source,
                                                 int group_size_x,
                                                 int group_size_y,
                                                 std::string entry_point,
                                                 DXGI_FORMAT output_format)
    : name_(std::move(name)),
      hlsl_source_(std::move(hlsl_source)),
      entry_point_(std::move(entry_point)),
      group_size_x_((std::max)(1, group_size_x)),
      group_size_y_((std::max)(1, group_size_y)),
      output_format_(output_format) {}

bool CustomComputeShaderPass::EnsureShader(VideoShaderPassContext& ctx) {
    if (cs_) return true;
    if (load_attempted_) return false;
    load_attempted_ = true;
    if (!ctx.compiler || hlsl_source_.empty()) return false;

    std::vector<uint8_t> bytecode;
    if (!ctx.compiler->CompileHlslSource(hlsl_source_, entry_point_, "cs_5_0", {}, bytecode)) {
        return false;
    }
    if (FAILED(ctx.device->CreateComputeShader(bytecode.data(), bytecode.size(), nullptr, cs_.GetAddressOf()))) {
        return false;
    }
    return CreateConstantBuffer(ctx.device, sizeof(ConstantPayload), cb_.GetAddressOf());
}

bool CustomComputeShaderPass::EnsureTarget(ID3D11Device* device, int w, int h) {
    if (out_tex_ && out_w_ == w && out_h_ == h) return true;
    out_uav_.Reset(); out_srv_.Reset(); out_tex_.Reset();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = output_format_;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    if (FAILED(device->CreateTexture2D(&td, nullptr, out_tex_.GetAddressOf()))) return false;
    if (FAILED(device->CreateShaderResourceView(out_tex_.Get(), nullptr, out_srv_.GetAddressOf()))) return false;
    if (FAILED(device->CreateUnorderedAccessView(out_tex_.Get(), nullptr, out_uav_.GetAddressOf()))) return false;
    out_w_ = w;
    out_h_ = h;
    return true;
}

bool CustomComputeShaderPass::Execute(VideoShaderPassContext& ctx,
                                      const ShaderTextureSlot& input,
                                      ShaderTextureSlot& output) {
    if (!input.IsValid() || !EnsureShader(ctx)) return false;
    const int w = (std::max)(1, static_cast<int>(input.width * scale_x_ + 0.5f));
    const int h = (std::max)(1, static_cast<int>(input.height * scale_y_ + 0.5f));
    if (!EnsureTarget(ctx.device, w, h)) return false;

    ConstantPayload payload = static_params_;
    if (param_updater_) {
        param_updater_(ctx, input, payload);
    }
    UpdateConstantBuffer(ctx.context, cb_.Get(), &payload, sizeof(payload));

    ID3D11ShaderResourceView* srvs[1] = {input.srv};
    ID3D11UnorderedAccessView* uavs[1] = {out_uav_.Get()};
    ID3D11Buffer* cbs[1] = {cb_.Get()};
    ctx.context->CSSetShader(cs_.Get(), nullptr, 0);
    ctx.context->CSSetConstantBuffers(0, 1, cbs);
    ctx.context->CSSetShaderResources(0, 1, srvs);
    ctx.context->CSSetUnorderedAccessViews(0, 1, uavs, nullptr);
    ctx.context->Dispatch(static_cast<UINT>((w + group_size_x_ - 1) / group_size_x_),
                          static_cast<UINT>((h + group_size_y_ - 1) / group_size_y_), 1);

    ID3D11UnorderedAccessView* null_uav[1] = {nullptr};
    ID3D11ShaderResourceView* null_srv[1] = {nullptr};
    ctx.context->CSSetUnorderedAccessViews(0, 1, null_uav, nullptr);
    ctx.context->CSSetShaderResources(0, 1, null_srv);
    ctx.context->CSSetShader(nullptr, nullptr, 0);

    output.texture = out_tex_.Get();
    output.srv = out_srv_.Get();
    output.width = w;
    output.height = h;
    output.format = output_format_;
    return true;
}

void CustomComputeShaderPass::ResetResources() {
    out_uav_.Reset(); out_srv_.Reset(); out_tex_.Reset();
    cb_.Reset();
    cs_.Reset();
    out_w_ = out_h_ = 0;
    load_attempted_ = false;
}

// ---------------------------------------------------------------------------
// Preset Factories
// ---------------------------------------------------------------------------

std::shared_ptr<IVideoShaderPass> CreateEnhancePresetPass(VideoEnhancePreset preset,
                                                          bool use_large_weights) {
    switch (preset) {
    case VideoEnhancePreset::None:
        return nullptr;
    case VideoEnhancePreset::DccCompute2x:
        return std::make_shared<DccComputeUpscalePass>();
    case VideoEnhancePreset::DccPixel2x:
        return std::make_shared<DccPixelUpscalePass>();
    case VideoEnhancePreset::CameraRaisr1x:
        return std::make_shared<RaisrUpscalePass>(RaisrUpscalePass::Mode::Camera1x, use_large_weights);
    case VideoEnhancePreset::CameraRaisr2x:
        return std::make_shared<RaisrUpscalePass>(RaisrUpscalePass::Mode::Camera2x, use_large_weights);
    case VideoEnhancePreset::CameraRaisr3x:
        return std::make_shared<RaisrUpscalePass>(RaisrUpscalePass::Mode::Camera3x, use_large_weights);
    case VideoEnhancePreset::ScreenRaisr2x:
        return std::make_shared<RaisrUpscalePass>(RaisrUpscalePass::Mode::Screen2x, false);
    }
    return nullptr;
}

std::shared_ptr<IVideoShaderPass> CreatePostEffectPresetPass(VideoPostEffectPreset preset) {
    switch (preset) {
    case VideoPostEffectPreset::None:
        return nullptr;
    case VideoPostEffectPreset::UnsharpMask: {
        auto pass = std::make_shared<CustomPixelShaderPass>(L"Unsharp Mask", kUnsharpMaskPs);
        pass->SetParamUpdater([](const VideoShaderPassContext&, const ShaderTextureSlot& in,
                                 CustomPixelShaderPass::ConstantPayload& p) {
            p.data[0] = 1.0f / static_cast<float>((std::max)(1, in.width));
            p.data[1] = 1.0f / static_cast<float>((std::max)(1, in.height));
            p.data[2] = 0.65f;
            p.data[3] = 0.0f;
        });
        return pass;
    }
    case VideoPostEffectPreset::WarmCinema: {
        auto pass = std::make_shared<CustomPixelShaderPass>(L"Warm Cinema", kWarmCinemaPs);
        CustomPixelShaderPass::ConstantPayload p{};
        p.data[0] = 0.22f;
        p.data[1] = 1.0f;
        pass->SetStaticParams(p);
        return pass;
    }
    case VideoPostEffectPreset::Grayscale:
        return std::make_shared<CustomPixelShaderPass>(L"Grayscale", kGrayscalePs);
    }
    return nullptr;
}

}  // namespace nim_video
