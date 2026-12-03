#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace owt {
namespace base {
struct MutableI420VideoFrame;
}
}  // namespace owt
namespace lab {
class Algorithms {
 public:
  explicit Algorithms(std::wstring app_dir);
  ~Algorithms();
  bool Prepare(bool video, std::string& error);
  bool Audio(int16_t* data, int rate, size_t channels, size_t frames);
  bool Video(const owt::base::MutableI420VideoFrame& frame);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace lab
