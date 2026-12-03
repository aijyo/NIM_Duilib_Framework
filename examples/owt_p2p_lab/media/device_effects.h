#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numbers>
#include "owt/base/audioframeprocessorinterface.h"
#include "owt/base/framegeneratorinterface.h"

namespace lab {
namespace detail {

class Tone final : public owt::base::AudioFrameGeneratorInterface {
 public:
  explicit Tone(bool role_a) : frequency_(role_a ? 330 : 550) {}
  int GetSampleRate() override { return 48000; }
  int GetChannelNumber() override { return 1; }
  uint32_t GenerateFramesForNext10Ms(uint8_t* data, uint32_t capacity) override {
    constexpr uint32_t samples = 480;
    if (!data || capacity < samples * sizeof(int16_t)) return 0;
    auto* pcm = reinterpret_cast<int16_t*>(data);
    for (uint32_t i = 0; i < samples; ++i) {
      const double t = sample_ / 48000.0;
      const double cycle = static_cast<double>(sample_++ % 96000) / 48000.0;
      // A repeatable harmonic phrase alternates with a noise-only gap, so
      // users can compare suppression and attenuation without a microphone.
      const double gate = std::clamp(std::min(cycle, 1.45 - cycle) * 30., 0., 1.);
      const double envelope = gate * (0.7 + 0.3 * std::sin(2 * std::numbers::pi * 1.5 * t));
      const double phase = 2 * std::numbers::pi * frequency_ * t;
      noise_ = 1664525u * noise_ + 1013904223u;
      const int noise = static_cast<int>(noise_ >> 22) - 512;
      pcm[i] = static_cast<int16_t>(noise + 4200 * envelope *
                              (std::sin(phase) + 0.3 * std::sin(2 * phase)));
    }
    return samples * sizeof(int16_t);
  }
 private:
  const int frequency_;
  uint64_t sample_ = 0;
  uint32_t noise_ = 13;
};

class MovingBars final : public owt::base::VideoFrameGeneratorInterface {
 public:
  explicit MovingBars(bool role_a) : role_a_(role_a) {}
  int GetWidth() override { return 640; }
  int GetHeight() override { return 360; }
  int GetFps() override { return 20; }
  VideoFrameCodec GetType() override { return I420; }
  uint32_t GetNextFrameSize() override { return GetWidth() * GetHeight() * 3 / 2; }
  uint32_t GenerateNextFrame(uint8_t* data, uint32_t capacity) override {
    const int w = GetWidth(), h = GetHeight();
    const uint32_t size = GetNextFrameSize();
    if (!data || capacity < size) return 0;
    constexpr std::array<uint8_t, 4> ys{92, 148, 190, 114};
    constexpr std::array<uint8_t, 4> us{96, 60, 156, 206};
    constexpr std::array<uint8_t, 4> vs{208, 128, 44, 136};
    uint8_t* u = data + w * h;
    uint8_t* v = u + w * h / 4;
    for (int x = 0; x < w; ++x) {
      const int band = ((x / (w / 4)) + (role_a_ ? 0 : 2)) % 4;
      // Texture within the bars gives the region segmentation filter visible
      // detail to average even when testing without a physical camera.
      const int texture = ((x / 8) & 1) ? 24 : -24;
      data[x] = static_cast<uint8_t>(ys[band] + texture);
      data[8 * w + x] = static_cast<uint8_t>(ys[band] - texture);
      u[x / 2] = us[band];
      v[x / 2] = vs[band];
    }
    for (int y = 1; y < h; ++y)
      if (y != 8) std::copy_n(data + (((y / 8) & 1) ? 8 * w : 0), w, data + y * w);
    for (int y = 1; y < h / 2; ++y) {
      std::copy_n(u, w / 2, u + y * (w / 2));
      std::copy_n(v, w / 2, v + y * (w / 2));
    }
    const int x = static_cast<int>((frame_++ * 6) % (w - 48));
    const int y_start = role_a_ ? h / 4 : h / 2;
    for (int y = y_start; y < y_start + 48; ++y)
      std::fill_n(data + y * w + x, 48, static_cast<uint8_t>(235));
    return size;
  }
 private:
  bool role_a_;
  uint64_t frame_ = 0;
};

// Demonstration of a short, adaptive mono echo path. Render is downmixed and
// resampled onto a 16 kHz history; capture uses the ADM delay to select a
// reference window. The capture-side NLMS filter then estimates the echo.
// This intentionally small filter targets a single dominant echo path.
class ReferenceEcho final : public owt::base::EchoCancellerInterface {
 public:
  std::atomic<uint64_t> render_calls{0}, capture_calls{0};
  std::atomic<int> delay_ms{0};

  void AnalyzeRender(const int16_t* data, int rate, size_t channels, size_t frames) override {
    if (!data || !channels || !frames || rate <= 0) return;
    const size_t length = frames * kRate / rate;
    if (!length || length > kMaxBlock) return;
    std::lock_guard lock(mutex_);
    for (size_t i = 0; i < length; ++i) {
      const size_t index = std::min(frames - 1, i * frames / length) * channels;
      int64_t sum = 0;
      for (size_t c = 0; c < channels; ++c) sum += data[index + c];
      history_[written_++ % history_.size()] =
          static_cast<float>(sum) / (32768.f * static_cast<float>(channels));
    }
    ++render_calls;
  }

  void ProcessCapture(int16_t* data, int rate, size_t channels, size_t frames, int delay) override {
    if (!data || !channels || !frames || rate <= 0) return;
    ++capture_calls;
    delay_ms = delay;
    const size_t length = frames * kRate / rate;
    if (!length || length > kMaxBlock) return;
    const size_t lag = static_cast<size_t>(std::clamp(delay, 0, 500)) * kRate / 1000;
    std::array<float, kTaps + kMaxBlock> reference;
    {
      std::unique_lock lock(mutex_, std::try_to_lock);
      if (!lock.owns_lock() || written_ < lag + length + kTaps) return;
      const uint64_t start = written_ - lag - length - kTaps;
      for (size_t i = 0; i < length + kTaps; ++i)
        reference[i] = history_[(start + i) % history_.size()];
    }
    // Adapt once per reference sample. Subtract the estimate from every
    // capture channel while retaining the device's original interleaving.
    for (size_t i = 0; i < length; ++i) {
      const float* recent = &reference[kTaps + i];
      float echo = 0, power = 0.0001f;
      for (size_t k = 0; k < kTaps; ++k) {
        const float x = recent[-static_cast<int>(k)];
        echo += weights_[k] * x;
        power += x * x;
      }
      const size_t first = i * frames / length;
      const size_t last = (i + 1) * frames / length;
      double microphone_sum = 0;
      for (size_t f = first; f < last; ++f) {
        for (size_t c = 0; c < channels; ++c) {
          int16_t& value = data[f * channels + c];
          microphone_sum += value;
          value = static_cast<int16_t>(std::clamp(value - 32768.f * echo, -32768.f, 32767.f));
        }
      }
      if (last == first || power < 0.002f) continue;
      const float error =
          static_cast<float>(microphone_sum / (32768. * channels * (last - first))) - echo;
      const float update = std::clamp(0.12f * error / power, -0.8f, 0.8f);
      for (size_t k = 0; k < kTaps; ++k) {
        weights_[k] = std::clamp(weights_[k] + update * recent[-static_cast<int>(k)], -2.f, 2.f);
      }
    }
  }

 private:
  static constexpr size_t kRate = 16000, kTaps = 64, kMaxBlock = 480;
  std::array<float, kRate> history_{};
  std::array<float, kTaps> weights_{};
  std::mutex mutex_;
  uint64_t written_ = 0;
};

}  // namespace detail
}  // namespace lab
