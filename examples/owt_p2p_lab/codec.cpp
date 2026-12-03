#include "codec.h"
#include "native_library.h"
#include "owt/base/globalconfiguration.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <cmath>
#include <mutex>
#include <thread>

namespace lab {
using namespace owt::base;
namespace fs = std::filesystem;
namespace {
struct Model {
  using Create = void* (*)(const wchar_t*);
  NativeLibrary dll;
  std::wstring assets;
  Create create_encoder, create_decoder;
  int (*encode)(void*, const int16_t*, uint8_t*);
  int (*decode)(void*, const uint8_t*, int16_t*);
  void (*destroy)(void*);
  const char* (*error)();
  Model(const Options& options)
      : dll(options.snac_dll),
        assets(options.snac_assets),
        create_encoder(dll.Get<Create>("snac_create_encoder")),
        create_decoder(dll.Get<Create>("snac_create_decoder")),
        encode(dll.Get<decltype(encode)>("snac_encode")),
        decode(dll.Get<decltype(decode)>("snac_decode")),
        destroy(dll.Get<decltype(destroy)>("snac_destroy")),
        error(dll.Get<decltype(error)>("snac_last_error")) {
    for (auto file : {L"snac_encode.onnx", L"snac_decode.onnx"})
      if (!fs::is_regular_file(fs::path(assets) / file))
        throw std::runtime_error("Missing SNAC ONNX assets");
  }
};
class Encoder final : public AudioEncoderInterface {
 public:
  explicit Encoder(std::shared_ptr<Model> model) : m_(std::move(model)) {}
  ~Encoder() override { Release(); }
  std::unique_ptr<AudioEncoderInterface> Copy() const override {
    return std::make_unique<Encoder>(m_);
  }
  bool InitEncoderContext(const AudioCodecSettings& s) override {
    Release();
    if (s.encoder_sample_rate_hz != 24000 || s.packet_time_ms != 20)
      return false;
    ctx_ = m_->create_encoder(m_->assets.c_str());
    return ctx_ != nullptr;
  }
  AudioEncodeStatus EncodeOneFrame(const int16_t* pcm,
                                   size_t count,
                                   uint32_t timestamp,
                                   uint8_t* out,
                                   size_t cap,
                                   size_t& written) override {
    written = 0;
    if (!ctx_ || count != 240 || !pcm || !out || cap < 15)
      return AudioEncodeStatus::kError;
    if (pending_ && timestamp != next_)
      pending_ = false;
    std::copy_n(pcm, count, block_.begin() + (pending_ ? 240 : 0));
    if (!pending_) {
      pending_ = true;
      next_ = timestamp + 480;
      return AudioEncodeStatus::kNeedMoreInput;
    }
    pending_ = false;
    if (m_->encode(ctx_, block_.data(), out))
      return AudioEncodeStatus::kError;
    written = 15;
    return AudioEncodeStatus::kPacket;
  }
  void Release() override {
    if (ctx_)
      m_->destroy(ctx_);
    ctx_ = nullptr;
    pending_ = false;
  }

 private:
  std::shared_ptr<Model> m_;
  void* ctx_{};
  bool pending_{};
  uint32_t next_{};
  std::array<int16_t, 480> block_{};
};
class Decoder final : public AudioDecoderInterface {
 public:
  explicit Decoder(std::shared_ptr<Model> model) : m_(std::move(model)) {}
  ~Decoder() override { Release(); }
  std::unique_ptr<AudioDecoderInterface> Copy() const override {
    return std::make_unique<Decoder>(m_);
  }
  bool InitDecodeContext(const AudioCodecSettings& s) override {
    Release();
    if (s.decoder_sample_rate_hz != 48000)
      return false;
    ctx_ = m_->create_decoder(m_->assets.c_str());
    return ctx_ != nullptr;
  }
  bool OnEncodedFrame(const uint8_t* p,
                      size_t n,
                      int16_t* out,
                      size_t cap,
                      size_t& written) override {
    written = 0;
    if (!ctx_ || !p || !out || n != 15 || cap < 960 || m_->decode(ctx_, p, out))
      return false;
    written = 960;
    return true;
  }
  void Release() override {
    if (ctx_)
      m_->destroy(ctx_);
    ctx_ = nullptr;
  }

 private:
  std::shared_ptr<Model> m_;
  void* ctx_{};
};
std::shared_ptr<Model> registered;
fs::path registered_dll;
}  // namespace
AudioCodecSettings SnacSettings() {
  AudioCodecSettings s;
  s.format = {"x-snac", 48000, 1, {{"profile", "algorithmsui-v1"}}};
  s.encoder_sample_rate_hz = 24000;
  s.decoder_sample_rate_hz = 48000;
  s.packet_time_ms = 20;
  s.bitrate_bps = 6000;
  s.max_payload_bytes = 15;
  return s;
}
bool PrepareCodecs(const Options& opt, std::string& error) {
  if (opt.codec == Codec::Opus &&
      (opt.snac_dll.empty() || opt.snac_assets.empty()))
    return true;
  try {
    if (registered) {
      if (opt.codec == Codec::Opus ||
          (fs::equivalent(registered_dll, opt.snac_dll) &&
           fs::equivalent(registered->assets, opt.snac_assets)))
        return true;
      throw std::runtime_error(
          "Restart the endpoint to select a different SNAC model.");
    }
    auto m = std::make_shared<Model>(opt);
    auto settings = SnacSettings();
    if (!GlobalConfiguration::SetCustomizedAudioEncoderEnabled(
            settings, std::make_unique<Encoder>(m)) ||
        !GlobalConfiguration::SetCustomizedAudioDecoderEnabled(
            settings, std::make_unique<Decoder>(m)))
      throw std::runtime_error(
          "SNAC registration requires a fresh endpoint before the first SDK "
          "factory.");
    registered = m;
    registered_dll = opt.snac_dll;
    return true;
  } catch (const std::exception& e) {
    if (opt.codec == Codec::Opus)
      return true;
    error = e.what();
    return false;
  }
}
struct PacketSource::Impl {
  std::shared_ptr<Model> model;
  void* encoder{};
  std::shared_ptr<EncodedAudioStreamProvider> provider;
  Role role{};
  std::atomic<bool> running{};
  std::atomic<uint64_t> accepted{};
  std::thread worker;
  std::mutex mutex;
  std::string error;
  std::deque<uint64_t> hashes;
  ~Impl() {
    if (encoder)
      model->destroy(encoder);
  }
  void Run() {
    using namespace std::chrono;
    auto due = steady_clock::now();
    uint64_t input_index = 0;
    std::array<int16_t, 480> pcm{};
    std::vector<uint8_t> packet(15);
    while (running) {
      for (auto& sample : pcm) {
        const double t = double(input_index++) / 24000.0;
        double hz = role == Role::Listen ? 260.0 : 390.0;
        sample =
            static_cast<int16_t>((std::sin(t * 6.283185307 * hz) +
                                  0.35 * std::sin(t * 6.283185307 * hz * 2)) *
                                 5200 * (0.65 + 0.35 * std::sin(t * 5)));
      }
      if (model->encode(encoder, pcm.data(), packet.data())) {
        std::lock_guard lock(mutex);
        error = "SNAC encoder: " + std::string(model->error());
        break;
      }
      if (provider->SendOneFrame(
              packet, static_cast<uint32_t>((input_index - 480) * 2), 960)) {
        ++accepted;
        uint64_t hash = 14695981039346656037ULL;
        for (auto byte : packet)
          hash = (hash ^ byte) * 1099511628211ULL;
        std::lock_guard lock(mutex);
        hashes.push_back(hash);
        if (hashes.size() > 192)
          hashes.pop_front();
      }
      due += milliseconds(20);
      if (due + milliseconds(100) < steady_clock::now())
        due = steady_clock::now();
      std::this_thread::sleep_until(due);
    }
  }
};
PacketSource::PacketSource(std::unique_ptr<Impl> p) : impl_(std::move(p)) {}
PacketSource::~PacketSource() {
  Stop();
}
std::unique_ptr<PacketSource> PacketSource::Create(const Options& options,
                                                   std::string& error) {
  if (!registered) {
    error = "SNAC model is not registered";
    return {};
  }
  auto p = std::make_unique<Impl>();
  p->model = registered;
  p->role = options.role;
  p->encoder = registered->create_encoder(registered->assets.c_str());
  if (!p->encoder) {
    error = registered->error();
    return {};
  }
  p->provider = EncodedAudioStreamProvider::CreateWithSettings(SnacSettings());
  if (!p->provider) {
    error = "OWT rejected the SNAC provider";
    return {};
  }
  return std::unique_ptr<PacketSource>(new PacketSource(std::move(p)));
}
std::shared_ptr<EncodedAudioStreamProvider> PacketSource::Provider() const {
  return impl_->provider;
}
void PacketSource::Start() {
  if (!impl_->running.exchange(true))
    impl_->worker = std::thread([p = impl_.get()] { p->Run(); });
}
void PacketSource::Stop() {
  impl_->running = false;
  if (impl_->worker.joinable())
    impl_->worker.join();
}
uint64_t PacketSource::Accepted() const {
  return impl_->accepted.load();
}
std::vector<uint64_t> PacketSource::RecentHashes() const {
  std::lock_guard lock(impl_->mutex);
  return {impl_->hashes.begin(), impl_->hashes.end()};
}
std::string PacketSource::Error() const {
  std::lock_guard lock(impl_->mutex);
  return impl_->error;
}
}  // namespace lab
