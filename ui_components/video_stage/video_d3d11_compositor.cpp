#include "video_d3d11_compositor.h"
#include <d3d11_1.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace nim_video {
namespace {

using CreateDeviceFn = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
                                        const D3D_FEATURE_LEVEL*, UINT, UINT,
                                        ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
using CreateFactoryFn = HRESULT(WINAPI*)(REFIID, void**);

HMODULE LoadSystemModule(const wchar_t* name) {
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

bool IsHardwareAdapter(const DXGI_ADAPTER_DESC1& desc) {
    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) return false;
    if (desc.VendorId == 0x1414 && desc.DeviceId == 0x008c) return false;
    if (_wcsicmp(desc.Description, L"Microsoft Basic Render Driver") == 0) return false;
    return true;
}

void ArgbToPremulFloat4(DWORD argb, float out[4]) {
    float a = ((argb >> 24) & 0xFF) / 255.0f;
    float r = ((argb >> 16) & 0xFF) / 255.0f;
    float g = ((argb >> 8) & 0xFF) / 255.0f;
    float b = (argb & 0xFF) / 255.0f;
    out[0] = r * a;
    out[1] = g * a;
    out[2] = b * a;
    out[3] = a;
}

struct FullscreenVertex {
    float pos[4];
    float color[4];
    float uv[2];
};

// Unified Multi-Format Composite Shader:
// Supports I420, I420A (format_hlsl/1), NV12 (format_hlsl/5), NV12A (format_hlsl/4),
// NV21, BGRA32, RGBA32, PackedYuvG_BR (format_hlsl/2), PackedYuvR_GA (format_hlsl/3),
// plus BT.601/BT.709 Full/Limited (matching i420_ps00 / i420_ps09), Fit/Fill/Stretch,
// Mirror, Rotation, SDF rounded corners, and premultiplied alpha output.
const char* kFullscreenVs = R"HLSL(
struct VSIn {
    float4 pos : POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
};
VSOut main(VSIn v) {
    VSOut o;
    o.pos = v.pos;
    o.color = v.color;
    o.uv = v.uv;
    return o;
}
)HLSL";

const char* kCompositePs = R"HLSL(
Texture2D<float4> tex0 : register(t0);
Texture2D<float4> tex1 : register(t1);
Texture2D<float4> tex2 : register(t2);
Texture2D<float4> tex3 : register(t3);
SamplerState smpLinear : register(s0);

cbuffer TileParams : register(b0) {
    // x = mode: 0=placeholder, 1=I420, 2=I420A, 3=NV12, 4=NV12A, 5=NV21, 6=BGRA/RGBA, 7=PackedG_BR, 8=PackedR_GA
    // y = colorSpace: 0=BT601_Lim(ps09), 1=BT601_Full(ps00), 2=BT709_Lim, 3=BT709_Full
    // z = alphaBlend (0..1 for I420A/NV12A), w = rotationSteps (0,1,2,3 for 0/90/180/270)
    float4 modeAndFlags;
    // xy = tile size in pixels, z = corner radius in pixels, w = mirror (0 or 1)
    float4 tileGeom;
    // xy = uv scale, zw = uv offset (for AspectFit / AspectFill)
    float4 uvTransform;
    // premultiplied RGBA letterbox/placeholder color
    float4 bgColor;
};

float3 YuvToRgb(float y, float u, float v, int cs) {
    float cb = u - 0.5;
    float cr = v - 0.5;
    if (cs == 0) {
        // Exact i420_ps09 BT.601 limited range coefficients
        float yl = (y - 0.0625) * 1.16400003;
        return saturate(float3(
            yl + cr * 1.59599996,
            yl - cb * 0.39199999 - cr * 0.813000023,
            yl + cb * 2.01699996
        ));
    } else if (cs == 1) {
        // Exact i420_ps00 & format_hlsl BT.601 full range coefficients
        return saturate(float3(
            y + cr * 1.40199995,
            y - cb * 0.344130009 - cr * 0.714139998,
            y + cb * 1.77199996
        ));
    } else if (cs == 2) {
        // BT.709 limited range
        float yl = (y - 0.0625) * 1.16438356;
        return saturate(float3(
            yl + cr * 1.79274107,
            yl - cb * 0.21324861 - cr * 0.53290933,
            yl + cb * 2.11240179
        ));
    } else {
        // BT.709 full range
        return saturate(float3(
            y + cr * 1.5748,
            y - cb * 0.187324 - cr * 0.468124,
            y + cb * 1.8556
        ));
    }
}

float RoundedRectCoverage(float2 localPx, float2 sizePx, float radius) {
    float r = min(radius, min(sizePx.x, sizePx.y) * 0.5);
    if (r <= 0.5) return 1.0;
    float2 halfSize = sizePx * 0.5;
    float2 q = abs(localPx - halfSize) - (halfSize - float2(r, r));
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    return saturate(0.5 - dist);
}

float4 main(float4 pos : SV_POSITION, float4 color : COLOR, float2 uv : TEXCOORD0) : SV_TARGET {
    float2 localPx = uv * tileGeom.xy;
    float cornerAlpha = RoundedRectCoverage(localPx, tileGeom.xy, tileGeom.z);
    if (cornerAlpha <= 0.001) discard;

    int mode = (int)(modeAndFlags.x + 0.5);
    int cs = (int)(modeAndFlags.y + 0.5);
    float alphaBlend = modeAndFlags.z;
    int rot = (int)(modeAndFlags.w + 0.5);

    if (mode == 0) {
        // Placeholder card with subtle vertical shading
        float grad = lerp(1.06, 0.90, uv.y);
        float4 c = float4(bgColor.rgb * grad, bgColor.a);
        return c * cornerAlpha;
    }

    // Apply AspectFit/AspectFill UV transform
    float2 suv = uv * uvTransform.xy + uvTransform.zw;
    if (suv.x < 0.0 || suv.x > 1.0 || suv.y < 0.0 || suv.y > 1.0) {
        return bgColor * cornerAlpha;
    }

    // Apply mirror & rotation
    if (tileGeom.w > 0.5) {
        suv.x = 1.0 - suv.x;
    }
    if (rot == 1) {
        suv = float2(suv.y, 1.0 - suv.x);
    } else if (rot == 2) {
        suv = float2(1.0 - suv.x, 1.0 - suv.y);
    } else if (rot == 3) {
        suv = float2(1.0 - suv.y, suv.x);
    }

    float3 rgb = float3(0, 0, 0);
    float alpha = 1.0;

    if (mode == 1) {
        float y = tex0.Sample(smpLinear, suv).r;
        float u = tex1.Sample(smpLinear, suv).r;
        float v = tex2.Sample(smpLinear, suv).r;
        rgb = YuvToRgb(y, u, v, cs);
    } else if (mode == 2) {
        float y = tex0.Sample(smpLinear, suv).r;
        float u = tex1.Sample(smpLinear, suv).r;
        float v = tex2.Sample(smpLinear, suv).r;
        float aTex = tex3.Sample(smpLinear, suv).r;
        alpha = saturate(1.0 - (1.0 - aTex) * (1.0 - alphaBlend));
        rgb = YuvToRgb(y, u, v, cs);
    } else if (mode == 3) {
        float y = tex0.Sample(smpLinear, suv).r;
        float2 uv2 = tex1.Sample(smpLinear, suv).rg;
        rgb = YuvToRgb(y, uv2.x, uv2.y, cs);
    } else if (mode == 4) {
        float y = tex0.Sample(smpLinear, suv).r;
        float2 uv2 = tex1.Sample(smpLinear, suv).rg;
        float aTex = tex2.Sample(smpLinear, suv).r;
        alpha = saturate(1.0 - (1.0 - aTex) * (1.0 - alphaBlend));
        rgb = YuvToRgb(y, uv2.x, uv2.y, cs);
    } else if (mode == 5) {
        float y = tex0.Sample(smpLinear, suv).r;
        float2 vu2 = tex1.Sample(smpLinear, suv).rg;
        rgb = YuvToRgb(y, vu2.y, vu2.x, cs);
    } else if (mode == 6) {
        float4 c = tex0.Sample(smpLinear, suv);
        rgb = c.rgb;
        alpha = c.a;
    } else if (mode == 7) {
        // format_hlsl/2: t0.y = Y, t1.z = U, t1.x = V
        float y = tex0.Sample(smpLinear, suv).g;
        float4 ch = tex1.Sample(smpLinear, suv);
        rgb = YuvToRgb(y, ch.b, ch.r, cs);
    } else if (mode == 8) {
        // format_hlsl/3: t0.x = Y, t1.y = U, t1.w = V
        float y = tex0.Sample(smpLinear, suv).r;
        float4 ch = tex1.Sample(smpLinear, suv);
        rgb = YuvToRgb(y, ch.g, ch.a, cs);
    }

    // Composite straight-alpha video over tile bgColor (for I420A / NV12A cutout streams)
    float3 outRgb = rgb * alpha + bgColor.rgb * (1.0 - alpha);
    float outA = alpha + bgColor.a * (1.0 - alpha);
    return float4(outRgb * cornerAlpha, outA * cornerAlpha);
}
)HLSL";

struct TileConstants {
    float mode_and_flags[4];
    float tile_geom[4];
    float uv_transform[4];
    float bg_color[4];
};

void ComputeUvTransform(int src_w, int src_h, int dst_w, int dst_h,
                        VideoScaleMode scale_mode, VideoRotation rot,
                        float out_uv[4]) {
    if (rot == VideoRotation::Deg90 || rot == VideoRotation::Deg270) {
        std::swap(src_w, src_h);
    }
    if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0 ||
        scale_mode == VideoScaleMode::Stretch) {
        out_uv[0] = 1.0f; out_uv[1] = 1.0f; out_uv[2] = 0.0f; out_uv[3] = 0.0f;
        return;
    }

    const float src_aspect = static_cast<float>(src_w) / static_cast<float>(src_h);
    const float dst_aspect = static_cast<float>(dst_w) / static_cast<float>(dst_h);

    float sx = 1.0f, sy = 1.0f;
    if (scale_mode == VideoScaleMode::AspectFit) {
        if (dst_aspect > src_aspect) {
            // Pillarbox: horizontal UV spans wider than [0,1]
            sx = dst_aspect / src_aspect;
        } else {
            // Letterbox: vertical UV spans wider than [0,1]
            sy = src_aspect / dst_aspect;
        }
    } else {
        // AspectFill: crop excess
        if (dst_aspect > src_aspect) {
            sy = src_aspect / dst_aspect;
        } else {
            sx = dst_aspect / src_aspect;
        }
    }
    out_uv[0] = sx;
    out_uv[1] = sy;
    out_uv[2] = (1.0f - sx) * 0.5f;
    out_uv[3] = (1.0f - sy) * 0.5f;
}

bool EnsureDynamicPlaneTexture(ID3D11Device* device,
                               int width,
                               int height,
                               DXGI_FORMAT format,
                               Microsoft::WRL::ComPtr<ID3D11Texture2D>& tex,
                               Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& srv) {
    if (tex && srv) {
        D3D11_TEXTURE2D_DESC cur = {};
        tex->GetDesc(&cur);
        if (cur.Width == static_cast<UINT>(width) &&
            cur.Height == static_cast<UINT>(height) &&
            cur.Format == format) {
            return true;
        }
    }
    srv.Reset();
    tex.Reset();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, tex.GetAddressOf()))) return false;
    return SUCCEEDED(device->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf()));
}

bool UploadDynamicPlane(ID3D11DeviceContext* ctx,
                        ID3D11Texture2D* tex,
                        const uint8_t* data,
                        int src_stride,
                        int row_bytes,
                        int rows) {
    if (!ctx || !tex || !data || row_bytes <= 0 || rows <= 0) return false;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(ctx->Map(tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    uint8_t* dst = static_cast<uint8_t*>(mapped.pData);
    for (int y = 0; y < rows; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * mapped.RowPitch,
                    data + static_cast<size_t>(y) * src_stride,
                    static_cast<size_t>(row_bytes));
    }
    ctx->Unmap(tex, 0);
    return true;
}

}  // namespace

bool VideoD3D11Compositor::LoadRuntime() {
    if (create_device_fn_ && create_factory_fn_) return true;
    if (!d3d11_module_) d3d11_module_ = LoadSystemModule(L"d3d11.dll");
    if (!dxgi_module_) dxgi_module_ = LoadSystemModule(L"dxgi.dll");
    if (!d3d11_module_ || !dxgi_module_) {
        last_hr_ = HRESULT_FROM_WIN32(::GetLastError());
        return false;
    }
    create_device_fn_ = reinterpret_cast<void*>(::GetProcAddress(d3d11_module_, "D3D11CreateDevice"));
    create_factory_fn_ = reinterpret_cast<void*>(::GetProcAddress(dxgi_module_, "CreateDXGIFactory1"));
    if (!create_device_fn_ || !create_factory_fn_) {
        last_hr_ = E_NOINTERFACE;
        return false;
    }
    return true;
}

bool VideoD3D11Compositor::CreateDeviceAndContext(bool allow_warp_fallback) {
    auto create_dev = reinterpret_cast<CreateDeviceFn>(create_device_fn_);
    auto create_fac = reinterpret_cast<CreateFactoryFn>(create_factory_fn_);

    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
    };
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    last_hr_ = create_fac(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf()));
    if (SUCCEEDED(last_hr_) && factory) {
        for (UINT i = 0;; ++i) {
            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            HRESULT hr = factory->EnumAdapters1(i, adapter.GetAddressOf());
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(hr) || !adapter) continue;

            DXGI_ADAPTER_DESC1 desc = {};
            if (FAILED(adapter->GetDesc1(&desc)) || !IsHardwareAdapter(desc)) continue;

            D3D_FEATURE_LEVEL actual_level = D3D_FEATURE_LEVEL_11_0;
            hr = create_dev(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                            levels, _countof(levels), D3D11_SDK_VERSION,
                            device_.GetAddressOf(), &actual_level, context_.GetAddressOf());
            if (SUCCEEDED(hr) && device_ && context_) {
                adapter_name_ = desc.Description;
                last_hr_ = S_OK;
                return true;
            }
            last_hr_ = hr;
        }
    }

    if (allow_warp_fallback) {
        D3D_FEATURE_LEVEL actual_level = D3D_FEATURE_LEVEL_11_0;
        last_hr_ = create_dev(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                              levels, _countof(levels), D3D11_SDK_VERSION,
                              device_.GetAddressOf(), &actual_level, context_.GetAddressOf());
        if (SUCCEEDED(last_hr_) && device_ && context_) {
            adapter_name_ = L"Microsoft WARP (D3D11)";
            return true;
        }
    }
    return false;
}

bool VideoD3D11Compositor::CreatePipelineObjects() {
    std::vector<uint8_t> vs_bc, ps_bc;
    std::string err;
    if (!compiler_.CompileHlslSource(kFullscreenVs, "main", "vs_5_0", {}, vs_bc, &err)) {
        last_hr_ = E_FAIL;
        return false;
    }
    if (!compiler_.CompileHlslSource(kCompositePs, "main", "ps_5_0", {}, ps_bc, &err)) {
        last_hr_ = E_FAIL;
        return false;
    }

    last_hr_ = device_->CreateVertexShader(vs_bc.data(), vs_bc.size(), nullptr, fullscreen_vs_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    D3D11_INPUT_ELEMENT_DESC elems[3] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    last_hr_ = device_->CreateInputLayout(elems, 3, vs_bc.data(), vs_bc.size(), fullscreen_layout_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    last_hr_ = device_->CreatePixelShader(ps_bc.data(), ps_bc.size(), nullptr, composite_ps_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    const FullscreenVertex quad[4] = {
        {{-1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {0.0f, 0.0f}},
        {{ 1.0f,  1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1.0f, 0.0f}},
        {{-1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {0.0f, 1.0f}},
        {{ 1.0f, -1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1.0f, 1.0f}},
    };
    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = sizeof(quad);
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vinit = {quad, 0, 0};
    last_hr_ = device_->CreateBuffer(&vbd, &vinit, fullscreen_vb_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(TileConstants);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    last_hr_ = device_->CreateBuffer(&cbd, nullptr, composite_cb_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    last_hr_ = device_->CreateSamplerState(&sd, linear_sampler_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    last_hr_ = device_->CreateSamplerState(&sd, point_sampler_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    last_hr_ = device_->CreateBlendState(&bd, premul_blend_.GetAddressOf());
    if (FAILED(last_hr_)) return false;

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    last_hr_ = device_->CreateRasterizerState(&rd, rasterizer_.GetAddressOf());
    return SUCCEEDED(last_hr_);
}

bool VideoD3D11Compositor::Initialize(bool allow_warp_fallback) {
    ResetDeviceResources();
    if (!LoadRuntime()) return false;
    if (!CreateDeviceAndContext(allow_warp_fallback)) return false;
    if (!CreatePipelineObjects()) {
        ResetDeviceResources();
        return false;
    }
    return true;
}

void VideoD3D11Compositor::ResetDeviceResources() {
    if (post_pipeline_) post_pipeline_->ResetResources();
    stream_cache_.clear();
    composite_srv_.Reset();
    composite_rtv_.Reset();
    composite_tex_.Reset();
    composite_w_ = composite_h_ = 0;

    rasterizer_.Reset();
    premul_blend_.Reset();
    point_sampler_.Reset();
    linear_sampler_.Reset();
    composite_cb_.Reset();
    composite_ps_.Reset();
    fullscreen_vb_.Reset();
    fullscreen_layout_.Reset();
    fullscreen_vs_.Reset();
    context_.Reset();
    device_.Reset();
    adapter_name_.clear();
}

void VideoD3D11Compositor::Reset() {
    ResetDeviceResources();
    // Intentionally keep system d3d11.dll / dxgi.dll pinned for process lifetime so external
    // ComPtr<ID3D11Texture2D> objects held by callers or frame buffers never fault on Release().
}

void VideoD3D11Compositor::SetShaderAssetDirectory(const std::wstring& dir) {
    if (shader_asset_dir_ == dir) return;
    shader_asset_dir_ = dir;
    for (auto& kv : stream_cache_) {
        if (kv.second.preset_pass) kv.second.preset_pass->ResetResources();
    }
}

void VideoD3D11Compositor::SetPostCompositePipeline(std::shared_ptr<VideoShaderPipeline> pipeline) {
    if (post_pipeline_ == pipeline) return;
    if (post_pipeline_) post_pipeline_->ResetResources();
    post_pipeline_ = std::move(pipeline);
}

void VideoD3D11Compositor::PruneStreams(const std::vector<std::string>& active_ids) {
    std::unordered_set<std::string> keep(active_ids.begin(), active_ids.end());
    for (auto it = stream_cache_.begin(); it != stream_cache_.end();) {
        if (keep.find(it->first) == keep.end()) {
            it = stream_cache_.erase(it);
        } else {
            ++it;
        }
    }
}

bool VideoD3D11Compositor::EnsureCompositeTarget(int width, int height) {
    if (composite_tex_ && composite_w_ == width && composite_h_ == height) return true;
    composite_srv_.Reset();
    composite_rtv_.Reset();
    composite_tex_.Reset();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    last_hr_ = device_->CreateTexture2D(&td, nullptr, composite_tex_.GetAddressOf());
    if (FAILED(last_hr_)) return false;
    last_hr_ = device_->CreateRenderTargetView(composite_tex_.Get(), nullptr, composite_rtv_.GetAddressOf());
    if (FAILED(last_hr_)) return false;
    last_hr_ = device_->CreateShaderResourceView(composite_tex_.Get(), nullptr, composite_srv_.GetAddressOf());
    if (FAILED(last_hr_)) return false;
    composite_w_ = width;
    composite_h_ = height;
    return true;
}

bool VideoD3D11Compositor::BindExternalD3D11Texture(GpuStreamTextures& slot, const VideoFrameBuffer& frame) {
    ID3D11Texture2D* tex = frame.d3d11_texture.Get();
    if (!tex && frame.shared_handle) {
        if (slot.external_shared_handle != frame.shared_handle || !slot.opened_shared_tex) {
            slot.opened_shared_tex.Reset();
            slot.external_raw_ptr = nullptr;
            slot.srvs[0].Reset();
            slot.srvs[1].Reset();
            HRESULT hr = E_FAIL;
            if (frame.is_nt_shared_handle) {
                Microsoft::WRL::ComPtr<ID3D11Device1> dev1;
                if (SUCCEEDED(device_.As(&dev1)) && dev1) {
                    hr = dev1->OpenSharedResource1(frame.shared_handle, __uuidof(ID3D11Texture2D),
                                                   reinterpret_cast<void**>(slot.opened_shared_tex.GetAddressOf()));
                }
            } else {
                hr = device_->OpenSharedResource(frame.shared_handle, __uuidof(ID3D11Texture2D),
                                                 reinterpret_cast<void**>(slot.opened_shared_tex.GetAddressOf()));
            }
            if (FAILED(hr) || !slot.opened_shared_tex) return false;
            slot.external_shared_handle = frame.shared_handle;
        }
        tex = slot.opened_shared_tex.Get();
    }
    if (!tex) return false;

    // Verify texture belongs to our device.
    Microsoft::WRL::ComPtr<ID3D11Device> owner;
    tex->GetDevice(owner.GetAddressOf());
    if (owner.Get() != device_.Get()) return false;

    D3D11_TEXTURE2D_DESC td = {};
    tex->GetDesc(&td);

    if (slot.external_raw_ptr != tex || !slot.srvs[0] || slot.external_format != td.Format) {
        for (int i = 0; i < 4; ++i) slot.srvs[i].Reset();
        slot.external_raw_ptr = tex;
        slot.external_format = td.Format;

        if (td.Format == DXGI_FORMAT_NV12) {
            D3D11_SHADER_RESOURCE_VIEW_DESC y_desc = {};
            y_desc.Format = DXGI_FORMAT_R8_UNORM;
            y_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            y_desc.Texture2D.MipLevels = 1;
            D3D11_SHADER_RESOURCE_VIEW_DESC uv_desc = y_desc;
            uv_desc.Format = DXGI_FORMAT_R8G8_UNORM;
            if (FAILED(device_->CreateShaderResourceView(tex, &y_desc, slot.srvs[0].GetAddressOf()))) return false;
            if (FAILED(device_->CreateShaderResourceView(tex, &uv_desc, slot.srvs[1].GetAddressOf()))) return false;
        } else {
            if (FAILED(device_->CreateShaderResourceView(tex, nullptr, slot.srvs[0].GetAddressOf()))) return false;
        }
    }

    slot.format = VideoPixelFormat::D3D11Texture2D;
    slot.width = static_cast<int>(td.Width);
    slot.height = static_cast<int>(td.Height);
    slot.uploaded_seq = frame.sequence;
    return true;
}

bool VideoD3D11Compositor::UploadOrBindStream(GpuStreamTextures& slot, const VideoFrameBuffer& frame) {
    if (frame.format == VideoPixelFormat::D3D11Texture2D) {
        return BindExternalD3D11Texture(slot, frame);
    }

    if (slot.format == frame.format && slot.width == frame.width &&
        slot.height == frame.height && slot.uploaded_seq == frame.sequence && slot.srvs[0]) {
        return true;  // Already uploaded this exact frame.
    }

    const int w = frame.width;
    const int h = frame.height;
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    bool ok = false;

    switch (frame.format) {
    case VideoPixelFormat::I420:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[0], slot.srvs[0]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8_UNORM, slot.planes[1], slot.srvs[1]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8_UNORM, slot.planes[2], slot.srvs[2]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w, h) &&
             UploadDynamicPlane(context_.Get(), slot.planes[1].Get(), frame.planes[1].data(), frame.strides[1], cw, ch) &&
             UploadDynamicPlane(context_.Get(), slot.planes[2].Get(), frame.planes[2].data(), frame.strides[2], cw, ch);
        break;

    case VideoPixelFormat::I420A:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[0], slot.srvs[0]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8_UNORM, slot.planes[1], slot.srvs[1]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8_UNORM, slot.planes[2], slot.srvs[2]) &&
             EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[3], slot.srvs[3]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w, h) &&
             UploadDynamicPlane(context_.Get(), slot.planes[1].Get(), frame.planes[1].data(), frame.strides[1], cw, ch) &&
             UploadDynamicPlane(context_.Get(), slot.planes[2].Get(), frame.planes[2].data(), frame.strides[2], cw, ch) &&
             UploadDynamicPlane(context_.Get(), slot.planes[3].Get(), frame.planes[3].data(), frame.strides[3], w, h);
        break;

    case VideoPixelFormat::NV12:
    case VideoPixelFormat::NV21:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[0], slot.srvs[0]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8G8_UNORM, slot.planes[1], slot.srvs[1]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w, h) &&
             UploadDynamicPlane(context_.Get(), slot.planes[1].Get(), frame.planes[1].data(), frame.strides[1], cw * 2, ch);
        break;

    case VideoPixelFormat::NV12A:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[0], slot.srvs[0]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8G8_UNORM, slot.planes[1], slot.srvs[1]) &&
             EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8_UNORM, slot.planes[2], slot.srvs[2]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w, h) &&
             UploadDynamicPlane(context_.Get(), slot.planes[1].Get(), frame.planes[1].data(), frame.strides[1], cw * 2, ch) &&
             UploadDynamicPlane(context_.Get(), slot.planes[2].Get(), frame.planes[2].data(), frame.strides[2], w, h);
        break;

    case VideoPixelFormat::BGRA32:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, slot.planes[0], slot.srvs[0]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w * 4, h);
        break;

    case VideoPixelFormat::RGBA32:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8G8B8A8_UNORM, slot.planes[0], slot.srvs[0]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w * 4, h);
        break;

    case VideoPixelFormat::PackedYuvG_BR:
    case VideoPixelFormat::PackedYuvR_GA:
        ok = EnsureDynamicPlaneTexture(device_.Get(), w, h, DXGI_FORMAT_R8G8B8A8_UNORM, slot.planes[0], slot.srvs[0]) &&
             EnsureDynamicPlaneTexture(device_.Get(), cw, ch, DXGI_FORMAT_R8G8B8A8_UNORM, slot.planes[1], slot.srvs[1]) &&
             UploadDynamicPlane(context_.Get(), slot.planes[0].Get(), frame.planes[0].data(), frame.strides[0], w * 4, h) &&
             UploadDynamicPlane(context_.Get(), slot.planes[1].Get(), frame.planes[1].data(), frame.strides[1], cw * 4, ch);
        break;

    default:
        break;
    }

    if (ok) {
        slot.format = frame.format;
        slot.width = w;
        slot.height = h;
        slot.uploaded_seq = frame.sequence;
    }
    return ok;
}

bool VideoD3D11Compositor::Composite(int canvas_w,
                                     int canvas_h,
                                     DWORD stage_bg_argb,
                                     const std::vector<CompositeTileInput>& tiles,
                                     ShaderTextureSlot& out_result,
                                     bool* out_device_lost) {
    if (out_device_lost) *out_device_lost = false;
    if (!IsInitialized() || canvas_w <= 0 || canvas_h <= 0) return false;

    HRESULT removed = device_->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        last_hr_ = removed;
        if (out_device_lost) *out_device_lost = true;
        return false;
    }

    if (!EnsureCompositeTarget(canvas_w, canvas_h)) {
        if (FAILED(device_->GetDeviceRemovedReason()) && out_device_lost) *out_device_lost = true;
        return false;
    }

    VideoShaderPassContext pass_ctx{};
    pass_ctx.device = device_.Get();
    pass_ctx.context = context_.Get();
    pass_ctx.compiler = &compiler_;
    pass_ctx.linear_clamp_sampler = linear_sampler_.Get();
    pass_ctx.point_clamp_sampler = point_sampler_.Get();
    pass_ctx.fullscreen_vs = fullscreen_vs_.Get();
    pass_ctx.fullscreen_input_layout = fullscreen_layout_.Get();
    pass_ctx.fullscreen_vb = fullscreen_vb_.Get();
    pass_ctx.shader_asset_dir = shader_asset_dir_;
    pass_ctx.frame_index = frame_counter_++;
    pass_ctx.time_seconds = static_cast<float>(::GetTickCount64() % 10000000ULL) * 0.001f;

    // Step 1: Upload dirty streams and run per-stream GPU enhancement shaders (DCC / RAISR / Custom).
    struct PreparedTile {
        const CompositeTileInput* req = nullptr;
        int shader_mode = 0;
        int color_space = 1;
        float alpha_blend = 0.0f;
        int src_w = 0;
        int src_h = 0;
        ID3D11ShaderResourceView* srvs[4] = {nullptr, nullptr, nullptr, nullptr};
    };
    std::vector<PreparedTile> prepared;
    prepared.reserve(tiles.size());

    for (const auto& tile : tiles) {
        PreparedTile pt;
        pt.req = &tile;

        if (tile.video_enabled && tile.frame && tile.frame->IsValid()) {
            GpuStreamTextures& slot = stream_cache_[tile.user_id];
            if (UploadOrBindStream(slot, *tile.frame)) {
                pt.color_space = static_cast<int>(tile.frame->color_space);
                pt.alpha_blend = tile.frame->alpha_blend;
                pt.src_w = slot.width;
                pt.src_h = slot.height;
                for (int i = 0; i < 4; ++i) pt.srvs[i] = slot.srvs[i].Get();

                bool supports_y_enhance = false;
                switch (tile.frame->format) {
                case VideoPixelFormat::I420:  pt.shader_mode = 1; supports_y_enhance = true; break;
                case VideoPixelFormat::I420A: pt.shader_mode = 2; supports_y_enhance = true; break;
                case VideoPixelFormat::NV12:  pt.shader_mode = 3; supports_y_enhance = true; break;
                case VideoPixelFormat::NV12A: pt.shader_mode = 4; supports_y_enhance = true; break;
                case VideoPixelFormat::NV21:  pt.shader_mode = 5; supports_y_enhance = true; break;
                case VideoPixelFormat::BGRA32:
                case VideoPixelFormat::RGBA32: pt.shader_mode = 6; break;
                case VideoPixelFormat::PackedYuvG_BR: pt.shader_mode = 7; break;
                case VideoPixelFormat::PackedYuvR_GA: pt.shader_mode = 8; break;
                case VideoPixelFormat::D3D11Texture2D:
                    if (slot.external_format == DXGI_FORMAT_NV12) {
                        pt.shader_mode = 3;
                        supports_y_enhance = true;
                    } else {
                        pt.shader_mode = 6;
                    }
                    break;
                default:
                    pt.shader_mode = 0;
                    break;
                }

                // Sync per-stream preset pass (DCC CS/PS or Camera/Screen RAISR).
                if (slot.active_preset != tile.enhance_preset ||
                    slot.active_large_weights != tile.use_large_raisr_weights) {
                    slot.preset_pass = CreateEnhancePresetPass(tile.enhance_preset, tile.use_large_raisr_weights);
                    slot.active_preset = tile.enhance_preset;
                    slot.active_large_weights = tile.use_large_raisr_weights;
                }

                if (supports_y_enhance && slot.preset_pass && pt.srvs[0]) {
                    ShaderTextureSlot y_in{};
                    y_in.texture = (tile.frame->format == VideoPixelFormat::D3D11Texture2D)
                                       ? (slot.opened_shared_tex ? slot.opened_shared_tex.Get() : slot.external_raw_ptr)
                                       : slot.planes[0].Get();
                    y_in.srv = pt.srvs[0];
                    y_in.width = slot.width;
                    y_in.height = slot.height;
                    y_in.format = DXGI_FORMAT_R8_UNORM;
                    ShaderTextureSlot y_out{};
                    if (slot.preset_pass->Execute(pass_ctx, y_in, y_out) && y_out.IsValid()) {
                        pt.srvs[0] = y_out.srv;
                    }
                }

                // Execute optional user-supplied custom per-stream shader pipeline on primary texture.
                if (tile.custom_stream_pipeline && !tile.custom_stream_pipeline->Empty() && pt.srvs[0]) {
                    ShaderTextureSlot s_in{};
                    s_in.texture = (tile.frame->format == VideoPixelFormat::D3D11Texture2D)
                                       ? (slot.opened_shared_tex ? slot.opened_shared_tex.Get() : slot.external_raw_ptr)
                                       : slot.planes[0].Get();
                    s_in.srv = pt.srvs[0];
                    s_in.width = slot.width;
                    s_in.height = slot.height;
                    s_in.format = (pt.shader_mode == 6) ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM;
                    ShaderTextureSlot s_out{};
                    if (tile.custom_stream_pipeline->Execute(pass_ctx, s_in, s_out) && s_out.IsValid()) {
                        pt.srvs[0] = s_out.srv;
                    }
                }
            }
        }
        prepared.push_back(pt);
    }

    // Step 2: Single Render-Pass compositing ALL visible tiles onto the single CompositeRT.
    float clear_rgba[4];
    ArgbToPremulFloat4(stage_bg_argb, clear_rgba);
    context_->ClearRenderTargetView(composite_rtv_.Get(), clear_rgba);

    ID3D11RenderTargetView* rtv = composite_rtv_.Get();
    context_->OMSetRenderTargets(1, &rtv, nullptr);
    const float blend_factor[4] = {0, 0, 0, 0};
    context_->OMSetBlendState(premul_blend_.Get(), blend_factor, 0xFFFFFFFF);
    context_->RSSetState(rasterizer_.Get());
    context_->IASetInputLayout(fullscreen_layout_.Get());
    UINT stride = sizeof(FullscreenVertex);
    UINT offset = 0;
    ID3D11Buffer* vb = fullscreen_vb_.Get();
    context_->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(fullscreen_vs_.Get(), nullptr, 0);
    context_->PSSetShader(composite_ps_.Get(), nullptr, 0);
    ID3D11SamplerState* smp = linear_sampler_.Get();
    context_->PSSetSamplers(0, 1, &smp);
    ID3D11Buffer* cb = composite_cb_.Get();
    context_->PSSetConstantBuffers(0, 1, &cb);

    for (const auto& pt : prepared) {
        const auto& rc = pt.req->rect;
        const int tw = rc.right - rc.left;
        const int th = rc.bottom - rc.top;
        if (tw <= 0 || th <= 0) continue;

        D3D11_VIEWPORT vp = {};
        vp.TopLeftX = static_cast<float>(rc.left);
        vp.TopLeftY = static_cast<float>(rc.top);
        vp.Width = static_cast<float>(tw);
        vp.Height = static_cast<float>(th);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        TileConstants tc = {};
        tc.mode_and_flags[0] = static_cast<float>(pt.shader_mode);
        tc.mode_and_flags[1] = static_cast<float>(pt.color_space);
        tc.mode_and_flags[2] = pt.alpha_blend;
        tc.mode_and_flags[3] = static_cast<float>((static_cast<int>(pt.req->rotation) / 90) & 3);
        tc.tile_geom[0] = static_cast<float>(tw);
        tc.tile_geom[1] = static_cast<float>(th);
        tc.tile_geom[2] = pt.req->corner_radius;
        tc.tile_geom[3] = pt.req->mirror ? 1.0f : 0.0f;
        ComputeUvTransform(pt.src_w, pt.src_h, tw, th, pt.req->scale_mode, pt.req->rotation, tc.uv_transform);
        ArgbToPremulFloat4(pt.req->placeholder_color, tc.bg_color);

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(context_->Map(composite_cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &tc, sizeof(tc));
            context_->Unmap(composite_cb_.Get(), 0);
        }

        context_->PSSetShaderResources(0, 4, pt.srvs);
        context_->Draw(4, 0);
    }

    ID3D11ShaderResourceView* null_srvs[4] = {nullptr, nullptr, nullptr, nullptr};
    ID3D11RenderTargetView* null_rtv[1] = {nullptr};
    context_->PSSetShaderResources(0, 4, null_srvs);
    context_->OMSetRenderTargets(1, null_rtv, nullptr);

    // Step 3: Optional Post-Composite Shader Pipeline on the single CompositeRT.
    ShaderTextureSlot stage_slot{};
    stage_slot.texture = composite_tex_.Get();
    stage_slot.srv = composite_srv_.Get();
    stage_slot.width = canvas_w;
    stage_slot.height = canvas_h;
    stage_slot.format = DXGI_FORMAT_B8G8R8A8_UNORM;

    out_result = stage_slot;
    if (post_pipeline_ && !post_pipeline_->Empty()) {
        ShaderTextureSlot post_out{};
        if (post_pipeline_->Execute(pass_ctx, stage_slot, post_out) && post_out.IsValid()) {
            out_result = post_out;
        }
    }

    if (FAILED(device_->GetDeviceRemovedReason())) {
        last_hr_ = device_->GetDeviceRemovedReason();
        if (out_device_lost) *out_device_lost = true;
        return false;
    }
    return true;
}

std::wstring VideoD3D11Compositor::DescribeActiveShaders(const std::vector<CompositeTileInput>& tiles) const {
    std::wstring summary;
    std::unordered_set<std::wstring> seen;
    for (const auto& t : tiles) {
        if (t.enhance_preset != VideoEnhancePreset::None) {
            std::wstring name = VideoEnhancePresetName(t.enhance_preset);
            if (seen.insert(name).second) {
                if (!summary.empty()) summary += L", ";
                summary += name;
            }
        }
        if (t.custom_stream_pipeline && !t.custom_stream_pipeline->Empty()) {
            std::wstring desc = t.custom_stream_pipeline->DescribeActivePasses();
            if (!desc.empty() && seen.insert(desc).second) {
                if (!summary.empty()) summary += L", ";
                summary += desc;
            }
        }
    }
    if (post_pipeline_ && !post_pipeline_->Empty()) {
        std::wstring post = post_pipeline_->DescribeActivePasses();
        if (!post.empty()) {
            if (!summary.empty()) summary += L" | Post: ";
            else summary += L"Post: ";
            summary += post;
        }
    }
    return summary.empty() ? L"Composite Only" : summary;
}

}  // namespace nim_video
