#include "algorithms.h"
#include "native_library.h"
#include "owt/base/videoframeprocessorinterface.h"
#include "libyuv/convert.h"
#include "libyuv/convert_argb.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lab {
namespace {
struct NoiseSuppressor {
  NativeLibrary lib;
  using Destroy = void (*)(void*);
  int (*step)(void*, const float*, float*, int, int, int);
  int (*analyze)(void*, const int16_t*, float*);
  int (*synthesize)(void*, const float*, int16_t*);
  Destroy destroy_model, destroy_transform;
  void* model{};
  void* transform{};
  explicit NoiseSuppressor(const std::filesystem::path& app)
      : lib(app / L"NativeRuntime/AlgorithmsNS.dll"),
        step(lib.Get<decltype(step)>("ns3_step")),
        analyze(lib.Get<decltype(analyze)>("ns_asym10ms_analyze")),
        synthesize(lib.Get<decltype(synthesize)>("ns_asym10ms_synthesize")),
        destroy_model(lib.Get<Destroy>("ns3_destroy")),
        destroy_transform(lib.Get<Destroy>("ns_asym10ms_destroy")) {
    auto create = lib.Get<void* (*)(const wchar_t*, int)>("ns3_create");
    auto create_transform = lib.Get<void* (*)()>("ns_asym10ms_create");
    model = create((app / L"NativeModels/ns_default3_native.bin").c_str(), 2);
    if (!model)
      throw std::runtime_error("Cannot open NS Default 3 model");
    transform = create_transform();
    if (!transform) {
      destroy_model(model);
      throw std::runtime_error("Cannot start NS transform");
    }
  }
  ~NoiseSuppressor() {
    destroy_transform(transform);
    destroy_model(model);
  }
  bool Run(int16_t* pcm, int rate, size_t channels, size_t n) {
    if (!pcm || rate < 8000 || n != size_t(rate / 100) || channels == 0)
      return false;
    std::array<int16_t, 160> input{}, output{};
    // Average the source interval and channels for each 16 kHz speech sample.
    for (size_t i = 0; i < input.size(); ++i) {
      const size_t begin = i * n / 160;
      const size_t end = std::max(begin + 1, (i + 1) * n / 160);
      int64_t sum = 0;
      for (size_t j = begin; j < end; ++j)
        for (size_t c = 0; c < channels; ++c)
          sum += pcm[j * channels + c];
      input[i] = static_cast<int16_t>(
          sum / static_cast<int64_t>((end - begin) * channels));
    }
    std::array<float, 1542> spectrum{}, clean{};
    if (analyze(transform, input.data(), spectrum.data()) ||
        step(model, spectrum.data(), clean.data(), 0, 0, 0))
      return false;
    // NS emits complex bins interleaved. The synthesis API takes two planes.
    for (size_t k = 0; k < 257; ++k) {
      spectrum[k] = clean[2 * k];
      spectrum[257 + k] = clean[2 * k + 1];
    }
    if (synthesize(transform, spectrum.data(), output.data()))
      return false;
    for (size_t i = 0; i < n; ++i) {
      const size_t pos = i * 160, j = pos / n;
      const int v = (int(output[j]) * int(n - pos % n) +
                     int(output[std::min<size_t>(159, j + 1)]) * int(pos % n)) /
                    int(n);
      std::fill_n(pcm + i * channels, channels, static_cast<int16_t>(v));
    }
    return true;
  }
};
struct Regions {
  explicit Regions(const std::filesystem::path& dir)
      : lib(dir / L"CameraAlgorithms.dll"),
        process(lib.Get<decltype(process)>("ProcessFrame")) {}
  NativeLibrary lib;
  int (*process)(const uint8_t*,
                 uint8_t*,
                 int,
                 int,
                 int,
                 int,
                 float,
                 int,
                 uint32_t);
  std::vector<uint8_t> input, output;
  bool Run(const owt::base::MutableI420VideoFrame& f) {
    if (f.width <= 0 || f.height <= 0 ||
        int64_t(f.width) * f.height > INT_MAX / 4)
      return false;
    const int bytes = f.width * f.height * 4;
    input.resize(bytes);
    output.resize(bytes);
    if (libyuv::I420ToARGB(f.y, f.stride_y, f.u, f.stride_u, f.v, f.stride_v,
                           input.data(), f.width * 4, f.width, f.height))
      return false;
    if (process(input.data(), output.data(), bytes, f.width, f.height, 12, 1.f,
                32, 0))
      return false;
    return !libyuv::ARGBToI420(output.data(), f.width * 4, f.y, f.stride_y, f.u,
                               f.stride_u, f.v, f.stride_v, f.width, f.height);
  }
};
}  // namespace
struct Algorithms::Impl {
  std::filesystem::path app;
  std::unique_ptr<NoiseSuppressor> noise;
  std::unique_ptr<Regions> regions;
};
Algorithms::Algorithms(std::wstring dir) : impl_(std::make_unique<Impl>()) {
  impl_->app = std::move(dir);
}
Algorithms::~Algorithms() = default;
bool Algorithms::Prepare(bool video, std::string& error) {
  try {
    if (impl_->app.empty())
      throw std::runtime_error(
          "请先在“设置”或右下角“算法目录”选择 AlgorithmsUI 的 app 目录。");
    if (video && !impl_->regions)
      impl_->regions = std::make_unique<Regions>(impl_->app);
    if (!video && !impl_->noise)
      impl_->noise = std::make_unique<NoiseSuppressor>(impl_->app);
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    return false;
  }
}
bool Algorithms::Audio(int16_t* pcm, int rate, size_t ch, size_t n) {
  return impl_->noise && impl_->noise->Run(pcm, rate, ch, n);
}
bool Algorithms::Video(const owt::base::MutableI420VideoFrame& frame) {
  return impl_->regions && impl_->regions->Run(frame);
}
}  // namespace lab
