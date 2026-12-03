#pragma once

#include "../lab.h"

namespace owt::base {
class LocalStream;
class RemoteStream;
}

namespace lab {

class Media {
 public:
  Media();
  ~Media();
  Media(const Media&) = delete;
  Media& operator=(const Media&) = delete;

  // Configure once per process, before the first OWT stream or client.
  bool Configure(bool synthetic, bool role_a, bool custom_aec, std::string& error);
  void SetAlgorithmsDir(const std::wstring& directory);
  std::shared_ptr<owt::base::LocalStream> CreateLocal(bool with_audio, std::string& error);
  void BindLocal(std::shared_ptr<owt::base::LocalStream> stream);
  void BindRemote(std::shared_ptr<owt::base::RemoteStream> stream);
  void UnbindLocal(const std::shared_ptr<owt::base::LocalStream>& stream);
  void UnbindRemote(const std::shared_ptr<owt::base::RemoteStream>& stream);
  void ClearStreams();

  // Session serializes control calls. Collect is also safe on the UI thread.
  bool SetHook(Hook hook, bool enabled, std::string& error);
  bool EnableReceiveMarker(bool enabled);
  bool SetSendMarker(bool enabled);
  void Collect(Snapshot& snapshot) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lab
