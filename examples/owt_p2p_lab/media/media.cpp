#include "media.h"

#include "../algorithms.h"
#include "device_effects.h"
#include "owt/base/deviceutils.h"
#include "owt/base/globalconfiguration.h"
#include "owt/base/stream.h"
#include "owt/base/videoframeprocessorinterface.h"
#include "owt/base/videorendererinterface.h"

#include <chrono>
#include <cstring>
#include <limits>
#include <utility>

namespace lab {
namespace {
using namespace owt::base;
using Clock = std::chrono::steady_clock;

struct Meter {
  std::atomic<bool> requested{false}, bound{false};
  std::atomic<uint64_t> hits{0}, last_us{0};
  std::atomic<double> before{0}, after{0};
};

struct Measures {
  Meter& At(Hook hook) { return hooks[static_cast<size_t>(hook)]; }
  bool On(Hook hook) { return At(hook).requested.load(std::memory_order_relaxed); }
  std::array<Meter, HookCount> hooks;
  std::atomic<std::shared_ptr<Algorithms>> audio_algorithm, video_algorithm;
  std::atomic<bool> receive_marker{false};
  std::atomic<uint64_t> marked{0}, restored{0}, audio_blocks{0},
      local_audio_blocks{0}, tx_frames{0}, rx_frames{0};
  std::atomic<uint64_t> marked_decoded{0};
  std::atomic<uint32_t> restored_timestamp{0}, decoded_timestamp{0};
  // RTP timestamps can wrap; each match is consumed once. The ring is bounded
  // to tolerate reordering without putting a lock on decoder delivery.
  std::array<std::atomic<uint64_t>, 128> restored_history{};
  std::atomic<double> local_rms{0}, remote_rms{0};
  std::atomic<std::shared_ptr<const Picture>> local_picture, remote_picture;
  // Coherent packet snapshot for UI sampling and comparison with sender traces.
  std::mutex metadata;
  std::string audio_mime, video_mime;
  uint64_t audio_packets = 0, audio_bytes = 0, last_hash = 0;
  uint32_t last_timestamp = 0;
  std::array<uint64_t, 192> recent_hashes{};
};

double Rms(const int16_t* data, size_t n) {
  if (!n) return 0;
  double sum = 0;
  for (size_t i = 0; i < n; ++i) sum += static_cast<double>(data[i]) * data[i];
  return std::sqrt(sum / n);
}

void MeasureTime(Meter& meter, Clock::time_point start) {
  meter.last_us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
  ++meter.hits;
}

class Gain final : public AudioFrameProcessorInterface {
 public:
  Gain(std::shared_ptr<Measures> state, Hook stage) : state_(std::move(state)), stage_(stage) {}
  void Process(int16_t* data, int rate, size_t channels, size_t frames) override {
    if (!data || !frames || !channels) return;
    const size_t n = frames * channels;
    if (stage_ == Hook::TrackSend && state_->On(Hook::AlgorithmAudio)) {
      if (auto algorithm = state_->audio_algorithm.load()) {
        auto& meter = state_->At(Hook::AlgorithmAudio);
        const double before = Rms(data, n);
        const auto start = Clock::now();
        if (algorithm->Audio(data, rate, channels, frames)) {
          MeasureTime(meter, start);
          meter.before = before;
          meter.after = Rms(data, n);
        }
      }
    }
    if (!state_->On(stage_)) {
      if (stage_ == Hook::SharedPost) {
        state_->local_rms = Rms(data, n);
        ++state_->local_audio_blocks;
      }
      return;
    }
    auto& meter = state_->At(stage_);
    double before = 0, after = 0;
    for (size_t i = 0; i < n; ++i) {
      before += static_cast<double>(data[i]) * data[i];
      data[i] /= 4;
      after += static_cast<double>(data[i]) * data[i];
    }
    meter.before = std::sqrt(before / n);
    meter.after = std::sqrt(after / n);
    ++meter.hits;
    if (stage_ == Hook::SharedPost || stage_ == Hook::TrackPre ||
        stage_ == Hook::TrackSend) {
      state_->local_rms = meter.after.load();
      ++state_->local_audio_blocks;
    }
  }
 private:
  std::shared_ptr<Measures> state_;
  Hook stage_;
};

class Pixels final : public VideoFrameProcessorInterface {
 public:
  Pixels(std::shared_ptr<Measures> state, Hook stage) : state_(std::move(state)), stage_(stage) {}
  bool ProcessFrame(const MutableI420VideoFrame& f) override {
    if (stage_ == Hook::VideoReceive && state_->receive_marker) {
      const uint64_t target = static_cast<uint64_t>(f.rtp_timestamp) + 1;
      for (auto& item : state_->restored_history) {
        uint64_t expected = target;
        if (item.load(std::memory_order_relaxed) == target &&
            item.compare_exchange_strong(expected, 0)) {
          state_->decoded_timestamp = f.rtp_timestamp;
          ++state_->marked_decoded;
          break;
        }
      }
    }
    if (stage_ == Hook::VideoSend && state_->On(Hook::AlgorithmVideo)) {
      if (auto algorithm = state_->video_algorithm.load()) {
        const auto start = Clock::now();
        if (algorithm->Video(f)) MeasureTime(state_->At(Hook::AlgorithmVideo), start);
      }
    }
    if (state_->On(stage_)) {
      for (int y = 0; y < (f.height + 1) / 2; ++y) {
        std::memset(f.u + y * f.stride_u, 128, (f.width + 1) / 2);
        std::memset(f.v + y * f.stride_v, 128, (f.width + 1) / 2);
      }
      ++state_->At(stage_).hits;
    }
    return true;
  }
 private:
  std::shared_ptr<Measures> state_;
  Hook stage_;
};

class PictureSink final : public VideoRendererInterface {
 public:
  PictureSink(std::shared_ptr<Measures> state, bool local)
      : state_(std::move(state)), local_(local) {}
  VideoRendererType Type() override { return VideoRendererType::kARGB; }
  void RenderFrame(std::unique_ptr<VideoBuffer> frame) override {
    if (!frame || !frame->buffer || frame->type != VideoBufferType::kARGB) return;
    const auto width = frame->resolution.width, height = frame->resolution.height;
    if (!width || !height || width > 16384 || height > 16384) return;
    auto image = std::make_shared<Picture>();
    image->width = static_cast<int>(width);
    image->height = static_cast<int>(height);
    // libyuv ARGB on little-endian Windows is top-down B,G,R,A in memory.
    image->bgra.assign(frame->buffer, frame->buffer + static_cast<size_t>(width) * height * 4);
    (local_ ? state_->local_picture : state_->remote_picture).store(std::move(image));
    ++(local_ ? state_->tx_frames : state_->rx_frames);
  }
 private:
  std::shared_ptr<Measures> state_;
  bool local_;
};

class PlayoutMeter final : public AudioPlayerInterface {
 public:
  explicit PlayoutMeter(std::shared_ptr<Measures> state) : state_(std::move(state)) {}
  void OnData(const void* data, int bits, int, size_t channels, size_t frames) override {
    if (!data || bits != 16 || !channels || !frames) return;
    state_->remote_rms = Rms(static_cast<const int16_t*>(data), frames * channels);
    ++state_->audio_blocks;
  }
 private:
  std::shared_ptr<Measures> state_;
};

class AudioPackets final : public EncodedAudioFrameObserver {
 public:
  explicit AudioPackets(std::shared_ptr<Measures> state) : state_(std::move(state)) {}
  void OnEncodedFrame(const ReceivedEncodedAudioFrame& frame) override {
    if (!state_->On(Hook::AudioEncodedReceive) || !frame.data || !frame.size) return;
    uint64_t hash = 14695981039346656037ull;  // FNV-1a over exactly one plaintext RTP payload.
    for (size_t i = 0; i < frame.size; ++i) hash = (hash ^ frame.data[i]) * 1099511628211ull;
    std::lock_guard lock(state_->metadata);
    state_->audio_mime = frame.mime_type;
    state_->recent_hashes[state_->audio_packets % state_->recent_hashes.size()] = hash;
    ++state_->audio_packets;
    state_->audio_bytes += frame.size;
    state_->last_hash = hash;
    state_->last_timestamp = frame.rtp_timestamp;
    ++state_->At(Hook::AudioEncodedReceive).hits;
  }
 private:
  std::shared_ptr<Measures> state_;
};

// Only the paired VP8 experiment uses this trailer. Receive is armed before
// send; a receiver stays armed until its stream ends so in-flight frames drain.
constexpr std::array<uint8_t, 12> kTrailer{0x63,0x29,0x96,0x94,0x7b,0xd4,
                                            0x41,0x5e,0xa7,0x02,0x38,0xe0};
class VideoPackets final : public EncodedVideoFrameProcessor {
 public:
  explicit VideoPackets(std::shared_ptr<Measures> state) : state_(std::move(state)) {}
  EncodedVideoFrameAction OnEncodedVideoFrame(const EncodedVideoFrameView& frame,
                                              std::vector<uint8_t>& replacement) override {
    using Action = EncodedVideoFrameAction;
    const bool tx = frame.direction == EncodedVideoFrameDirection::kSend;
    const Hook monitor = tx ? Hook::VideoEncodedSend : Hook::VideoEncodedReceive;
    if (state_->On(monitor)) ++state_->At(monitor).hits;
    if (!frame.data || !frame.size) return Action::kForward;
    if (!tx || state_->On(monitor)) {
      std::lock_guard lock(state_->metadata);
      state_->video_mime = frame.mime_type;
    }
    const Hook drop = tx ? Hook::VideoDrop : Hook::VideoDropReceive;
    if (state_->On(drop) && !frame.is_key_frame && ++delta_frames_ % 15 == 0) {
      ++state_->At(drop).hits;
      return Action::kDrop;
    }
    if (_stricmp(frame.mime_type.c_str(), "video/VP8") != 0) return Action::kForward;
    const uint8_t* end = frame.data + frame.size;
    if (tx && state_->On(Hook::VideoMarker)) {
      replacement.assign(frame.data, end);
      replacement.insert(replacement.end(), kTrailer.begin(), kTrailer.end());
      ++state_->marked;
      ++state_->At(Hook::VideoMarker).hits;
      return Action::kReplace;
    }
    if (!tx && state_->receive_marker && frame.size > kTrailer.size() &&
        std::equal(kTrailer.begin(), kTrailer.end(), end - kTrailer.size())) {
      replacement.assign(frame.data, end - kTrailer.size());
      const auto slot = state_->restored.fetch_add(1);
      state_->restored_timestamp = frame.rtp_timestamp;
      state_->restored_history[slot % state_->restored_history.size()] =
          static_cast<uint64_t>(frame.rtp_timestamp) + 1;
      return Action::kReplace;
    }
    return Action::kForward;
  }
 private:
  std::shared_ptr<Measures> state_;
  std::atomic<uint64_t> delta_frames_{0};
};

struct Binding {
  std::shared_ptr<LocalStream> local;
  std::shared_ptr<RemoteStream> remote;
  std::string audio_id, video_id;
  bool preencoded = false, pre = false, pcm = false, raw = false, packets = false, observer = false;
  std::unique_ptr<PictureSink> renderer;
  std::unique_ptr<PlayoutMeter> playout;
  Stream& StreamRef() const { return local ? static_cast<Stream&>(*local) : *remote; }
};

}  // namespace

struct Media::Impl {
  std::shared_ptr<Measures> state = std::make_shared<Measures>();
  std::atomic<std::shared_ptr<detail::ReferenceEcho>> echo;
  std::vector<std::unique_ptr<Binding>> streams;
  std::wstring algorithm_dir;
  bool configured = false, synthetic = true, role_a = true, custom = false;

  void Apply(Binding& b) {
    const bool tx = static_cast<bool>(b.local);
    auto& stream = b.StreamRef();
    if (tx && !b.audio_id.empty() && !b.preencoded) {
      const bool want = state->On(Hook::TrackPre) && !custom;
      if (want != b.pre && b.local->SetAudioCaptureFrameProcessor(b.audio_id,
              want ? std::make_shared<Gain>(state, Hook::TrackPre) : nullptr))
        b.pre = want;
    }
    if (!b.audio_id.empty() && !b.preencoded) {
      const Hook hook = tx ? Hook::TrackSend : Hook::TrackReceive;
      const bool want = state->On(hook) || (tx && state->On(Hook::AlgorithmAudio));
      if (want != b.pcm && stream.SetAudioFrameProcessor(b.audio_id,
              want ? std::make_shared<Gain>(state, hook) : nullptr))
        b.pcm = want;
    }
    if (!tx && !b.audio_id.empty()) {
      const bool want = state->On(Hook::AudioEncodedReceive);
      if (want != b.observer) {
        if (want) b.remote->AttachEncodedAudioFrameObserver(std::make_shared<AudioPackets>(state));
        else b.remote->DetachEncodedAudioFrameObserver();
        b.observer = want;
      }
    }
    if (b.video_id.empty()) return;
    const Hook pixel = tx ? Hook::VideoSend : Hook::VideoReceive;
    const bool raw = state->On(pixel) || (tx ? state->On(Hook::AlgorithmVideo)
                                             : state->receive_marker.load());
    if (raw != b.raw) {
      auto processor = raw ? std::make_shared<Pixels>(state, pixel) : nullptr;
      const bool ok = tx ? b.local->SetVideoFrameProcessor(b.video_id, processor)
                         : b.remote->SetVideoFrameProcessor(b.video_id, processor);
      if (ok) b.raw = raw;
    }
    const bool packets = tx ? (state->On(Hook::VideoEncodedSend) || state->On(Hook::VideoDrop) ||
                               state->On(Hook::VideoMarker))
                            : (state->On(Hook::VideoEncodedReceive) || state->On(Hook::VideoDropReceive) ||
                               state->receive_marker.load());
    if (packets != b.packets) {
      if (packets) stream.AttachEncodedVideoFrameProcessor(std::make_shared<VideoPackets>(state));
      else stream.DetachEncodedVideoFrameProcessor();
      b.packets = packets;
    }
  }

  void Refresh() {
    std::array<bool, HookCount> bound{};
    auto add = [&](Hook hook, bool attached) {
      if (attached && state->On(hook)) bound[static_cast<size_t>(hook)] = true;
    };
    for (Hook hook : {Hook::SharedPre, Hook::SharedPost, Hook::Mix}) add(hook, configured);
    for (auto& binding : streams) {
      Apply(*binding);
      const bool tx = static_cast<bool>(binding->local);
      add(Hook::TrackPre, binding->pre);
      add(tx ? Hook::TrackSend : Hook::TrackReceive, binding->pcm);
      add(tx ? Hook::VideoSend : Hook::VideoReceive, binding->raw);
      if (tx) {
        add(Hook::AlgorithmAudio, binding->pcm);
        add(Hook::AlgorithmVideo, binding->raw);
        add(Hook::VideoMarker, binding->packets);
      }
      add(tx ? Hook::VideoEncodedSend : Hook::VideoEncodedReceive, binding->packets);
      add(tx ? Hook::VideoDrop : Hook::VideoDropReceive, binding->packets);
      add(Hook::AudioEncodedReceive, binding->observer);
    }
    for (size_t i = 0; i < HookCount; ++i) state->hooks[i].bound = bound[i];
  }

  void Add(std::shared_ptr<LocalStream> local, std::shared_ptr<RemoteStream> remote) {
    if (!local && !remote) return;
    if (std::any_of(streams.begin(), streams.end(), [&](const auto& entry) {
          return entry->local == local && entry->remote == remote;
        })) return;
    auto b = std::make_unique<Binding>();
    b->local = std::move(local);
    b->remote = std::move(remote);
    auto& stream = b->StreamRef();
    auto audio = stream.AudioTrackIds();
    auto video = stream.VideoTrackIds();
    if (!audio.empty()) b->audio_id = audio.front();
    if (!video.empty()) b->video_id = video.front();
    b->preencoded = b->local && b->local->EncodedAudioFormat();
    if (!b->video_id.empty()) {
      b->renderer = std::make_unique<PictureSink>(state, static_cast<bool>(b->local));
      stream.AttachVideoRenderer(*b->renderer);
    }
    if (b->remote && !b->audio_id.empty()) {
      b->playout = std::make_unique<PlayoutMeter>(state);
      stream.AttachAudioPlayer(*b->playout);
    }
    streams.push_back(std::move(b));
    Refresh();
  }

  void Detach(Binding& b) {
    auto& stream = b.StreamRef();
    if (b.packets) stream.DetachEncodedVideoFrameProcessor();
    if (b.observer) b.remote->DetachEncodedAudioFrameObserver();
    if (b.pre) b.local->SetAudioCaptureFrameProcessor(b.audio_id, nullptr);
    if (b.pcm) stream.SetAudioFrameProcessor(b.audio_id, nullptr);
    if (b.raw) {
      if (b.local) b.local->SetVideoFrameProcessor(b.video_id, nullptr);
      else b.remote->SetVideoFrameProcessor(b.video_id, nullptr);
    }
    // Both adapters hold raw references to the application sink in OWT.
    if (b.renderer) stream.DetachVideoRenderer();
    if (b.playout) stream.DetachAudioPlayer();
  }

  void Remove(const LocalStream* local, const RemoteStream* remote) {
    auto it = std::find_if(streams.begin(), streams.end(), [&](const auto& b) {
      return b->local.get() == local && b->remote.get() == remote;
    });
    if (it == streams.end()) return;
    const bool has_video = !(*it)->video_id.empty();
    Detach(**it);
    streams.erase(it);
    if (has_video) (local ? state->local_picture : state->remote_picture).store(nullptr);
    Refresh();
  }
};

Media::Media() : impl_(std::make_unique<Impl>()) {}
Media::~Media() { ClearStreams(); }

void Media::SetAlgorithmsDir(const std::wstring& directory) {
  if (impl_->algorithm_dir == directory) return;
  impl_->algorithm_dir = directory;
  impl_->state->audio_algorithm.store(nullptr);
  impl_->state->video_algorithm.store(nullptr);
}

bool Media::Configure(bool synthetic, bool role_a, bool custom_aec, std::string& error) {
  auto& m = *impl_;
  if (m.configured) {
    if (m.synthetic == synthetic && m.role_a == role_a && m.custom == custom_aec) return true;
    error = "Restart this endpoint to change the capture source, role or echo configuration.";
    return false;
  }
  AudioProcessingHooks hooks;
  hooks.capture_pre_apm = std::make_shared<Gain>(m.state, Hook::SharedPre);
  hooks.capture_post_apm = std::make_shared<Gain>(m.state, Hook::SharedPost);
  hooks.mixed_playout = std::make_shared<Gain>(m.state, Hook::Mix);
  if (custom_aec) {
    auto echo = std::make_shared<detail::ReferenceEcho>();
    hooks.echo_canceller = echo;
    m.echo.store(std::move(echo));
  }
  if (!GlobalConfiguration::SetAudioProcessingHooks(hooks)) {
    error = "The OWT audio factory has already been created. Restart this endpoint.";
    return false;
  }
  if (synthetic)
    GlobalConfiguration::SetCustomizedAudioInputEnabled(true, std::make_unique<detail::Tone>(role_a));
  m.synthetic = synthetic;
  m.role_a = role_a;
  m.custom = custom_aec;
  m.configured = true;
  return true;
}

std::shared_ptr<LocalStream> Media::CreateLocal(bool with_audio, std::string& error) {
  std::shared_ptr<LocalStream> stream;
  if (impl_->synthetic) {
    auto source = std::make_unique<detail::MovingBars>(impl_->role_a);
    auto params = std::make_shared<LocalCustomizedStreamParameters>(with_audio, true);
    params->Resolution(source->GetWidth(), source->GetHeight());
    params->Fps(source->GetFps());
    stream = LocalStream::Create(params, std::move(source));
  } else {
    for (const auto& id : DeviceUtils::VideoCapturerIds()) {
      auto formats = DeviceUtils::VideoCapturerSupportedCapabilities(id);
      if (formats.empty()) continue;
      const auto score = [](const auto& f) {
        return std::abs(static_cast<int>(f.width) - 640) + std::abs(static_cast<int>(f.height) - 480);
      };
      std::stable_sort(formats.begin(), formats.end(),
                       [&](const auto& a, const auto& b) { return score(a) < score(b); });
      LocalCameraStreamParameters params(with_audio, true);
      params.CameraId(id);
      params.Resolution(formats.front().width, formats.front().height);
      params.Fps(std::clamp(static_cast<int>(formats.front().frameRate), 1, 30));
      int result = 0;
      stream = LocalStream::Create(params, result);
      if (result == 0 && stream && !stream->VideoTrackIds().empty()) break;
      stream.reset();
    }
  }
  if (!stream || stream->VideoTrackIds().empty() || (with_audio && stream->AudioTrackIds().empty())) {
    error = impl_->synthetic ? "OWT could not create the synthetic audio/video tracks."
                             : "OWT could not open a camera and microphone. Check device access or select synthetic input.";
    return nullptr;
  }
  return stream;
}

void Media::BindLocal(std::shared_ptr<LocalStream> s) { impl_->Add(std::move(s), nullptr); }
void Media::BindRemote(std::shared_ptr<RemoteStream> s) { impl_->Add(nullptr, std::move(s)); }
void Media::UnbindLocal(const std::shared_ptr<LocalStream>& s) { if (s) impl_->Remove(s.get(), nullptr); }
void Media::UnbindRemote(const std::shared_ptr<RemoteStream>& s) { if (s) impl_->Remove(nullptr, s.get()); }

void Media::ClearStreams() {
  auto& m = *impl_;
  for (auto& b : m.streams) m.Detach(*b);
  m.streams.clear();
  m.state->receive_marker = false;
  m.state->local_picture.store(nullptr);
  m.state->remote_picture.store(nullptr);
  m.state->tx_frames = 0;
  m.state->rx_frames = 0;
  m.state->audio_blocks = 0;
  m.state->local_audio_blocks = 0;
  m.state->local_rms = 0;
  m.state->remote_rms = 0;
  m.state->marked = 0;
  m.state->restored = 0;
  m.state->marked_decoded = 0;
  m.state->restored_timestamp = m.state->decoded_timestamp = 0;
  for (auto& item : m.state->restored_history) item = 0;
  m.state->audio_algorithm.store(nullptr);
  m.state->video_algorithm.store(nullptr);
  for (auto& h : m.state->hooks) {
    h.requested = false;
    h.bound = false;
    h.hits = 0;
    h.last_us = 0;
    h.before = h.after = 0;
  }
  {
    std::lock_guard lock(m.state->metadata);
    m.state->audio_mime.clear();
    m.state->video_mime.clear();
    m.state->audio_packets = m.state->audio_bytes = m.state->last_hash = 0;
    m.state->last_timestamp = 0;
  }
}

bool Media::SetHook(Hook hook, bool enabled, std::string& error) {
  if (static_cast<size_t>(hook) >= HookCount) { error = "Unknown media hook."; return false; }
  auto& m = *impl_;
  if (enabled && hook == Hook::TrackPre && m.custom) {
    error = "Per-track capture processing is unavailable with a global custom echo canceller.";
    return false;
  }
  const bool algorithm_hook = hook == Hook::AlgorithmAudio || hook == Hook::AlgorithmVideo;
  if (enabled && algorithm_hook && !m.state->On(hook)) {
    const bool video = hook == Hook::AlgorithmVideo;
    auto algorithm = std::make_shared<Algorithms>(m.algorithm_dir);
    if (!algorithm->Prepare(video, error)) return false;
    (video ? m.state->video_algorithm : m.state->audio_algorithm).store(std::move(algorithm));
  }
  m.state->At(hook).requested = enabled;
  m.Refresh();
  if (!enabled && algorithm_hook) {
    // Each new activation starts from a fresh model and transform state.
    (hook == Hook::AlgorithmVideo ? m.state->video_algorithm : m.state->audio_algorithm).store(nullptr);
  }
  return true;
}

bool Media::EnableReceiveMarker(bool enabled) {
  // Keep recognizing the trailer until the session ends. Ack only a bound
  // receive transformer; the sender must never tag frames before this point.
  if (enabled) impl_->state->receive_marker = true;
  impl_->Refresh();
  return !enabled || std::any_of(impl_->streams.begin(), impl_->streams.end(), [](const auto& b) {
    return b->remote && !b->video_id.empty() && b->packets && b->raw;
  });
}

bool Media::SetSendMarker(bool enabled) {
  std::string error;
  SetHook(Hook::VideoMarker, enabled, error);
  if (!enabled || impl_->state->At(Hook::VideoMarker).bound) return true;
  SetHook(Hook::VideoMarker, false, error);
  return false;
}

void Media::Collect(Snapshot& s) const {
  auto& state = *impl_->state;
  for (size_t i = 0; i < HookCount; ++i) {
    const auto& h = state.hooks[i];
    s.hooks[i] = {h.requested.load(), h.bound.load(), h.hits.load(),
                  h.before.load(), h.after.load(), h.last_us.load()};
  }
  s.local_frames = state.tx_frames;
  s.remote_frames = state.rx_frames;
  s.local_picture = state.local_picture.load();
  s.remote_picture = state.remote_picture.load();
  s.remote_audio_blocks = state.audio_blocks;
  s.local_audio_blocks = state.local_audio_blocks;
  s.local_rms = state.local_rms;
  s.remote_rms = state.remote_rms;
  s.marked_sent = state.marked;
  s.restored_received = state.restored;
  s.marked_decoded = state.marked_decoded;
  s.restored_video_timestamp = state.restored_timestamp;
  s.decoded_marked_timestamp = state.decoded_timestamp;
  {
    std::lock_guard lock(state.metadata);
    if (!state.audio_mime.empty() && s.audio_codec.empty()) s.audio_codec = state.audio_mime;
    if (!state.video_mime.empty() && s.video_codec.empty()) s.video_codec = state.video_mime;
    s.encoded_audio_packets = state.audio_packets;
    s.encoded_audio_bytes = state.audio_bytes;
    s.encoded_audio_last_hash = state.last_hash;
    s.encoded_audio_timestamp = state.last_timestamp;
    const size_t count = static_cast<size_t>(std::min<uint64_t>(state.audio_packets, state.recent_hashes.size()));
    s.received_recent_hashes.clear();
    s.received_recent_hashes.reserve(count);
    for (size_t i = 0; i < count; ++i)
      s.received_recent_hashes.push_back(state.recent_hashes[(state.audio_packets - count + i) % state.recent_hashes.size()]);
  }
  if (auto echo = impl_->echo.load()) {
    s.echo_render = echo->render_calls;
    s.echo_capture = echo->capture_calls;
    s.echo_delay_ms = echo->delay_ms;
  }
}

}  // namespace lab
