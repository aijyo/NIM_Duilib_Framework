#pragma once
#include "lab.h"
#include "owt/base/encodedaudiostreamprovider.h"
#include <functional>

namespace lab {
owt::base::AudioCodecSettings SnacSettings();
// Call before creating any SDK factory. If paths are supplied, Opus can also
// pre-register SNAC for later calls. Settings are fixed for this process.
bool PrepareCodecs(const Options& options, std::string& error);
class PacketSource {
 public:
  ~PacketSource();
  static std::unique_ptr<PacketSource> Create(const Options&,
                                              std::string& error);
  std::shared_ptr<owt::base::EncodedAudioStreamProvider> Provider() const;
  void
  Start();  // After publication; produces one complete SNAC payload per 20 ms.
  void Stop();
  uint64_t Accepted() const;
  std::vector<uint64_t> RecentHashes() const;
  std::string Error() const;

 private:
  struct Impl;
  explicit PacketSource(std::unique_ptr<Impl>);
  std::unique_ptr<Impl> impl_;
};
}  // namespace lab
