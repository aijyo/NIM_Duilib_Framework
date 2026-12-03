#include "tcp_signaling.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#pragma comment(lib, "ws2_32.lib")

namespace lab {
namespace {
using Clock = std::chrono::steady_clock;
constexpr size_t kMaxFrame = 2 * 1024 * 1024;
constexpr size_t kMaxQueued = 4 * kMaxFrame;
constexpr size_t kHeader = 5;
enum class Stage { Closed, Listening, Retrying, Connecting, Hello, Ready };

void SocketError(const std::string& what, int code = WSAGetLastError()) {
  throw std::runtime_error(what + " (Winsock " + std::to_string(code) + ")");
}
void Nonblocking(SOCKET fd) {
  u_long value = 1;
  if (ioctlsocket(fd, FIONBIO, &value) == SOCKET_ERROR)
    SocketError("ioctlsocket");
}
void CloseSocket(SOCKET& fd) {
  if (fd != INVALID_SOCKET)
    closesocket(std::exchange(fd, INVALID_SOCKET));
}
}  // namespace

struct TcpSignaling::Impl {
  Impl(const Options& opts, Control on_control)
      : options(opts),
        control(std::move(on_control)),
        me(opts.role == Role::Listen ? "A" : "B"),
        peer(me == "A" ? "B" : "A"),
        format(opts.codec == Codec::Opus ? "opus/48000" : "x-snac/48000/p20") {
    WSADATA wsa{};
    const int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (result != 0)
      SocketError("WSAStartup", result);
  }
  ~Impl() {
    Close();
    WSACleanup();
  }

  void Close() {
    std::lock_guard lock(out_mutex);
    stage = Stage::Closed;
    CloseSocket(listener);
    CloseSocket(socket);
    outbound.clear();
    queued = offset = 0;
    input.clear();
    connected = {};
    std::lock_guard rlock(rtpmap_mutex);
    rtpmap.clear();
  }
  void LearnRtpmap(const std::string& body) {
    constexpr std::string_view tag = "a=rtpmap:";
    size_t pos = 0;
    while ((pos = body.find(tag, pos)) != std::string::npos) {
      pos += tag.size();
      int pt = 0;
      size_t digits = 0;
      while (pos < body.size() && body[pos] >= '0' && body[pos] <= '9' &&
             digits < 3) {
        pt = pt * 10 + (body[pos++] - '0');
        ++digits;
      }
      if (!digits || pt > 127 || pos >= body.size() || body[pos] != ' ')
        continue;
      ++pos;
      const size_t start = pos;
      while (pos < body.size() && body[pos] != '/' && body[pos] != ' ' &&
             body[pos] != '\r' && body[pos] != '\n' && body[pos] != '\\' &&
             body[pos] != '"') {
        ++pos;
      }
      if (pos > start) {
        std::lock_guard lock(rtpmap_mutex);
        rtpmap[pt] = body.substr(start, pos - start);
      }
    }
  }
  bool Enqueue(char type, const std::string& body) {
    if (body.size() > kMaxFrame)
      return false;
    uint32_t length = htonl(static_cast<uint32_t>(body.size()));
    std::string record(1, type);
    record.append(reinterpret_cast<const char*>(&length), sizeof(length));
    record.append(body);
    std::lock_guard lock(out_mutex);
    if (stage == Stage::Closed || (type != 'H' && stage != Stage::Ready) ||
        queued + record.size() > kMaxQueued)
      return false;
    queued += record.size();
    outbound.push_back(std::move(record));
    return true;
  }
  void Hello() {
    stage = Stage::Hello;
    deadline = Clock::now() + std::chrono::seconds(20);
    if (!Enqueue('H', "OWT-LAB/1 " + me + " " + format))
      throw std::runtime_error("Cannot send the lab handshake");
  }
  void Open() {
    addr.sin_family = AF_INET;
    addr.sin_port = htons(options.port);
    const auto ip =
        options.address == "localhost" ? "127.0.0.1" : options.address;
    if (!options.port || inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1)
      throw std::runtime_error(
          "Enter an IPv4 address and a port from 1 to 65535");
    if (options.role == Role::Connect && addr.sin_addr.s_addr == INADDR_ANY)
      throw std::runtime_error("Use the listener's IPv4 address, not 0.0.0.0");
    if (options.role == Role::Connect) {
      deadline = Clock::now() + std::chrono::seconds(12);
      TryConnect();
    } else {
      CreateSocket();
      BOOL exclusive = TRUE;
      if (setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                     reinterpret_cast<const char*>(&exclusive),
                     sizeof(exclusive)) != 0)
        SocketError("Exclusive listener");
      if (bind(socket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
        SocketError("Cannot listen on " + options.address + ":" +
                    std::to_string(options.port));
      if (listen(socket, 1) != 0)
        SocketError("listen");
      listener = std::exchange(socket, INVALID_SOCKET);
      stage = Stage::Listening;
    }
  }
  void CreateSocket() {
    socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == INVALID_SOCKET)
      SocketError("socket");
    Nonblocking(socket);
  }
  void ConnectError(int err) {
    if (err != WSAECONNREFUSED || Clock::now() >= deadline)
      SocketError("Cannot connect to endpoint A; check address and port", err);
    CloseSocket(socket);
    retry_at = Clock::now() + std::chrono::milliseconds(300);
    stage = Stage::Retrying;
  }
  void TryConnect() {
    CreateSocket();
    if (::connect(socket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) ==
        0) {
      Hello();
    } else {
      const auto err = WSAGetLastError();
      if (err == WSAEWOULDBLOCK)
        stage = Stage::Connecting;
      else
        ConnectError(err);
    }
  }
  void Flush() {
    std::lock_guard lock(out_mutex);
    while (!outbound.empty()) {
      const auto& data = outbound.front();
      const int n = send(socket, data.data() + offset,
                         static_cast<int>(data.size() - offset), 0);
      if (n == SOCKET_ERROR) {
        const auto err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK)
          return;
        SocketError("TCP signaling write", err);
      }
      if (!n)
        throw std::runtime_error("TCP signaling write closed");
      offset += n;
      queued -= n;
      if (offset == data.size()) {
        outbound.pop_front();
        offset = 0;
      }
    }
  }
  void Dispatch(char type, const std::string& body) {
    if (stage == Stage::Hello) {
      if (type != 'H' || body != "OWT-LAB/1 " + peer + " " + format)
        throw std::runtime_error(
            "Peer role, protocol or audio format mismatch; select matching "
            "Opus or SNAC");
      stage = Stage::Ready;
      if (connected)
        std::exchange(connected, {})(me);
    } else if (type == 'S' && observer) {
      LearnRtpmap(body);
      observer->OnSignalingMessage(body, peer);
    } else if (type == 'C') {
      control(body);
    } else if (type == 'X' && body.empty()) {
      throw PeerClosed();
    } else {
      throw std::runtime_error("Unsupported P2P lab signaling message");
    }
  }
  void Receive() {
    std::array<char, 16384> buf;
    // Bound each iteration so a burst cannot starve hangup and UI commands.
    for (int chunk = 0; chunk < 16; ++chunk) {
      int n = recv(socket, buf.data(), static_cast<int>(buf.size()), 0);
      if (n == SOCKET_ERROR) {
        const auto err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK)
          return;
        SocketError("TCP signaling read", err);
      }
      if (!n) {
        if (stage == Stage::Ready)
          throw PeerClosed();
        throw std::runtime_error(
            "Peer closed before the signaling handshake completed");
      }
      input.insert(input.end(), buf.data(), buf.data() + n);
      size_t consumed = 0;
      while (input.size() - consumed >= kHeader) {
        uint32_t encoded;
        std::memcpy(&encoded, input.data() + consumed + 1, sizeof(encoded));
        const size_t len = ntohl(encoded);
        if (len > kMaxFrame)
          throw std::runtime_error("Oversized signaling message");
        if (input.size() - consumed - kHeader < len)
          break;
        const char type = input[consumed];
        std::string body(input.data() + consumed + kHeader, len);
        consumed += kHeader + len;
        Dispatch(type, body);
      }
      input.erase(input.begin(), input.begin() + consumed);
    }
  }
  void Poll() {
    if (stage == Stage::Closed)
      return;
    if (stage == Stage::Listening) {
      socket = accept(listener, nullptr, nullptr);
      if (socket == INVALID_SOCKET) {
        if (WSAGetLastError() != WSAEWOULDBLOCK)
          SocketError("accept");
        return;
      }
      CloseSocket(listener);
      Nonblocking(socket);
      Hello();
    }
    if (stage != Stage::Ready && Clock::now() > deadline)
      throw std::runtime_error(
          "Signaling timed out; check address, port and peer configuration");
    if (stage == Stage::Retrying) {
      if (Clock::now() >= retry_at)
        TryConnect();
      return;
    }
    if (stage == Stage::Connecting) {
      fd_set write_set, errors;
      FD_ZERO(&write_set);
      FD_ZERO(&errors);
      FD_SET(socket, &write_set);
      FD_SET(socket, &errors);
      timeval timeout{};
      const int ready = select(0, nullptr, &write_set, &errors, &timeout);
      if (ready == SOCKET_ERROR)
        SocketError("select");
      if (!ready)
        return;
      int err = 0, length = sizeof(err);
      if (getsockopt(socket, SOL_SOCKET, SO_ERROR,
                     reinterpret_cast<char*>(&err), &length) != 0)
        SocketError("getsockopt");
      if (err) {
        ConnectError(err);
        return;
      }
      Hello();
    }
    Flush();
    Receive();
  }
  Options options;
  Control control;
  const std::string me, peer, format;
  SOCKET listener = INVALID_SOCKET, socket = INVALID_SOCKET;
  sockaddr_in addr{};
  std::atomic<Stage> stage{Stage::Closed};
  Clock::time_point deadline, retry_at;
  owt::p2p::P2PSignalingChannelObserver* observer = nullptr;
  std::function<void(const std::string&)> connected;
  std::mutex out_mutex;
  std::deque<std::string> outbound;
  size_t offset = 0, queued = 0;
  std::vector<char> input;
  mutable std::mutex rtpmap_mutex;
  std::unordered_map<int, std::string> rtpmap;
};

TcpSignaling::TcpSignaling(const Options& o, Control control)
    : impl_(std::make_unique<Impl>(o, std::move(control))) {}
TcpSignaling::~TcpSignaling() = default;
void TcpSignaling::Open() {
  impl_->Open();
}
void TcpSignaling::Poll() {
  impl_->Poll();
}
void TcpSignaling::Close(bool notify_peer) {
  // Tell the peer to tear down its local OWT client before shutdown. If TCP
  // is already broken, peer closure is also detected by its read loop.
  if (notify_peer && Ready()) {
    try {
      if (impl_->Enqueue('X', {}))
        impl_->Flush();
    } catch (const std::runtime_error&) {
    }
  }
  impl_->Close();
}
bool TcpSignaling::Ready() const {
  return impl_->stage == Stage::Ready;
}
std::string TcpSignaling::CodecForPayloadType(int payload_type) const {
  std::lock_guard lock(impl_->rtpmap_mutex);
  auto it = impl_->rtpmap.find(payload_type);
  return it == impl_->rtpmap.end() ? std::string{} : it->second;
}
bool TcpSignaling::SendControl(const std::string& body) {
  return impl_->Enqueue('C', body);
}
void TcpSignaling::AddObserver(
    owt::p2p::P2PSignalingChannelObserver& observer) {
  impl_->observer = &observer;
}
void TcpSignaling::RemoveObserver(
    owt::p2p::P2PSignalingChannelObserver& observer) {
  if (impl_->observer == &observer)
    impl_->observer = nullptr;
}
void TcpSignaling::Connect(const std::string&,
                           const std::string&,
                           std::function<void(const std::string&)> success,
                           Failure) {
  impl_->connected = std::move(success);
}
void TcpSignaling::Disconnect(std::function<void()> success, Failure) {
  Close();
  if (success)
    success();
}
void TcpSignaling::SendMessage(const std::string& message,
                               const std::string& target,
                               std::function<void()> success,
                               Failure failure) {
  impl_->LearnRtpmap(message);
  if (target == impl_->peer && impl_->Enqueue('S', message)) {
    if (success)
      success();
  } else if (failure) {
    failure(std::make_unique<owt::base::Exception>(
        owt::base::ExceptionType::kP2PMessageTargetUnreachable,
        "Signaling peer unavailable"));
  }
}
}  // namespace lab
