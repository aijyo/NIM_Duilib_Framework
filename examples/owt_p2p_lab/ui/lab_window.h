#pragma once

#include "../lab.h"

#include "base/base.h"
#include "duilib/UIlib.h"

#include <array>
#include <optional>

namespace labui {

struct LaunchOptions {
  lab::Options endpoint;
  std::string listen_address = "127.0.0.1";
  uint16_t listen_port = 27654;
  std::string peer_address = "127.0.0.1";
  uint16_t peer_port = 27654;
  bool start = false;
};

bool ParseOptions(LaunchOptions& options, std::wstring& error);

class LabWindow final : public ui::WindowImplBase {
 public:
  explicit LabWindow(LaunchOptions options);
  std::wstring GetSkinFolder() override { return L"owt_p2p_lab"; }
  std::wstring GetSkinFile() override { return L"main.xml"; }
  std::wstring GetWindowClassName() const override {
    return L"OwtP2pLaboratory";
  }
  ui::Control* CreateControl(const std::wstring& type) override;
  void InitWindow() override;
  LRESULT HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) override;
  LRESULT OnClose(UINT message, WPARAM wparam, LPARAM lparam,
                  BOOL& handled) override;

 private:
  void Start(lab::Role role);
  void Stop();
  void BindButtons();
  void Refresh();
  void UpdateConfig();
  void UpdateRows(const lab::Snapshot& state);
  void ApplyRow(size_t index);
  void Note(const std::wstring& text);
  void RefreshLog(const lab::Snapshot& state);
  bool Relaunch();
  void OpenSettings();
  void SyncAddressFields();
  void ReadAddressFields();
  void PickSnac();
  void PickAlgorithms();

  template <typename T>
  T* Get(const std::wstring& name) {
    return static_cast<T*>(FindControl(name));
  }
  LaunchOptions launch_;
  std::optional<lab::Options> factory_options_;
  lab::Session session_;
  size_t group_ = 0;
  bool closing_ = false;
  std::wstring detail_, previous_log_, last_error_;
  std::vector<std::wstring> notes_;
};

}  // namespace labui
