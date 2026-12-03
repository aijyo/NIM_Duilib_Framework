#include "stdafx.h"
#include "stock_chart_renderer.h"
#include "stock_chart_gpu.h"
#include "stock_chart_profile.h"

#include <d2d1.h>
#include <wincodec.h>
#include <gdiplus.h>
#include <limits>
#include <wrl/client.h>
#include <cmath>

#pragma comment(lib, "uuid.lib")

namespace ui {
namespace {

using Microsoft::WRL::ComPtr;

bool AxisAligned(const ChartSegment& s) { return s.a.x == s.b.x || s.a.y == s.b.y; }

ChartRect StrokeBounds(const ChartSegment& s, float width) {
    const float half = width * .5f;
    if (s.a.x == s.b.x)
        return {s.a.x - half, (std::min)(s.a.y, s.b.y), s.a.x + half, (std::max)(s.a.y, s.b.y)};
    return {(std::min)(s.a.x, s.b.x), s.a.y - half, (std::max)(s.a.x, s.b.x), s.a.y + half};
}

float PixelEdge(float value) { return std::floor(value + .5f); }

RECT PixelBounds(const ChartRect& r, const RECT& clip) {
    const auto bound = [](float x, LONG lo, LONG hi) -> LONG {
        if (!(x > static_cast<float>(lo))) return lo;
        if (x >= static_cast<float>(hi)) return hi;
        return static_cast<LONG>(PixelEdge(x));
    };
    return {bound(r.left,clip.left,clip.right), bound(r.top,clip.top,clip.bottom),
            bound(r.right,clip.left,clip.right), bound(r.bottom,clip.top,clip.bottom)};
}

// One coverage byte per pixel in the current plot clip, reused across dense
// one-pixel curves. Combining coverage before blending avoids dark seams where
// adjacent segments share their end pixels or cross the same pixel column.
class ThinStrokeMask {
public:
    bool Build(const ChartPoint* points, size_t count, const RECT& clip) {
        stock_profile::Scope profile(stock_profile::Stage::MaskBuild);
        ChartRect area = {points[0].x, points[0].y, points[0].x, points[0].y};
        for (size_t i = 1; i < count; ++i) {
            area.left = (std::min)(area.left, points[i].x);
            area.right = (std::max)(area.right, points[i].x);
            area.top = (std::min)(area.top, points[i].y);
            area.bottom = (std::max)(area.bottom, points[i].y);
        }
        // Include both neighboring AA samples. Leave exactly aligned geometry
        // at its original coordinates when restricting the upload to this box.
        area.left -= 1.5f; area.top -= 1.5f;
        area.right += 1.5f; area.bottom += 1.5f;
        bounds = PixelBounds(area, clip);
        const int w = Width(), h = Height();
        if (w <= 0 || h <= 0) return true;
        try {
            coverage.assign(static_cast<size_t>(w) * h, 0);
        } catch (const std::bad_alloc&) {
            return false; // Keep the backend's ordinary geometry path available.
        }
        for (size_t i = 1; i < count; ++i) {
            const auto a = points[i - 1], b = points[i];
            if (std::fabs(b.y - a.y) > std::fabs(b.x - a.x))
                Segment<true>(a.y, a.x, b.y, b.x);
            else
                Segment<false>(a.x, a.y, b.x, b.y);
        }
        return true;
    }
    RECT bounds = {};
    std::vector<BYTE> coverage;
    int Width() const { return bounds.right - bounds.left; }
    int Height() const { return bounds.bottom - bounds.top; }

private:
    template<bool Vertical>
    void Segment(float u0, float v0, float u1, float v1) {
        if (u0 > u1) { std::swap(u0,u1); std::swap(v0,v1); }
        const LONG start = Vertical ? bounds.top : bounds.left;
        const LONG end = Vertical ? bounds.bottom : bounds.right;
        if (!(u1 > u0) || u1 < start || u0 >= end) return;
        const LONG minorStart = Vertical ? bounds.left : bounds.top;
        const int dimension = Vertical ? Width() : Height();
        if ((std::max)(v0,v1) < minorStart - .5f ||
            (std::min)(v0,v1) >= minorStart + dimension + .5f) return;
        const int first = u0 < start ? start : static_cast<int>(std::floor(u0));
        const int last = u1 >= end ? end-1 : static_cast<int>(std::floor(u1));
        const double slope = (double(v1) - v0) / (double(u1) - u0);
        const int w = Width(), step = Vertical ? 1 : w;
        for (int u = first; u <= last; ++u) {
            // Compute from the original segment so a partial redraw has exactly
            // the same subpixel phase as a full redraw.
            const double center = (std::max)(double(u0), (std::min)(double(u1), u + .5));
            const double v = (v0 - minorStart - .5) + (center - u0) * slope;
            if (!(v > -1. && v < dimension)) continue;
            const int base = static_cast<int>(v + 1.) - 1;
            const int upper = static_cast<int>((v - base) * 255. + .5);
            const size_t offset = Vertical ? static_cast<size_t>(u - start) * w : u - start;
            if (base >= 0) {
                BYTE& value = coverage[offset + static_cast<size_t>(base) * step];
                value = (std::max)(value, static_cast<BYTE>(255 - upper));
            }
            if (base + 1 < dimension) {
                BYTE& value = coverage[offset + static_cast<size_t>(base + 1) * step];
                value = (std::max)(value, static_cast<BYTE>(upper));
            }
        }
    }
};

// Multiply two channel pairs (RB or AG) by their coverage, rounding /255.
DWORD BlendPair(DWORD src, DWORD dst, unsigned alpha) {
    const DWORD mask = 0x00ff00ff;
    DWORD sum = (src & mask) * alpha + (dst & mask) * (255 - alpha) + 0x00800080;
    return ((sum + ((sum >> 8) & mask)) >> 8) & mask;
}

class ChartSurface {
public:
    ChartSurface() : dc(nullptr), width(0), height(0), bitmap_(nullptr), original_(nullptr),
                     pixels_(nullptr) {}
    ~ChartSurface() { Reset(); }

    bool Resize(int w, int h, bool share) {
        if (w == width && h == height && pixels_ && share == section_requested_) return true;
        Reset();
        if (w <= 0 || h <= 0 || w > INT_MAX / 4 ||
            static_cast<size_t>(h) > (std::numeric_limits<size_t>::max)() / (4u * w)) return false;
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        dc = ::CreateCompatibleDC(nullptr);
        if (!dc) return false;
        void* bits = nullptr;
        section_requested_ = share;
        if (share) {
            const ULONGLONG bytes = static_cast<ULONGLONG>(w) * h * 4;
            section_ = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                            DWORD(bytes >> 32), DWORD(bytes), nullptr);
            section_result_ = section_ ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
        }
        bitmap_ = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, section_, 0);
        if (!bitmap_ && section_) {
            section_result_ = HRESULT_FROM_WIN32(::GetLastError());
            ::CloseHandle(section_);
            section_ = nullptr;
            bitmap_ = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        }
        if (!bitmap_ || !bits) return false;
        original_ = ::SelectObject(dc, bitmap_);
        if (!original_ || original_ == HGDI_ERROR) return false;
        pixels_ = static_cast<BYTE*>(bits);
        width = w;
        height = h;
        return true;
    }

    void Clear(const RECT& dirty) {
        // The previous paint may have submitted a buffered GDI blit from this DIB.
        ::GdiFlush();
        const size_t bytes = static_cast<size_t>(dirty.right - dirty.left) * 4;
        for (LONG y = dirty.top; y < dirty.bottom; ++y) {
            memset(pixels_ + (static_cast<size_t>(y) * width + dirty.left) * 4, 0, bytes);
        }
    }

    HANDLE SharedSection() const { return section_; }
    HRESULT SectionResult() const { return FAILED(section_result_) ? section_result_ : E_FAIL; }
    BYTE* Pixels() const { return pixels_; }
    HDC dc;
    int width, height;

private:
    void Reset() {
        if (original_ && original_ != HGDI_ERROR) ::SelectObject(dc, original_);
        if (bitmap_) ::DeleteObject(bitmap_);
        if (section_) ::CloseHandle(section_);
        section_ = nullptr;
        if (dc) ::DeleteDC(dc);
        dc = nullptr;
        original_ = nullptr;
        bitmap_ = nullptr;
        pixels_ = nullptr;
        width = height = 0;
    }
    HANDLE section_ = nullptr;
    bool section_requested_ = false;
    HRESULT section_result_ = S_OK;
    HBITMAP bitmap_;
    HGDIOBJ original_;
    BYTE* pixels_;
};

struct CpuScratch {
    std::vector<Gdiplus::PointF> points;
    std::vector<Gdiplus::RectF> rects;
    ThinStrokeMask thin;
};

class CpuCanvas : public ChartCanvas {
public:
    CpuCanvas(ChartSurface& surface, const RECT& dirty, CpuScratch& scratch)
        : dirty_(dirty), surface_(surface), scratch_(scratch),
          bitmap_(surface.width, surface.height, surface.width * 4, PixelFormat32bppPARGB,
                  surface.Pixels()), graphics_(&bitmap_), ok_(true) {
        Check(bitmap_.GetLastStatus());
        Check(graphics_.GetLastStatus());
        Check(graphics_.SetPageUnit(Gdiplus::UnitPixel));
        Check(graphics_.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias));
        Check(graphics_.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf));
        ResetClip();
    }

    bool Good() const { return ok_; }
    const RECT& Dirty() const override { return dirty_; }

    void ResetClip() override {
        pixel_clip_ = dirty_;
        Check(graphics_.SetClip(Gdiplus::Rect(dirty_.left, dirty_.top, dirty_.right - dirty_.left,
                                               dirty_.bottom - dirty_.top)));
    }
    void Clip(const ChartRect& rect) override {
        ResetClip();
        pixel_clip_ = PixelBounds(rect, dirty_);
        Check(graphics_.SetClip(Gdiplus::RectF(rect.left, rect.top, rect.right - rect.left,
                                               rect.bottom - rect.top), Gdiplus::CombineModeIntersect));
    }

    void Lines(const ChartSegment* lines, size_t count, DWORD color, float width) override {
        if (!count || width <= 0) return;
        if ((color >> 24) == 255 && std::all_of(lines, lines + count, AxisAligned)) {
            graphics_.Flush(Gdiplus::FlushIntentionSync);
            for (size_t i = 0; i < count; ++i) FillPixels(StrokeBounds(lines[i], width), color);
            return;
        }
        // All candle shadows in a series are vertical. Submit their flat-ended
        // strokes in one fill, avoiding two native path calls for each candle.
        if (std::all_of(lines, lines + count, [](const ChartSegment& s) { return s.a.x == s.b.x; })) {
            auto& batch = scratch_.rects;
            batch.resize(count);
            for (size_t i = 0; i < count; ++i) {
                const auto& s = lines[i];
                batch[i] = Gdiplus::RectF(s.a.x - width * .5f, (std::min)(s.a.y, s.b.y),
                                          width, std::abs(s.b.y - s.a.y));
            }
            Gdiplus::SolidBrush brush(color);
            Check(graphics_.FillRectangles(&brush, batch.data(), static_cast<INT>(count)));
            return;
        }
        Gdiplus::GraphicsPath path;
        for (size_t i = 0; i < count; ++i) {
            const auto& line = lines[i];
            Check(path.StartFigure());
            Check(path.AddLine(line.a.x, line.a.y, line.b.x, line.b.y));
        }
        Gdiplus::Pen pen(color, width);
        Check(graphics_.DrawPath(&pen, &path));
    }
    void Rectangles(const ChartRect* rects, size_t count, DWORD color) override {
        if (!count) return;
        // Opaque axis-aligned price bodies, volumes and the background need no
        // antialiasing. Write the same pixel-snapped spans that the D2D path uses.
        if ((color >> 24) == 255) {
            graphics_.Flush(Gdiplus::FlushIntentionSync);
            for (size_t i = 0; i < count; ++i) FillPixels(rects[i], color);
            return;
        }
        auto& batch = scratch_.rects;
        batch.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const auto& r = rects[i];
            batch[i] = Gdiplus::RectF(r.left, r.top, r.right - r.left, r.bottom - r.top);
        }
        Gdiplus::SolidBrush brush(color);
        Check(graphics_.FillRectangles(&brush, batch.data(), static_cast<INT>(count)));
    }
    void Polyline(const ChartPoint* points, size_t count, DWORD color, float width) override {
        if (count < 2 || width <= 0) return;
        if (::IsRectEmpty(&pixel_clip_)) return;
        if (count >= 128 && width == 1.f && (color >> 24) == 255 &&
            scratch_.thin.Build(points, count, pixel_clip_)) {
            auto& mask = scratch_.thin;
            if (::IsRectEmpty(&mask.bounds)) return;
            graphics_.Flush(Gdiplus::FlushIntentionSync);
            const BYTE* src = mask.coverage.data();
            for (LONG y = mask.bounds.top; y < mask.bounds.bottom; ++y) {
                DWORD* dst = reinterpret_cast<DWORD*>(surface_.Pixels()) +
                             static_cast<size_t>(y) * surface_.width + mask.bounds.left;
                for (int x = 0; x < mask.Width(); ++x) {
                    const unsigned alpha = src[x];
                    if (alpha == 255) dst[x] = color;
                    else if (alpha) dst[x] = BlendPair(color, dst[x], alpha) |
                                             (BlendPair(color >> 8, dst[x] >> 8, alpha) << 8);
                }
                src += mask.Width();
            }
            return;
        }
        CopyPoints(points, count);
        Gdiplus::Pen pen(color, width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Check(graphics_.DrawLines(&pen, scratch_.points.data(), static_cast<INT>(count)));
    }
    void Area(const ChartPoint* points, size_t count, float baseline,
              const ChartGradient& gradient) override {
        if (count < 2) return;
        CopyPoints(points, count);
        auto& batch = scratch_.points;
        batch.emplace_back(points[count - 1].x, baseline);
        batch.emplace_back(points[0].x, baseline);
        Gdiplus::GraphicsPath path;
        Check(path.AddPolygon(batch.data(), static_cast<INT>(batch.size())));
        if (gradient.top_y == gradient.bottom_y || gradient.top_color == gradient.bottom_color) {
            Gdiplus::SolidBrush brush(gradient.top_color);
            Check(graphics_.FillPath(&brush, &path));
            return;
        }
        // GDI+ linear brushes tile outside their endpoints. Extend them to cover
        // the surface, repeating the endpoint colors to match D2D's clamp mode.
        const bool forward = gradient.top_y < gradient.bottom_y;
        const float y1 = forward ? gradient.top_y : gradient.bottom_y;
        const float y2 = forward ? gradient.bottom_y : gradient.top_y;
        const float start = (std::min)(y1, 0.f);
        const float end = (std::max)(y2, static_cast<float>(bitmap_.GetHeight()));
        const Gdiplus::Color first(forward ? gradient.top_color : gradient.bottom_color);
        const Gdiplus::Color last(forward ? gradient.bottom_color : gradient.top_color);
        Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(0, start), Gdiplus::PointF(0, end),
                                           first, last);
        if (start != y1 || end != y2) {
            Gdiplus::Color colors[4] = {first};
            Gdiplus::REAL positions[4] = {0};
            INT n = 1;
            if (start < y1) {
                positions[n] = (y1 - start) / (end - start);
                colors[n++] = first;
            }
            if (end > y2) {
                positions[n] = (y2 - start) / (end - start);
                colors[n++] = last;
            }
            positions[n] = 1;
            colors[n++] = last;
            Check(brush.SetInterpolationColors(colors, positions, n));
        }
        Check(graphics_.FillPath(&brush, &path));
    }
    void Dots(const ChartPoint* points, size_t count, DWORD color, float radius) override {
        if (!count || radius <= 0) return;
        Gdiplus::SolidBrush brush(color);
        for (size_t i = 0; i < count; ++i)
            Check(graphics_.FillEllipse(&brush, points[i].x - radius, points[i].y - radius,
                                        2 * radius, 2 * radius));
    }
private:
    void FillPixels(const ChartRect& rect, DWORD color) {
        if (::IsRectEmpty(&pixel_clip_)) return;
        const RECT r = PixelBounds(rect, pixel_clip_);
        const LONG width = r.right - r.left;
        if (width <= 0 || r.bottom <= r.top) return;
        auto* pixels = reinterpret_cast<DWORD*>(surface_.Pixels()) + r.left;
        if (width == 1) {
            for (LONG y = r.top; y < r.bottom; ++y)
                pixels[static_cast<size_t>(y) * surface_.width] = color;
        } else {
            for (LONG y = r.top; y < r.bottom; ++y)
                std::fill_n(pixels + static_cast<size_t>(y) * surface_.width, width, color);
        }
    }
    void Check(Gdiplus::Status status) { if (status != Gdiplus::Ok) ok_ = false; }
    void CopyPoints(const ChartPoint* points, size_t count) {
        auto& batch = scratch_.points;
        batch.resize(count);
        for (size_t i = 0; i < count; ++i)
            batch[i] = Gdiplus::PointF(points[i].x, points[i].y);
    }
    RECT dirty_, pixel_clip_;
    ChartSurface& surface_;
    CpuScratch& scratch_;
    Gdiplus::Bitmap bitmap_;
    Gdiplus::Graphics graphics_;
    bool ok_;
};

// Resolve Direct2D only when selected. CPU-only hosts have no d2d1.dll import.
HRESULT LoadSystemLibrary(const wchar_t* filename, HMODULE& module) {
    if (module) return S_OK;
    wchar_t directory[MAX_PATH];
    const UINT length = ::GetSystemDirectoryW(directory, MAX_PATH);
    if (!length) return HRESULT_FROM_WIN32(::GetLastError());
    if (length >= MAX_PATH) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    module = ::LoadLibraryW((std::wstring(directory, length) + L"\\" + filename).c_str());
    return module ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
}

class D2dDevice {
public:
    ~D2dDevice() {
        ResetTarget();
        gpu.Reset();
        line_style.Reset();
        factory.Reset();
        if (wic_module_) ::FreeLibrary(wic_module_);
        if (module_) ::FreeLibrary(module_);
    }
    HRESULT Prepare(ChartSurface& surface, ChartRenderTarget kind) {
        if (!factory) {
            HRESULT load = LoadSystemLibrary(L"d2d1.dll", module_);
            if (FAILED(load)) return load;
            typedef HRESULT(WINAPI* CreateFactory)(D2D1_FACTORY_TYPE, REFIID,
                                                  const D2D1_FACTORY_OPTIONS*, void**);
            auto create = reinterpret_cast<CreateFactory>(::GetProcAddress(module_, "D2D1CreateFactory"));
            if (!create) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
            HRESULT hr = create(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                                reinterpret_cast<void**>(factory.GetAddressOf()));
            if (FAILED(hr)) return hr;
        }
        if (!line_style) {
            auto style = D2D1::StrokeStyleProperties();
            style.lineJoin = D2D1_LINE_JOIN_ROUND;
            HRESULT hr = factory->CreateStrokeStyle(style, nullptr, 0, line_style.GetAddressOf());
            if (FAILED(hr)) return hr;
        }
        if (!target) {
            HRESULT hr;
            if (kind == ChartRenderTarget::Direct2DHardwareTexture) {
                hr = gpu.Create(factory.Get(), surface.width, surface.height, target.GetAddressOf());
            } else if (kind == ChartRenderTarget::Direct2DSharedBitmap) {
                hr = PrepareWic(surface);
            } else {
                const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
                hr = factory->CreateDCRenderTarget(&properties, dc_target.GetAddressOf());
                if (SUCCEEDED(hr)) target = dc_target;
            }
            if (FAILED(hr)) return hr;
        }
        if (!solid) return target->CreateSolidColorBrush(D2D1::ColorF(0u), solid.GetAddressOf());
        return S_OK;
    }
    void ResetTarget() {
        for (auto& bitmap : mask_bitmaps_) bitmap.Reset();
        mask_disabled_ = false;
        gradient_brush.Reset();
        solid.Reset();
        target.Reset();
        dc_target.Reset();
        wic_bitmap_.Reset();
        gpu.ResetSurface();
    }
    static D2D1_COLOR_F Color(DWORD argb) {
        return D2D1::ColorF(argb & 0xffffff, static_cast<float>(argb >> 24) / 255.0f);
    }
    ID2D1Brush* Solid(DWORD argb) {
        solid->SetColor(Color(argb));
        return solid.Get();
    }
    bool MaskAvailable() const { return !mask_disabled_; }
    void BeginMaskBatch(bool hardware) {
        mask_slots_ = hardware ? _countof(mask_bitmaps_) : 1;
        next_mask_ = 0;
    }
    bool PaintMask(const ThinStrokeMask& mask, DWORD color) {
        if (::IsRectEmpty(&mask.bounds)) return true;
        // A full chart draw can reference both moving averages and the navigator
        // before EndDraw. Keep three lazy GPU slots so those draws do not overwrite
        // an in-flight texture. WIC and the compatibility DC reuse just one slot.
        auto& bitmap = mask_bitmaps_[next_mask_];
        next_mask_ = (next_mask_ + 1) % mask_slots_;
        const auto size = D2D1::SizeU(mask.Width(), mask.Height());
        const auto capacity = bitmap ? bitmap->GetPixelSize() : D2D1::SizeU(0, 0);
        if (capacity.width < size.width || capacity.height < size.height) {
            const auto props = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            const auto needed = D2D1::SizeU((std::max)(capacity.width, size.width),
                                            (std::max)(capacity.height, size.height));
            if (FAILED(target->CreateBitmap(needed, props, bitmap.ReleaseAndGetAddressOf()))) {
                mask_disabled_ = true;
                return false;
            }
        }
        const D2D1_RECT_U update = {0, 0, size.width, size.height};
        HRESULT upload;
        {
            stock_profile::Scope profile(stock_profile::Stage::MaskUpload);
            upload = bitmap->CopyFromMemory(&update, mask.coverage.data(), size.width);
        }
        if (FAILED(upload)) {
            mask_disabled_ = true;
            return false;
        }
        const auto dst = D2D1::RectF(float(mask.bounds.left), float(mask.bounds.top),
                                     float(mask.bounds.right), float(mask.bounds.bottom));
        const auto src = D2D1::RectF(0, 0, float(size.width), float(size.height));
        // AA lives in the opacity texture itself; Direct2D requires aliased geometry
        // state for FillOpacityMask. Other chart geometry keeps per-primitive AA.
        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        target->FillOpacityMask(bitmap.Get(), Solid(color), D2D1_OPACITY_MASK_CONTENT_GRAPHICS,
                                &dst, &src);
        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        return true;
    }
    HRESULT Gradient(const ChartGradient& spec, ID2D1Brush** out) {
        if (spec.top_y == spec.bottom_y || spec.top_color == spec.bottom_color) {
            *out = Solid(spec.top_color);
            return S_OK;
        }
        if (!gradient_brush || top_color_ != spec.top_color || bottom_color_ != spec.bottom_color) {
            const D2D1_GRADIENT_STOP stops[] = {
                {0.f, Color(spec.top_color)}, {1.f, Color(spec.bottom_color)}
            };
            ComPtr<ID2D1GradientStopCollection> collection;
            HRESULT hr = target->CreateGradientStopCollection(stops, 2, collection.GetAddressOf());
            if (FAILED(hr)) return hr;
            const auto props = D2D1::LinearGradientBrushProperties(
                D2D1::Point2F(0, spec.top_y), D2D1::Point2F(0, spec.bottom_y));
            hr = target->CreateLinearGradientBrush(props, collection.Get(),
                                                  gradient_brush.ReleaseAndGetAddressOf());
            if (FAILED(hr)) return hr;
            top_color_ = spec.top_color;
            bottom_color_ = spec.bottom_color;
        } else {
            gradient_brush->SetStartPoint(D2D1::Point2F(0, spec.top_y));
            gradient_brush->SetEndPoint(D2D1::Point2F(0, spec.bottom_y));
        }
        *out = gradient_brush.Get();
        return S_OK;
    }

    StockChartGpuTexture gpu;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1DCRenderTarget> dc_target;
    ComPtr<ID2D1SolidColorBrush> solid;
    ComPtr<ID2D1StrokeStyle> line_style;
private:
    HRESULT PrepareWic(ChartSurface& surface) {
        if (!surface.SharedSection()) return surface.SectionResult();
        HRESULT load = LoadSystemLibrary(L"windowscodecs.dll", wic_module_);
        if (FAILED(load)) return load;
        typedef HRESULT (WINAPI *CreateFromSection)(UINT, UINT, REFWICPixelFormatGUID,
            HANDLE, UINT, UINT, WICSectionAccessLevel, IWICBitmap**);
        auto create = reinterpret_cast<CreateFromSection>(
            ::GetProcAddress(wic_module_, "WICCreateBitmapFromSectionEx"));
        if (!create) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        HRESULT hr = create(surface.width, surface.height, GUID_WICPixelFormat32bppPBGRA,
                            surface.SharedSection(), static_cast<UINT>(surface.width) * 4, 0,
                            WICSectionAccessLevelReadWrite, wic_bitmap_.ReleaseAndGetAddressOf());
        if (FAILED(hr)) return hr;
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        hr = factory->CreateWicBitmapRenderTarget(wic_bitmap_.Get(), properties, target.GetAddressOf());
        if (FAILED(hr)) wic_bitmap_.Reset();
        return hr;
    }
    HMODULE wic_module_ = nullptr;
    ComPtr<IWICBitmap> wic_bitmap_;
    ComPtr<ID2D1Bitmap> mask_bitmaps_[3];
    size_t next_mask_ = 0, mask_slots_ = 1;
    bool mask_disabled_ = false;
    ComPtr<ID2D1LinearGradientBrush> gradient_brush;
    HMODULE module_ = nullptr;
    DWORD top_color_ = 0, bottom_color_ = 0;
};

class D2dCanvas : public ChartCanvas {
public:
    D2dCanvas(D2dDevice& device, const RECT& dirty, ThinStrokeMask& mask)
        : device_(device), dirty_(dirty), pixel_clip_(dirty), mask_(mask), has_clip_(false), result_(S_OK) {}
    const RECT& Dirty() const override { return dirty_; }
    HRESULT Result() const { return result_; }
    void ResetClip() override {
        if (has_clip_) device_.target->PopAxisAlignedClip();
        has_clip_ = false;
        pixel_clip_ = dirty_;
    }
    void Clip(const ChartRect& rect) override {
        ResetClip();
        pixel_clip_ = PixelBounds(rect, dirty_);
        device_.target->PushAxisAlignedClip(D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom),
                                            D2D1_ANTIALIAS_MODE_ALIASED);
        has_clip_ = true;
    }
    void Lines(const ChartSegment* lines, size_t count, DWORD color, float width) override {
        if (!count || width <= 0) return;
        auto* brush = device_.Solid(color);
        stock_profile::Scope profile(stock_profile::Stage::DrawBase);
        if ((color >> 24) == 255 && std::all_of(lines, lines + count, AxisAligned)) {
            for (size_t i = 0; i < count; ++i) FillSnapped(StrokeBounds(lines[i], width), brush);
            return;
        }
        // Direct2D buffers these simple primitives until EndDraw.
        for (size_t i = 0; i < count; ++i)
            device_.target->DrawLine(Point(lines[i].a), Point(lines[i].b), brush, width);
    }
    void Rectangles(const ChartRect* rects, size_t count, DWORD color) override {
        if (!count) return;
        auto* brush = device_.Solid(color);
        stock_profile::Scope profile(stock_profile::Stage::DrawBase);
        for (size_t i = 0; i < count; ++i) {
            const auto& r = rects[i];
            if ((color >> 24) == 255) FillSnapped(r, brush);
            else device_.target->FillRectangle(D2D1::RectF(r.left, r.top, r.right, r.bottom), brush);
        }
    }
    void Polyline(const ChartPoint* points, size_t count, DWORD color, float width) override {
        if (count < 2 || width <= 0) return;
        if (::IsRectEmpty(&pixel_clip_)) return;
        if (count >= 128 && width == 1.f && (color >> 24) == 255 && device_.MaskAvailable() &&
            mask_.Build(points, count, pixel_clip_) && device_.PaintMask(mask_, color)) return;
        ComPtr<ID2D1PathGeometry> path;
        MakePath(points, count, nullptr, &path);
        if (SUCCEEDED(result_))
            device_.target->DrawGeometry(path.Get(), device_.Solid(color), width, device_.line_style.Get());
    }
    void Area(const ChartPoint* points, size_t count, float baseline,
              const ChartGradient& gradient) override {
        if (count < 2) return;
        ComPtr<ID2D1PathGeometry> path;
        MakePath(points, count, &baseline, &path);
        if (FAILED(result_)) return;
        ID2D1Brush* brush = nullptr;
        result_ = device_.Gradient(gradient, &brush);
        if (SUCCEEDED(result_)) device_.target->FillGeometry(path.Get(), brush);
    }
    void Dots(const ChartPoint* points, size_t count, DWORD color, float radius) override {
        if (!count || radius <= 0) return;
        auto* brush = device_.Solid(color);
        for (size_t i = 0; i < count; ++i)
            device_.target->FillEllipse(D2D1::Ellipse(Point(points[i]), radius, radius), brush);
    }

private:
    void FillSnapped(const ChartRect& r, ID2D1Brush* brush) {
        device_.target->FillRectangle(D2D1::RectF(PixelEdge(r.left), PixelEdge(r.top),
                                      PixelEdge(r.right), PixelEdge(r.bottom)), brush);
    }
    static D2D1_POINT_2F Point(const ChartPoint& p) { return D2D1::Point2F(p.x, p.y); }
    void MakePath(const ChartPoint* points, size_t count, const float* baseline, ID2D1PathGeometry** path) {
        if (FAILED(result_)) return;
        result_ = device_.factory->CreatePathGeometry(path);
        if (FAILED(result_)) return;
        ComPtr<ID2D1GeometrySink> sink;
        result_ = (*path)->Open(sink.GetAddressOf());
        if (FAILED(result_)) return;
        // Align the vertical sides of the filled area to pixel boundaries. A
        // fractional closing edge can get different hardware AA coverage when clipped.
        const auto vertex = [&](size_t i) {
            auto p = Point(points[i]);
            if (baseline && (i == 0 || i == count - 1)) p.x = PixelEdge(p.x);
            return p;
        };
        sink->BeginFigure(vertex(0), baseline ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        D2D1_POINT_2F block[128];
        for (size_t i = 1; i < count;) {
            const auto n = (std::min)(count - i, _countof(block));
            for (size_t k = 0; k < n; ++k) block[k] = vertex(i + k);
            sink->AddLines(block, static_cast<UINT32>(n));
            i += n;
        }
        if (baseline) {
            sink->AddLine(D2D1::Point2F(vertex(count - 1).x, *baseline));
            sink->AddLine(D2D1::Point2F(vertex(0).x, *baseline));
        }
        sink->EndFigure(baseline ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        result_ = sink->Close();
    }
    D2dDevice& device_;
    RECT dirty_, pixel_clip_;
    ThinStrokeMask& mask_;
    bool has_clip_;
    HRESULT result_;
};

}  // namespace

struct StockChartRenderer::Impl {
    using Draw = std::function<void(ChartCanvas&)>;

    ChartSurface surface;
    CpuScratch scratch;
    D2dDevice device;
    ChartBackend requested = ChartBackend::Auto;
    ChartRenderTarget candidate = ChartRenderTarget::CpuDib;
    ChartRenderTarget actual = ChartRenderTarget::None;
    HRESULT fallback = S_OK, hardware_result = S_FALSE;
    bool valid = false;

    void Configure(ChartBackend backend) {
        device.ResetTarget();
        if (backend != requested) device.gpu.Reset();
        requested = backend;
        if (backend == ChartBackend::Direct2DHardware)
            candidate = ChartRenderTarget::Direct2DHardwareTexture;
        else if (backend == ChartBackend::Direct2D)
            candidate = ChartRenderTarget::Direct2DSharedBitmap;
        else
            candidate = ChartRenderTarget::CpuDib;
        valid = false;
        actual = ChartRenderTarget::None;
        hardware_result = S_FALSE;
        fallback = S_OK;
    }

    HRESULT DrawDirect(const RECT& dirty, const Draw& draw) {
        const bool legacy = candidate == ChartRenderTarget::Direct2DDeviceContext;
        const bool shared = candidate == ChartRenderTarget::Direct2DSharedBitmap;
        // GDI applies the dirty clip to the DC writeback. Keep the D2D target
        // origin fixed so partial updates rasterize native path joins identically.
        struct SavedDc {
            HDC dc;
            int saved;
            ~SavedDc() { if (saved) ::RestoreDC(dc, saved); }
        } dc = {surface.dc, 0};
        HRESULT hr;
        {
            stock_profile::Scope profile(stock_profile::Stage::D2DBind);
            hr = device.Prepare(surface, candidate);
            if (FAILED(hr)) return hr;
            if (legacy) {
                dc.saved = ::SaveDC(surface.dc);
                if (!dc.saved || ::IntersectClipRect(surface.dc, dirty.left, dirty.top,
                                                     dirty.right, dirty.bottom) == ERROR) return E_FAIL;
                const RECT full = {0, 0, surface.width, surface.height};
                hr = device.dc_target->BindDC(surface.dc, &full);
                if (FAILED(hr)) return hr;
                surface.Clear(dirty);
            } else if (shared) {
                // WIC writes directly to the section which the last GDI blit read.
                ::GdiFlush();
            }
        }
        auto* target = device.target.Get();
        target->BeginDraw();
        device.BeginMaskBatch(candidate == ChartRenderTarget::Direct2DHardwareTexture);
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        if (!legacy) {
            target->PushAxisAlignedClip(D2D1::RectF(float(dirty.left), float(dirty.top),
                float(dirty.right), float(dirty.bottom)), D2D1_ANTIALIAS_MODE_ALIASED);
        }
        target->Clear(D2D1::ColorF(0u, 0.f));
        D2dCanvas canvas(device, dirty, scratch.thin);
        {
            stock_profile::Scope profile(stock_profile::Stage::D2DRecord);
            draw(canvas);
        }
        canvas.ResetClip();
        if (!legacy) target->PopAxisAlignedClip();
        {
            stock_profile::Scope profile(stock_profile::Stage::D2DEnd);
            hr = target->EndDraw();
        }
        if (FAILED(hr)) return hr;
        if (FAILED(canvas.Result())) return canvas.Result();
        if (candidate == ChartRenderTarget::Direct2DHardwareTexture) {
            stock_profile::Scope profile(stock_profile::Stage::Readback);
            return device.gpu.Readback(dirty, surface.Pixels(), surface.width * 4);
        }
        return S_OK;
    }

    HRESULT DrawWithRecovery(const RECT& dirty, const RECT& full, const Draw& draw) {
        HRESULT hr = DrawDirect(dirty, draw);
        const bool gpu = candidate == ChartRenderTarget::Direct2DHardwareTexture;
        if (FAILED(hr)) {
            const HRESULT removed = gpu ? device.gpu.RemovedReason() : S_OK;
            if (hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED ||
                hr == DXGI_ERROR_DEVICE_RESET || FAILED(removed)) {
                device.ResetTarget();
                if (gpu && (FAILED(removed) || hr != D2DERR_RECREATE_TARGET)) device.gpu.Reset();
                // The replacement texture or bitmap has no valid pixels from the
                // previous frame. Replay the entire chart, including readback.
                hr = DrawDirect(full, draw);
            }
        }
        if (gpu) hardware_result = hr;
        return hr;
    }

    void Downgrade(HRESULT reason) {
        if (SUCCEEDED(fallback)) fallback = reason;
        valid = false;
        actual = ChartRenderTarget::None;
        device.ResetTarget();
        if (candidate == ChartRenderTarget::Direct2DHardwareTexture) {
            device.gpu.Reset();
            candidate = ChartRenderTarget::Direct2DSharedBitmap;
        } else if (candidate == ChartRenderTarget::Direct2DSharedBitmap) {
            candidate = ChartRenderTarget::Direct2DDeviceContext;
        } else {
            candidate = ChartRenderTarget::CpuDib;
        }
    }
};

StockChartRenderer::StockChartRenderer() : impl_(new Impl) {}
StockChartRenderer::~StockChartRenderer() {}

bool StockChartRenderer::Render(ChartBackend backend, int width, int height, const RECT& dirty,
                               const std::function<void(ChartCanvas&)>& draw) {
    stock_profile::Scope profile(stock_profile::Stage::Render);
    auto& s = *impl_;
    if (width <= 0 || height <= 0 || !draw) return false;
    if (backend != s.requested || width != s.surface.width || height != s.surface.height)
        s.Configure(backend);
    const RECT full = {0, 0, width, height};
    RECT region = full;
    if (s.valid && !::IntersectRect(&region, &dirty, &full)) return true;

    for (;;) {
        const bool shared = s.candidate == ChartRenderTarget::Direct2DSharedBitmap;
        if (!s.surface.Resize(width, height, shared)) {
            s.actual = ChartRenderTarget::None;
            s.valid = false;
            return false;
        }
        if (s.candidate == ChartRenderTarget::CpuDib) {
            s.surface.Clear(region);
            CpuCanvas canvas(s.surface, region, s.scratch);
            draw(canvas);
            s.valid = canvas.Good();
            s.actual = s.valid ? ChartRenderTarget::CpuDib : ChartRenderTarget::None;
            return s.valid;
        }
        const HRESULT hr = s.DrawWithRecovery(region, full, draw);
        if (SUCCEEDED(hr)) {
            s.valid = true;
            s.actual = s.candidate;
            return true;
        }
        s.Downgrade(hr);
        region = full;
    }
}

void StockChartRenderer::Blit(IRenderContext* target, const RECT& dest, const RECT& dirtyLocal) const {
    stock_profile::Scope profile(stock_profile::Stage::Blit);
    const auto& s = *impl_;
    if (!s.valid || !target) return;
    RECT source = {0, 0, (std::min)(s.surface.width, static_cast<int>(dest.right - dest.left)),
                         (std::min)(s.surface.height, static_cast<int>(dest.bottom - dest.top))};
    if (!::IntersectRect(&source, &source, &dirtyLocal)) return;
    const int width = source.right - source.left, height = source.bottom - source.top;
    target->AlphaBlend(dest.left + source.left, dest.top + source.top, width, height, s.surface.dc,
                       source.left, source.top, width, height, 255);
}

ChartBackend StockChartRenderer::ActualBackend() const {
    if (impl_->actual == ChartRenderTarget::Direct2DHardwareTexture) return ChartBackend::Direct2DHardware;
    if (impl_->actual == ChartRenderTarget::Direct2DSharedBitmap ||
        impl_->actual == ChartRenderTarget::Direct2DDeviceContext) return ChartBackend::Direct2D;
    return ChartBackend::Cpu;
}
ChartRenderTarget StockChartRenderer::ActualTarget() const { return impl_->actual; }
const std::wstring& StockChartRenderer::AdapterName() const {
    static const std::wstring empty;
    return impl_->actual == ChartRenderTarget::Direct2DHardwareTexture ? impl_->device.gpu.AdapterName() : empty;
}
HRESULT StockChartRenderer::HardwareResult() const { return impl_->hardware_result; }
HRESULT StockChartRenderer::FallbackReason() const { return impl_->fallback; }

}  // namespace ui
