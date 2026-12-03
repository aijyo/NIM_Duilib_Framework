#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace lab {
class NativeLibrary {
 public:
  explicit NativeLibrary(const std::filesystem::path& path) {
    if (path.empty() || !std::filesystem::is_regular_file(path))
      throw std::runtime_error("Missing DLL: " + path.filename().string());
    handle_ = LoadLibraryExW(
        std::filesystem::absolute(path).c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!handle_)
      throw std::runtime_error("Cannot load " + path.filename().string() +
                               " (Win32 " + std::to_string(GetLastError()) +
                               ")");
  }
  ~NativeLibrary() { FreeLibrary(handle_); }
  NativeLibrary(const NativeLibrary&) = delete;
  template <class T>
  T Get(const char* name) const {
    auto address = GetProcAddress(handle_, name);
    if (!address)
      throw std::runtime_error(std::string("Missing DLL export: ") + name);
    return reinterpret_cast<T>(address);
  }

 private:
  HMODULE handle_{};
};
}  // namespace lab
