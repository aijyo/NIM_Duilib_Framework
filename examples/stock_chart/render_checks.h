#pragma once

#include "ui_components/chart/stock_chart.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace stock_example {
inline const char* BackendName(ui::ChartBackend backend) {
    switch (backend) {
    case ui::ChartBackend::Auto: return "auto";
    case ui::ChartBackend::Cpu: return "cpu";
    case ui::ChartBackend::Direct2D: return "d2d";
    case ui::ChartBackend::Direct2DHardware: return "d2d-gpu";
    }
    return "unknown";
}

inline bool MatchesTarget(ui::ChartBackend requested, ui::ChartBackend actual, ui::ChartRenderTarget target) {
    if (actual != requested) return false;
    switch (requested) {
    case ui::ChartBackend::Cpu: return target == ui::ChartRenderTarget::CpuDib;
    case ui::ChartBackend::Direct2D:
        return target == ui::ChartRenderTarget::Direct2DSharedBitmap ||
               target == ui::ChartRenderTarget::Direct2DDeviceContext;
    case ui::ChartBackend::Direct2DHardware: return target == ui::ChartRenderTarget::Direct2DHardwareTexture;
    default: return false;
    }
}

namespace render_checks {

const int kWidth = 320, kHeight = 128;
const RECT kFrame = {0, 0, kWidth, kHeight};
const RECT kClip = {13, 18, 305, 110};
const DWORD kWhite = 0xffffffff, kRise = 0xffa3314d, kFall = 0xff397c57;

inline void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Fixture {
    std::vector<ui::ChartSegment> wicks[2];
    std::vector<ui::ChartRect> bodies[2];
    std::vector<ui::ChartPoint> average;

    explicit Fixture(bool correction) {
        // Three-pixel candles with one-pixel wicks. Some include only a one-pixel doji.
        // Both batches deliberately extend outside the clip on both sides.
        for (int i = 0; i < 512; ++i) {
            const int x = 3 * (i - 180);
            const int top = 28 + i % 5, bottom = i % 9 ? 38 + i % 7 : top + 1;
            const float center = x + .5f;
            const int side = i % 2;
            wicks[side].push_back({{center, float(14 + i % 12)}, {center, float(53 + i % 7)}});
            bodies[side].push_back({center - 1.5f, float(top), center + 1.5f,
                                    float(bottom + (correction && x > 220 ? 2 : 0))});
        }
        for (int i = 0; i < 300; ++i) {
            const float x = float(i) * 1.14f - 5.25f;
            float y = float(88 + 11 * std::sin(i * .093) + 3 * std::sin(i * .37));
            if (correction && x > 220) y += 4.f;
            average.push_back({x, y});
        }
    }

    void Draw(ui::ChartCanvas& canvas, bool nativeReference) const {
        const ui::ChartRect bg = {0, 0, float(kWidth), float(kHeight)};
        canvas.Rectangles(&bg, 1, kWhite);
        canvas.Clip({float(kClip.left), float(kClip.top), float(kClip.right), float(kClip.bottom)});
        for (int side = 0; side < 2; ++side) {
            const DWORD color = side ? kFall : kRise;
            canvas.Lines(wicks[side].data(), wicks[side].size(), color);
            canvas.Rectangles(bodies[side].data(), bodies[side].size(), color);
        }
        if (nativeReference) {
            // Overlapping endpoints preserve segments while exercising the short native stroke path.
            for (size_t first = 0; first + 1 < average.size(); first += 31) {
                const size_t count = (std::min)(size_t(32), average.size() - first);
                canvas.Polyline(average.data() + first, count, 0xff000000);
            }
        } else {
            canvas.Polyline(average.data(), average.size(), 0xff000000);
        }
        canvas.ResetClip();
    }
};

inline std::vector<DWORD> Read(ui::StockChartRenderer& renderer, int width = kWidth, int height = kHeight) {
    ui::RenderContext_GdiPlus target;
    Check(target.Resize(width, height, true), "chart check backing surface");
    target.Clear();
    const RECT frame = {0, 0, width, height};
    renderer.Blit(&target, frame, frame);
    ::GdiFlush();
    const DWORD* first = reinterpret_cast<const DWORD*>(target.GetBits());
    return {first, first + size_t(width) * height};
}

inline void Paint(ui::StockChartRenderer& renderer, ui::ChartBackend backend, const RECT& dirty,
                  const Fixture& fixture, bool nativeReference = false) {
    Check(renderer.Render(backend, kWidth, kHeight, dirty,
                          [&](ui::ChartCanvas& c) { fixture.Draw(c, nativeReference); }),
          "chart primitive draw failed");
    Check(MatchesTarget(backend, renderer.ActualBackend(), renderer.ActualTarget()), "unexpected chart primitive target");
}

inline void CheckCandlesAndClip(const std::vector<DWORD>& pixels) {
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            const DWORD actual = pixels[y * kWidth + x] & 0xffffff;
            if (x < kClip.left || x >= kClip.right || y < kClip.top || y >= kClip.bottom) {
                Check(actual == 0xffffff, "chart paint escaped plot clip");
            } else if (y < 65) {
                const int i = 180 + (x + 1) / 3;
                const int center = (i - 180) * 3;
                const int top = 28 + i % 5, bottom = i % 9 ? 38 + i % 7 : top + 1;
                const bool body = y >= top && y < bottom;
                const bool wick = x == center && y >= 14 + i % 12 && y < 53 + i % 7;
                const DWORD expected = (wick || body) ? (i % 2 ? kFall : kRise) : kWhite;
                if (actual != (expected & 0xffffff))
                    std::fprintf(stderr, "candle pixel=(%d,%d) rgb=%06lx expected=%06lx\n",
                                 x, y, actual, expected & 0xffffff);
                Check(actual == (expected & 0xffffff), "candle wick, body, color or doji footprint");
            }
        }
    }
}

inline int Ink(const std::vector<DWORD>& image, int x, int y) {
    return 255 - int(image[y * kWidth + x] & 255);
}

inline void CheckCurve(const std::vector<DWORD>& dense, const std::vector<DWORD>& native) {
    // Coverage kernels differ, but either rasterization should trace the same one-pixel curve.
    // Compare ink in both directions, allowing one neighbouring pixel for antialiasing.
    long long mass[2] = {};
    size_t marked[2] = {}, unsupported[2] = {};
    for (int direction = 0; direction < 2; ++direction) {
        const auto& src = direction ? native : dense;
        const auto& dst = direction ? dense : native;
        for (int y = 66; y < kClip.bottom; ++y) {
            for (int x = kClip.left; x < kClip.right; ++x) {
                const int ink = Ink(src, x, y);
                mass[direction] += ink;
                if (ink < 48) continue;
                ++marked[direction];
                bool supported = false;
                for (int dy = -1; dy <= 1 && !supported; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (Ink(dst, x + dx, y + dy) >= 24) { supported = true; break; }
                if (!supported) ++unsupported[direction];
            }
        }
        Check(marked[direction] > 220 && unsupported[direction] * 100 <= marked[direction],
              "dense moving average lost or displaced a visible stroke");
    }
    std::printf("check=dense_stroke_reference ink_ratio=%.3f unmatched=%zu/%zu,%zu/%zu\n",
                double(mass[0]) / double(mass[1]), unsupported[0], marked[0], unsupported[1], marked[1]);
    Check(mass[0] * 100 >= mass[1] * 70 && mass[0] * 100 <= mass[1] * 130,
          "dense moving-average stroke weight differs from native geometry");
}

inline void CheckOhlc() {
    ui::StockChartData data;
    Check(data.SetBars({{10, 8, 10, 6, 9, 4}, {11, 9, 19, 7, 15, 3},
                        {12, 15, 16, 2, 3, 2}, {13, 3, 7, 3, 5, 1}}), "OHLC fixture");
    std::vector<ui::StockBucket> buckets;
    data.BuildBuckets(data.Domain(), 1, buckets);
    Check(buckets.size() == 1, "single-column OHLC density");
    const auto& b = buckets.front();
    Check(b.open == 8 && b.high == 19 && b.low == 2 && b.close == 5 && b.volume == 10 &&
          b.highIndex == 1 && b.lowIndex == 2 && b.first == 0 && b.last == 3,
          "dense candle must retain source OHLCV and extremum indices");
}

inline bool ChannelsMatch(DWORD actual, DWORD expected) {
    for (int shift = 0; shift <= 24; shift += 8) {
        const int delta = int((actual >> shift) & 255) - int((expected >> shift) & 255);
        if (std::abs(delta) > 2) return false;
    }
    return true;
}

inline void CheckTransparentFrame(ui::ChartBackend backend) {
    const int width = 32, height = 20;
    const RECT frame = {0, 0, width, height}, dirty = {10, 5, 31, 19};
    const auto paint = [&](ui::StockChartRenderer& renderer, const RECT& region, bool moved) {
        Check(renderer.Render(backend, width, height, region, [&](ui::ChartCanvas& c) {
            const ui::ChartRect red = {2, 3, 23, 15};
            const ui::ChartRect blue = moved ? ui::ChartRect{16, 8, 30, 18} : ui::ChartRect{12, 7, 26, 18};
            c.Rectangles(&red, 1, 0x80ff0000);
            c.Rectangles(&blue, 1, 0x800000ff);
        }), "transparent scene draw");
        Check(MatchesTarget(backend, renderer.ActualBackend(), renderer.ActualTarget()), "unexpected transparent scene target");
    };
    const auto pixel = [&](const std::vector<DWORD>& pixels, int x, int y, DWORD expected) {
        const DWORD actual = pixels[size_t(y) * width + x];
        if (!ChannelsMatch(actual, expected))
            std::fprintf(stderr, "premultiplied pixel=(%d,%d) argb=%08lx expected=%08lx\n", x, y, actual, expected);
        Check(ChannelsMatch(actual, expected), "transparent scene source-over color or alpha");
    };

    ui::StockChartRenderer incremental, fresh;
    paint(incremental, frame, false);
    const auto initial = Read(incremental, width, height);
    pixel(initial, 0, 0, 0);
    pixel(initial, 5, 5, 0x80800000);
    pixel(initial, 19, 10, 0xc0400080); // Half-opacity blue over half-opacity red.
    pixel(initial, 14, 16, 0x80000080);

    paint(fresh, frame, true);
    const auto reference = Read(fresh, width, height);
    pixel(reference, 13, 10, 0x80800000);
    pixel(reference, 19, 10, 0xc0400080);
    pixel(reference, 27, 12, 0x80000080);
    pixel(reference, 14, 16, 0); // The old blue extent must be erased.
    for (int pass = 0; pass < 2; ++pass) {
        paint(incremental, dirty, true);
        const auto actual = Read(incremental, width, height);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const size_t i = size_t(y) * width + x;
                if (x < dirty.left || x >= dirty.right || y < dirty.top || y >= dirty.bottom)
                    Check(actual[i] == initial[i], "transparent redraw changed pixels outside dirty rect");
                Check(ChannelsMatch(actual[i], reference[i]), "repeated transparent redraw differs from fresh frame");
            }
        }
    }
    // A reused full-size target must also start with transparent pixels on a full repaint.
    paint(incremental, frame, true);
    const auto repeated = Read(incremental, width, height);
    for (size_t i = 0; i < repeated.size(); ++i)
        Check(ChannelsMatch(repeated[i], reference[i]), "transparent full repaint accumulated alpha");
    std::printf("check=%s_transparent_source_over_full_and_partial\n",
                BackendName(backend));
}

} // namespace render_checks

inline void CheckRenderPaths(ui::ChartBackend backend) {
    using namespace render_checks;
    CheckOhlc();
    CheckTransparentFrame(backend);
    const Fixture before(false), after(true);
    ui::StockChartRenderer incremental, fresh;
    Paint(incremental, backend, kFrame, before);
    const auto initial = Read(incremental);
    CheckCandlesAndClip(initial);
    Paint(fresh, backend, kFrame, before, true);
    CheckCurve(initial, Read(fresh));
    const RECT dirty = {181, 0, kWidth, kHeight};
    Paint(incremental, backend, dirty, after);
    const auto partial = Read(incremental);
    Paint(fresh, backend, kFrame, after);
    const auto full = Read(fresh);
    size_t changed = 0;
    for (size_t i = 0; i < full.size(); ++i) {
        if (i % kWidth < size_t(dirty.left))
            Check(partial[i] == initial[i], "partial renderer touched pixels outside its dirty rectangle");
        if (partial[i] != initial[i]) ++changed;
        for (int shift = 0; shift <= 24; shift += 8)
            Check(std::abs(int((partial[i] >> shift) & 255) - int((full[i] >> shift) & 255)) <= 2,
                  "dense partial renderer differs from a fresh full render");
    }
    Check(changed > 80, "dense partial update did not apply the correction");
    std::printf("check=%s_dense_candles_clip_ma_partial changed_pixels=%zu\n",
                BackendName(backend), changed);
}

} // namespace stock_example
