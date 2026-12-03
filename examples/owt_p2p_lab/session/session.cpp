#include "tcp_signaling.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include "../codec.h"
#include "../lab.h"
#include "../media/media.h"
#include "owt/p2p/p2pclient.h"

namespace lab {
namespace {
using namespace owt::base;
using namespace owt::p2p;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

enum class EventKind { Remote, Ended, Published, Stats, Error };
struct Event {
  EventKind kind;
  std::string message;
  std::shared_ptr<RemoteStream> remote;
  std::shared_ptr<P2PPublication> publication;
  std::shared_ptr<RTCStatsReport> stats;
};
// Each connection has its own mailbox, so a late SDK callback cannot update a
// new call.
class Events final : public P2PClientObserver {
 public:
  void Add(Event event) {
    std::lock_guard lock(mutex_);
    if (!closed_)
      queue_.push_back(std::move(event));
  }
  std::deque<Event> Take() {
    std::lock_guard lock(mutex_);
    return std::exchange(queue_, {});
  }
  void Close() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    queue_.clear();
  }
  void OnStreamAdded(std::shared_ptr<RemoteStream> stream) override {
    Event event{EventKind::Remote};
    event.remote = std::move(stream);
    Add(std::move(event));
  }
  void OnServerDisconnected() override {
    Add({EventKind::Error, "Signaling disconnected"});
  }

 private:
  std::mutex mutex_;
  bool closed_ = false;
  std::deque<Event> queue_;
};
class StreamEnd final : public StreamObserver {
 public:
  StreamEnd(std::shared_ptr<Events> events,
            const std::shared_ptr<RemoteStream>& stream)
      : events_(std::move(events)), stream_(stream) {}
  void OnEnded() override {
    if (auto stream = stream_.lock())
      events_->Add({EventKind::Ended, stream->Id(), std::move(stream)});
  }

 private:
  std::shared_ptr<Events> events_;
  std::weak_ptr<RemoteStream> stream_;
};
struct RemoteBinding {
  std::shared_ptr<RemoteStream> stream;
  std::unique_ptr<StreamEnd> ended;
};
bool IgnoredCodec(const std::string& name) {
  auto eq = [&](const char* other) { return _stricmp(name.c_str(), other) == 0; };
  return eq("rtx") || eq("red") || eq("ulpfec") || eq("flexfec-03") ||
         eq("cn") || eq("telephone-event");
}
int PayloadTypeFromCodecId(const std::string& codec_id,
                           const std::string& transport_id) {
  size_t pos = std::string::npos;
  if (!transport_id.empty()) {
    const size_t found = codec_id.find(transport_id + "_");
    if (found != std::string::npos)
      pos = found + transport_id.size() + 1;
  }
  if (pos == std::string::npos) {
    pos = codec_id.find('_');
    if (pos != std::string::npos)
      ++pos;
  }
  if (pos == std::string::npos || pos >= codec_id.size())
    return -1;
  int pt = 0;
  size_t digits = 0;
  while (pos < codec_id.size() && codec_id[pos] >= '0' &&
         codec_id[pos] <= '9' && digits < 3) {
    pt = pt * 10 + (codec_id[pos++] - '0');
    ++digits;
  }
  return digits && pt <= 127 ? pt : -1;
}
void ReadStats(const RTCStatsReport& report,
               const TcpSignaling* channel,
               Snapshot& state) {
  uint64_t sent = 0, received = 0;
  for (const auto& stat : report) {
    const RTCRTPStreamStats* rtp = nullptr;
    if (stat.type == "inbound-rtp") {
      auto& value = static_cast<const RTCInboundRTPStreamStats&>(stat);
      received += value.packets_received;
      if (value.packets_received)
        rtp = &value;
    } else if (stat.type == "outbound-rtp") {
      auto& value = static_cast<const RTCOutboundRTPStreamStats&>(stat);
      sent += value.packets_sent;
      if (value.packets_sent)
        rtp = &value;
    }
    if (!rtp)
      continue;
    std::string mime;
    const auto* codec = report.Get(rtp->codec_id);
    if (codec && codec->type == "codec") {
      mime = static_cast<const RTCCodecStats*>(codec)->mime_type;
    } else if (channel && !rtp->codec_id.empty()) {
      const int pt = PayloadTypeFromCodecId(rtp->codec_id, rtp->transport_id);
      if (pt >= 0) {
        const auto enc = channel->CodecForPayloadType(pt);
        if (!enc.empty() && !IgnoredCodec(enc) &&
            (rtp->kind == "audio" || rtp->kind == "video"))
          mime = rtp->kind + "/" + enc;
      }
    }
    if (mime.starts_with("audio/"))
      state.audio_codec = mime;
    if (mime.starts_with("video/") && mime != "video/rtx" &&
        mime != "video/red" && mime != "video/ulpfec")
      state.video_codec = mime;
  }
  state.packets_sent = sent;
  state.packets_received = received;
}
}  // namespace

struct Session::Impl {
  Impl() : worker([this] { Loop(); }) {}
  ~Impl() {
    Invoke([this] {
      End("");
      quit = true;
    });
    worker.join();
  }

  template <class F>
  auto Invoke(F action) -> decltype(action()) {
    auto job = std::make_shared<std::packaged_task<decltype(action())()>>(
        std::move(action));
    auto done = job->get_future();
    {
      std::lock_guard lock(command_mutex);
      commands.emplace_back([job] { (*job)(); });
    }
    command_cv.notify_one();
    return done.get();
  }
  void Loop() {
    while (!quit) {
      std::deque<std::function<void()>> work;
      {
        std::unique_lock lock(command_mutex);
        if (state.running)
          command_cv.wait_for(lock, 8ms, [&] { return !commands.empty(); });
        else
          command_cv.wait(lock, [&] { return !commands.empty(); });
        work.swap(commands);
      }
      for (auto& command : work)
        command();
      if (!state.running)
        continue;
      try {
        Tick();
      } catch (const PeerClosed&) {
        End("", false);
        SetState("Peer disconnected");
        SnapshotNow();
      } catch (const std::exception& e) {
        End(e.what());
      }
    }
  }
  void Log(const std::string& message) {
    if (state.log.size() == 80)
      state.log.erase(state.log.begin());
    state.log.push_back(message);
  }
  void SetState(const std::string& text) {
    if (state.state != text) {
      state.state = text;
      Log(text);
    }
  }
  void SnapshotNow() {
    state.factory_configured = configured;
    std::lock_guard lock(snapshot_mutex);
    published_snapshot = state;
  }
  void End(const std::string& error, bool notify_peer = true) {
    if (events)
      events->Close();
    if (channel)
      channel->Close(notify_peer && error.empty());
    // Stop producers before closing their publication and detach sinks while
    // tracks still exist.
    if (packet_source)
      packet_source->Stop();
    marker_wanted = marker_active = false;
    if (configured) {
      media.SetSendMarker(false);
      media.ClearStreams();
    }
    for (auto& binding : remotes)
      binding.stream->RemoveObserver(*binding.ended);
    if (client) {
      client->RemoveObserver(*events);
      if (state.signaling)
        client->Stop(peer, nullptr, nullptr);
      client->Disconnect(nullptr, nullptr);
      channel->RemoveObserver(*client);
    }
    publications.clear();
    client.reset();
    remotes.clear();
    events.reset();
    for (auto& stream : locals)
      stream->Close();
    locals.clear();
    packet_source.reset();
    channel.reset();
    state.running = state.signaling = state.published = false;
    for (auto& hook : state.hooks)
      hook.bound = false;
    if (!error.empty()) {
      state.error = error;
      SetState(error);
    } else {
      SetState("Disconnected");
    }
    SnapshotNow();
  }
  bool Begin(const Options& next, std::string& error) {
    if (state.running) {
      error = "Disconnect the current call first";
      return false;
    }
    if (configured &&
        (options.source != next.source || options.echo != next.echo ||
         (options.role != next.role && next.source == Source::Synthetic))) {
      error =
          "Restart this endpoint to change capture source, synthetic role or "
          "AEC configuration";
      return false;
    }
    options = next;
    state = {};
    peer = options.role == Role::Listen ? "B" : "A";
    started_publish = false;
    peer_published = false;
    marker_ticket = 0;
    seen_video = seen_audio = false;
    next_stats = next_snapshot = Clock::now();
    try {
      events = std::make_shared<Events>();
      // The channel retains the observer until the SDK's queued notifications
      // have drained.
      channel = std::make_shared<TcpSignaling>(
          options, [this, lifetime = events](const std::string& msg) {
            OnControl(msg);
          });
      channel->Open();
      if (!PrepareCodecs(options, error))
        throw std::runtime_error(error);
      media.SetAlgorithmsDir(options.algorithms_dir);
      if (!configured) {
        if (!media.Configure(options.source == Source::Synthetic,
                             options.role == Role::Listen,
                             options.echo == Echo::Custom, error))
          throw std::runtime_error(error);
        configured = true;
      }
      if (options.codec == Codec::EncodedSnac) {
        packet_source = PacketSource::Create(options, error);
        if (!packet_source)
          throw std::runtime_error(error);
        auto stream = LocalStream::Create(packet_source->Provider());
        if (!stream)
          throw std::runtime_error("Cannot create the encoded audio track");
        locals.push_back(std::move(stream));
      }
      auto stream =
          media.CreateLocal(options.codec != Codec::EncodedSnac, error);
      if (!stream)
        throw std::runtime_error(error);
      locals.push_back(std::move(stream));
      for (auto& local : locals)
        media.BindLocal(local);
      P2PClientConfiguration cfg;
      if (options.codec == Codec::Opus)
        cfg.audio_encodings.emplace_back(
            AudioCodecParameters(AudioCodec::kOpus, 2, 48000), 0);
      else
        cfg.audio_encodings.emplace_back(
            AudioCodecParameters(SnacSettings().format), 0);
      cfg.video_encodings.emplace_back(
          VideoCodecParameters(VideoCodec::kVp8, ""), 0, false);
      client = std::make_shared<P2PClient>(cfg, channel);
      client->AddObserver(*events);
      client->AddAllowedRemoteId(peer);
      client->Connect(
          "", options.role == Role::Listen ? "A" : "B",
          [this](const std::string&) {
            state.signaling = true;
            SetState("Signaling connected; negotiating media");
            negotiation_until = Clock::now() + 45s;
            if (options.role == Role::Listen)
              PublishNext();
          },
          [event_queue = events](auto ex) {
            event_queue->Add({EventKind::Error, ex->Message()});
          });
      state.running = true;
      SetState(options.role == Role::Listen ? "Listening for endpoint B"
                                            : "Connecting to endpoint A");
      SnapshotNow();
      return true;
    } catch (const std::exception& e) {
      error = e.what();
      End(error);
      return false;
    }
  }
  void PublishNext() {
    started_publish = true;
    const size_t index = publications.size();
    if (index >= locals.size())
      return;
    client->Publish(
        peer, locals[index],
        [event_queue = events](auto pub) {
          Event event{EventKind::Published};
          event.publication = std::move(pub);
          event_queue->Add(std::move(event));
        },
        [event_queue = events](auto ex) {
          event_queue->Add({EventKind::Error, "Publish: " + ex->Message()});
        });
  }
  void OnControl(const std::string& msg) {
    if (msg == "published") {
      peer_published = true;
      return;
    }
    const auto sep = msg.find(' ');
    if (sep == std::string::npos || msg.size() > 45)
      throw std::runtime_error("Invalid lab control record");
    const auto name = msg.substr(0, sep), ticket = msg.substr(sep + 1);
    if (ticket.empty() || ticket.size() > 10 ||
        ticket.find_first_not_of("0123456789") != std::string::npos)
      throw std::runtime_error("Invalid VP8 marker ticket");
    if (name == "marker-prepare") {
      const bool ready = media.EnableReceiveMarker(true);
      if (!channel->SendControl(
              std::string(ready ? "marker-ready " : "marker-unavailable ") +
              ticket))
        throw std::runtime_error("Cannot reply to marker request");
    } else if (name == "marker-ready" || name == "marker-unavailable") {
      if (!marker_wanted || ticket != std::to_string(marker_ticket))
        return;
      marker_active = name == "marker-ready" && media.SetSendMarker(true);
      if (!marker_active)
        marker_wanted = false;
      Log(marker_active
              ? "VP8 peer restorer acknowledged; sender marking enabled"
              : "VP8 marker unavailable: remote video track is not ready");
    } else {
      throw std::runtime_error("Unknown lab control record");
    }
  }
  void OnEvent(Event& event) {
    switch (event.kind) {
      case EventKind::Error:
        throw std::runtime_error(event.message);
      case EventKind::Published:
        publications.push_back(std::move(event.publication));
        if (packet_source && publications.size() == 1)
          packet_source->Start();
        if (publications.size() < locals.size())
          PublishNext();
        else {
          state.published = true;
          Log("Local publication acknowledged");
          if (!channel->SendControl("published"))
            throw std::runtime_error("Cannot confirm local publication");
        }
        break;
      case EventKind::Remote: {
        const auto id = event.remote->Id();
        DropRemote(id);
        auto end = std::make_unique<StreamEnd>(events, event.remote);
        event.remote->AddObserver(*end);
        media.BindRemote(event.remote);
        remotes.push_back({std::move(event.remote), std::move(end)});
        Log("Remote stream attached: " + id);
        break;
      }
      case EventKind::Ended:
        DropRemote(event.message, event.remote.get());
        break;
      case EventKind::Stats:
        ReadStats(*event.stats, channel.get(), state);
        break;
    }
  }
  void DropRemote(const std::string& id,
                  const RemoteStream* expected = nullptr) {
    auto found =
        std::find_if(remotes.begin(), remotes.end(), [&](const auto& x) {
          return x.stream->Id() == id &&
                 (!expected || expected == x.stream.get());
        });
    if (found != remotes.end()) {
      found->stream->RemoveObserver(*found->ended);
      media.UnbindRemote(found->stream);
      remotes.erase(found);
      Log("Remote stream detached: " + id);
    }
  }
  void Tick() {
    channel->Poll();
    for (auto& event : events->Take())
      OnEvent(event);
    const auto now = Clock::now();
    if (state.signaling && !(state.published && seen_audio && seen_video) &&
        now > negotiation_until)
      throw std::runtime_error(
          "Media timed out; check the remote endpoint, capture devices and "
          "network");
    if (state.signaling && started_publish && now >= next_stats) {
      next_stats = now + 1s;
      client->GetConnectionStats(
          peer,
          [event_queue = events](std::shared_ptr<RTCStatsReport> report) {
            if (!report)
              return;
            Event event{EventKind::Stats};
            event.stats = std::move(report);
            event_queue->Add(std::move(event));
          },
          nullptr);
    }
    if (now < next_snapshot)
      return;
    next_snapshot = now + 60ms;
    media.Collect(state);
    // The regular OWT publication callback can arrive before its offer is
    // applied. Wait for decoded media before letting B initiate reverse
    // negotiation.
    if (options.role == Role::Connect && peer_published && !started_publish &&
        state.remote_audio_blocks && state.remote_frames)
      PublishNext();
    if (packet_source) {
      state.provider_accepted = packet_source->Accepted();
      state.provider_recent_hashes = packet_source->RecentHashes();
      const auto failure = packet_source->Error();
      if (!failure.empty())
        throw std::runtime_error(failure);
    }
    if (marker_wanted && !marker_active && now > marker_until) {
      marker_wanted = false;
      Log("VP8 marker acknowledgement timed out");
    }
    auto& marker = state.hooks[static_cast<size_t>(Hook::VideoMarker)];
    marker.requested = marker_wanted;
    marker.bound = marker_active;
    if (!seen_audio && state.remote_audio_blocks) {
      seen_audio = true;
      Log("First remote decoded audio");
    }
    if (!seen_video && state.remote_frames) {
      seen_video = true;
      Log("First remote decoded video");
    }
    if (state.published && seen_audio && seen_video)
      SetState("Duplex media active");
    SnapshotNow();
  }
  bool Set(Hook hook, bool enable, std::string& error) {
    if (!state.running || static_cast<size_t>(hook) >= HookCount) {
      error = "Start the endpoint before changing its hooks";
      return false;
    }
    if (enable && options.codec == Codec::EncodedSnac &&
        (hook == Hook::TrackPre || hook == Hook::TrackSend ||
         hook == Hook::AlgorithmAudio || hook == Hook::SharedPre ||
         hook == Hook::SharedPost)) {
      error = "Pre-encoded audio bypasses capture PCM";
      return false;
    }
    if (hook == Hook::VideoMarker) {
      if (enable) {
        if (!state.published || !channel->Ready()) {
          error = "Wait for the video publication";
          return false;
        }
        if (!marker_wanted &&
            !channel->SendControl("marker-prepare " +
                                  std::to_string(++marker_ticket))) {
          error = "Cannot request remote VP8 restoration";
          return false;
        }
        marker_wanted = true;
        marker_until = Clock::now() + 5s;
      } else {
        marker_wanted = marker_active = false;
        media.SetSendMarker(false);
      }
    } else if (!media.SetHook(hook, enable, error)) {
      return false;
    }
    next_snapshot = Clock::time_point::min();
    return true;
  }
  Options options;
  std::string peer;
  bool configured = false, started_publish = false, peer_published = false;
  bool seen_video = false, seen_audio = false;
  bool marker_wanted = false, marker_active = false;
  uint32_t marker_ticket = 0;
  Clock::time_point next_stats, next_snapshot, negotiation_until, marker_until;
  Media media;
  std::shared_ptr<Events> events;
  std::shared_ptr<TcpSignaling> channel;
  std::shared_ptr<P2PClient> client;
  std::vector<std::shared_ptr<LocalStream>> locals;
  std::vector<std::shared_ptr<P2PPublication>> publications;
  std::vector<RemoteBinding> remotes;
  std::unique_ptr<PacketSource> packet_source;
  Snapshot state;
  mutable std::mutex snapshot_mutex;
  Snapshot published_snapshot;
  std::mutex command_mutex;
  std::condition_variable command_cv;
  std::deque<std::function<void()>> commands;
  bool quit = false;
  std::thread worker;
};

Session::Session() : impl_(std::make_unique<Impl>()) {}
Session::~Session() = default;
bool Session::Start(const Options& options, std::string& error) {
  return impl_->Invoke([&] { return impl_->Begin(options, error); });
}
void Session::Stop() {
  impl_->Invoke([&] { impl_->End(""); });
}
bool Session::SetHook(Hook hook, bool enable, std::string& error) {
  return impl_->Invoke([&] { return impl_->Set(hook, enable, error); });
}
Snapshot Session::Read() const {
  std::lock_guard lock(impl_->snapshot_mutex);
  return impl_->published_snapshot;
}
}  // namespace lab
