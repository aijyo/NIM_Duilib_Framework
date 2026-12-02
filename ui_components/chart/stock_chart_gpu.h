#pragma once

#include <windows.h>
#include <d2d1.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <climits>
#include <cstring>
#include <cwchar>
#include <limits>
#include <new>
#include <string>

namespace ui {

// UI-thread resources for the explicitly selected GPU path. The caller owns the
// returned Direct2D target and releases it and its brushes before resizing or resetting.
class StockChartGpuTexture {
public:
    StockChartGpuTexture() = default;
    ~StockChartGpuTexture() { Reset(); }
    StockChartGpuTexture(const StockChartGpuTexture&) = delete;
    StockChartGpuTexture& operator=(const StockChartGpuTexture&) = delete;

    HRESULT Create(ID2D1Factory* factory, int width, int height, ID2D1RenderTarget** target) {
        if (!target) return E_POINTER;
        *target = nullptr;
        if (!factory) return E_POINTER;
        if (width < 1 || width > INT_MAX / 4 || height < 1) return E_INVALIDARG;

        ResetSurface();
        const bool triedExisting = device_.Get() != nullptr;
        const LUID oldLuid = luid_;
        HRESULT lastFailure = DXGI_ERROR_UNSUPPORTED;
        lastRemoval_ = S_OK;
        if (triedExisting) {
            lastFailure = CreateSurface(factory, device_.Get(), width, height, target);
            if (SUCCEEDED(lastFailure)) return S_OK;
            const HRESULT removed = device_->GetDeviceRemovedReason();
            ResetDevice();
            lastRemoval_ = removed;
        }

        HRESULT hr = LoadRuntime();
        if (FAILED(hr)) return hr;
        ComPtr<IDXGIFactory1> adapters;
        hr = createFactory_(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(adapters.GetAddressOf()));
        if (FAILED(hr)) return hr;
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> candidate;
            hr = adapters->EnumAdapters1(i, candidate.GetAddressOf());
            if (hr == DXGI_ERROR_NOT_FOUND) return lastFailure;
            if (FAILED(hr)) return hr;

            DXGI_ADAPTER_DESC1 desc = {};
            hr = candidate->GetDesc1(&desc);
            if (FAILED(hr)) {
                lastFailure = hr;
                continue;
            }
            if (!Eligible(desc) || (triedExisting && SameLuid(desc.AdapterLuid, oldLuid))) continue;

            // A working D3D device alone does not prove this adapter supports the
            // requested Direct2D texture. Commit only after both surfaces and the target exist.
            HRESULT removed = S_OK;
            hr = TryAdapter(factory, candidate.Get(), desc.AdapterLuid, width, height, target, removed);
            if (SUCCEEDED(hr)) return S_OK;
            if (FAILED(removed)) lastRemoval_ = removed;
            lastFailure = hr;
        }
    }

    // destination is the first pixel of a top-down premultiplied BGRA DIB, not the dirty offset.
    HRESULT Readback(const RECT& dirty, BYTE* destination, int strideBytes) {
        if (!destination) return E_POINTER;
        if (!context_ || !color_ || !staging_) return E_UNEXPECTED;
        if (dirty.left < 0 || dirty.top < 0 || dirty.right < dirty.left || dirty.bottom < dirty.top ||
            dirty.right > width_ || dirty.bottom > height_ || strideBytes < width_ * 4 ||
            static_cast<size_t>(height_) > (std::numeric_limits<size_t>::max)() / static_cast<size_t>(strideBytes))
            return E_INVALIDARG;
        if (dirty.left == dirty.right || dirty.top == dirty.bottom) return S_OK;

        const D3D11_BOX source = {static_cast<UINT>(dirty.left), static_cast<UINT>(dirty.top), 0,
                                  static_cast<UINT>(dirty.right), static_cast<UINT>(dirty.bottom), 1};
        context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, color_.Get(), 0, &source);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT hr = context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr)) return hr;
        const size_t bytes = static_cast<size_t>(dirty.right - dirty.left) * 4;
        if (!mapped.pData || mapped.RowPitch < bytes) {
            context_->Unmap(staging_.Get(), 0);
            return E_FAIL;
        }
        // Map waits for GPU completion. GdiFlush orders the previous host blit before
        // overwriting the DIB. Failed GPU work leaves the existing DIB intact.
        ::GdiFlush();
        const BYTE* pixels = static_cast<const BYTE*>(mapped.pData);
        for (LONG y = dirty.top; y < dirty.bottom; ++y) {
            BYTE* row = destination + static_cast<size_t>(y) * strideBytes + static_cast<size_t>(dirty.left) * 4;
            std::memcpy(row, pixels + static_cast<size_t>(y - dirty.top) * mapped.RowPitch, bytes);
        }
        context_->Unmap(staging_.Get(), 0);
        return S_OK;
    }

    const std::wstring& AdapterName() const { return adapterName_; }
    HRESULT RemovedReason() const { return device_ ? device_->GetDeviceRemovedReason() : lastRemoval_; }

    void ResetSurface() {
        staging_.Reset();
        color_.Reset();
        width_ = height_ = 0;
    }
    void Reset() {
        ResetSurface();
        ResetDevice();
        createDevice_ = nullptr;
        createFactory_ = nullptr;
        if (d3dModule_) ::FreeLibrary(d3dModule_);
        if (dxgiModule_) ::FreeLibrary(dxgiModule_);
        d3dModule_ = dxgiModule_ = nullptr;
    }

private:
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    typedef HRESULT (WINAPI* CreateFactoryFn)(REFIID, void**);

    static bool SameLuid(const LUID& a, const LUID& b) {
        return a.HighPart == b.HighPart && a.LowPart == b.LowPart;
    }
    static bool Eligible(const DXGI_ADAPTER_DESC1& d) {
        // Windows can enumerate the Microsoft Basic Render Driver with the SOFTWARE flag unset.
        return !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && !(d.VendorId == 0x1414 && d.DeviceId == 0x008c) &&
               _wcsicmp(d.Description, L"Microsoft Basic Render Driver") != 0;
    }
    void ResetDevice() {
        context_.Reset();
        device_.Reset();
        adapterName_.clear();
        luid_ = LUID{};
        lastRemoval_ = S_OK;
    }

    static HRESULT LoadSystemModule(const wchar_t* name, HMODULE& module) {
        if (module) return S_OK;
        wchar_t path[MAX_PATH];
        const UINT length = ::GetSystemDirectoryW(path, _countof(path));
        if (!length) return HRESULT_FROM_WIN32(::GetLastError());
        const size_t suffix = std::wcslen(name);
        if (length >= _countof(path) || suffix + 2 > _countof(path) - length)
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        path[length] = L'\\';
        std::memcpy(path + length + 1, name, (suffix + 1) * sizeof(wchar_t));
        module = ::LoadLibraryW(path);
        return module ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
    }
    HRESULT LoadRuntime() {
        if (createDevice_ && createFactory_) return S_OK;
        HRESULT hr = LoadSystemModule(L"d3d11.dll", d3dModule_);
        if (FAILED(hr)) return hr;
        hr = LoadSystemModule(L"dxgi.dll", dxgiModule_);
        if (FAILED(hr)) return hr;
        createDevice_ = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(::GetProcAddress(d3dModule_, "D3D11CreateDevice"));
        createFactory_ = reinterpret_cast<CreateFactoryFn>(::GetProcAddress(dxgiModule_, "CreateDXGIFactory1"));
        return createDevice_ && createFactory_ ? S_OK : HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }

    HRESULT TryAdapter(ID2D1Factory* factory, IDXGIAdapter1* adapter, const LUID& expected, int width,
                       int height, ID2D1RenderTarget** target, HRESULT& removal) {
        removal = S_OK;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        // Explicit adapter selection requires D3D_DRIVER_TYPE_UNKNOWN. Verify the actual device below.
        // This device and every resource created on it are used only by the owning UI thread.
        // Avoid per-device locking and driver helper threads for this synchronous readback path.
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
                           D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
        HRESULT hr = createDevice_(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                                   nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
        if (FAILED(hr)) return hr;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> actual;
        ComPtr<IDXGIAdapter1> actual1;
        DXGI_ADAPTER_DESC1 desc = {};
        hr = device.As(&dxgi);
        if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(actual.GetAddressOf());
        if (SUCCEEDED(hr)) hr = actual.As(&actual1);
        if (SUCCEEDED(hr)) hr = actual1->GetDesc1(&desc);
        if (FAILED(hr)) return hr;
        if (!Eligible(desc) || !SameLuid(expected, desc.AdapterLuid)) return DXGI_ERROR_UNSUPPORTED;

        std::wstring name;
        try { name.assign(desc.Description); }
        catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
        hr = CreateSurface(factory, device.Get(), width, height, target);
        if (FAILED(hr)) {
            removal = device->GetDeviceRemovedReason();
            return hr;
        }
        device_ = device;
        context_ = context;
        luid_ = desc.AdapterLuid;
        adapterName_.swap(name);
        lastRemoval_ = S_OK;
        return S_OK;
    }

    HRESULT CreateSurface(ID2D1Factory* factory, ID3D11Device* device, int width, int height,
                          ID2D1RenderTarget** target) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> color, staging;
        HRESULT hr = device->CreateTexture2D(&desc, nullptr, color.GetAddressOf());
        if (FAILED(hr)) return hr;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        hr = device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
        if (FAILED(hr)) return hr;
        ComPtr<IDXGISurface> surface;
        hr = color.As(&surface);
        if (FAILED(hr)) return hr;
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_HARDWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        ComPtr<ID2D1RenderTarget> output;
        hr = factory->CreateDxgiSurfaceRenderTarget(surface.Get(), props, output.GetAddressOf());
        if (FAILED(hr)) return hr;
        color_ = color;
        staging_ = staging;
        width_ = width;
        height_ = height;
        *target = output.Detach();
        return S_OK;
    }

    HMODULE d3dModule_ = nullptr, dxgiModule_ = nullptr;
    PFN_D3D11_CREATE_DEVICE createDevice_ = nullptr;
    CreateFactoryFn createFactory_ = nullptr;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<ID3D11Texture2D> color_, staging_;
    int width_ = 0, height_ = 0;
    LUID luid_ = {};
    std::wstring adapterName_;
    HRESULT lastRemoval_ = S_OK;
};
} // namespace ui
