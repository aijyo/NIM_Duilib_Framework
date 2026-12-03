#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lab {

enum class Role { Listen, Connect };
enum class Source { Synthetic, Device };
enum class Codec { Opus, Snac, EncodedSnac };
enum class Echo { Builtin, Custom };
enum class Hook {
  SharedPre,
  SharedPost,
  Mix,
  TrackPre,
  TrackSend,
  TrackReceive,
  VideoSend,
  VideoReceive,
  VideoEncodedSend,
  VideoEncodedReceive,
  VideoDrop,
  VideoMarker,
  AudioEncodedReceive,
  VideoDropReceive,
  AlgorithmAudio,
  AlgorithmVideo,
  Count
};
constexpr size_t HookCount = static_cast<size_t>(Hook::Count);

struct Options {
  Role role = Role::Listen;
  std::string address = "127.0.0.1";
  uint16_t port = 27654;
  Source source = Source::Synthetic;
  Codec codec = Codec::Opus;
  Echo echo = Echo::Builtin;
  std::wstring snac_dll;
  std::wstring snac_assets;
  std::wstring algorithms_dir;  // AlgorithmsUI app directory, optional.
};

struct HookState {
  bool requested = false;
  bool bound = false;
  uint64_t hits = 0;
  double before_rms = 0;  // Linear PCM16 amplitude, 0..32768.
  double after_rms = 0;
  uint64_t last_us = 0;
};

// Immutable, tightly packed top-down BGRA. Safe to retain while the UI paints.
struct Picture {
  int width = 0, height = 0;
  std::vector<uint8_t> bgra;
};
struct Snapshot {
  bool running = false, signaling = false, published = false;
  bool factory_configured = false;
  uint64_t local_frames = 0, remote_frames = 0, remote_audio_blocks = 0;
  uint64_t local_audio_blocks = 0;
  double local_rms = 0, remote_rms = 0;
  std::string state, error, audio_codec, video_codec;
  uint64_t packets_sent = 0, packets_received = 0;
  uint64_t encoded_audio_packets = 0, marked_sent = 0, restored_received = 0;
  uint64_t marked_decoded = 0;
  uint32_t restored_video_timestamp = 0, decoded_marked_timestamp = 0;
  uint64_t encoded_audio_last_hash = 0, encoded_audio_bytes = 0;
  uint32_t encoded_audio_timestamp = 0;
  uint64_t provider_accepted = 0;
  std::vector<uint64_t> provider_recent_hashes, received_recent_hashes;
  uint64_t echo_render = 0, echo_capture = 0;
  int echo_delay_ms = 0;
  std::array<HookState, HookCount> hooks{};
  std::shared_ptr<const Picture> local_picture, remote_picture;
  std::vector<std::string> log;  // Recent messages in chronological order.
};

class Session {
 public:
  Session();
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  // Control methods are called from one application thread. Error strings are
  // UTF-8.
  bool Start(const Options& options, std::string& error);
  void Stop();
  bool SetHook(Hook hook, bool enable, std::string& error);
  Snapshot Read() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lab
