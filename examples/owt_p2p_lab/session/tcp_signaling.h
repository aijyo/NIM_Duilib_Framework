#pragma once
#include <winsock2.h>
#ifdef SendMessage
#undef SendMessage
#endif
#include <functional>
#include <memory>
#include <stdexcept>
#include "../lab.h"
#include "owt/p2p/p2psignalingchannelinterface.h"

namespace lab {
class PeerClosed final : public std::runtime_error {
 public:
  PeerClosed() : std::runtime_error("Peer disconnected") {}
};
// Sockets and receive callbacks are driven on the session thread by Poll().
// OWT can enqueue a signal from any thread.
class TcpSignaling final : public owt::p2p::P2PSignalingChannelInterface {
 public:
  using Failure = std::function<void(std::unique_ptr<owt::base::Exception>)>;
  using Control = std::function<void(const std::string&)>;
  explicit TcpSignaling(const Options& options, Control control);
  ~TcpSignaling() override;
  void Open();
  void Poll();
  bool SendControl(const std::string& message);
  bool Ready() const;
  std::string CodecForPayloadType(int payload_type) const;
  void Close(bool notify_peer = false);
  void AddObserver(owt::p2p::P2PSignalingChannelObserver& observer) override;
  void RemoveObserver(owt::p2p::P2PSignalingChannelObserver& observer) override;
  void Connect(const std::string& host,
               const std::string& token,
               std::function<void(const std::string&)> success,
               Failure failure) override;
  void Disconnect(std::function<void()> success, Failure failure) override;
  void SendMessage(const std::string& message,
                   const std::string& target,
                   std::function<void()> success,
                   Failure failure) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace lab
