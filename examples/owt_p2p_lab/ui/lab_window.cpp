#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#ifdef SendMessage
#undef SendMessage
#endif
#include "lab_window.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <shellapi.h>
#include <shlobj.h>

namespace labui {
namespace {
using H = lab::Hook;
constexpr UINT_PTR kRefresh = 0x41D7;
constexpr UINT kStart = WM_APP + 0x43A;
constexpr UINT kRestart = WM_APP + 0x43B;

std::wstring Wide(const std::string& value) {
  if (value.empty()) return {};
  const auto n = MultiByteToWideChar(
      CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
  std::wstring result(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                      result.data(), n);
  return result;
}

std::string Utf8(const std::wstring& value) {
  if (value.empty()) return {};
  const auto n = WideCharToMultiByte(CP_UTF8, 0, value.data(),
                                     static_cast<int>(value.size()), nullptr, 0,
                                     nullptr, nullptr);
  std::string result(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                      result.data(), n, nullptr, nullptr);
  return result;
}

std::wstring Env(const wchar_t* key) {
  const DWORD size = GetEnvironmentVariableW(key, nullptr, 0);
  if (!size) return {};
  std::wstring result(size, L'\0');
  const DWORD used = GetEnvironmentVariableW(key, result.data(), size);
  if (!used || used >= size) return {};
  result.resize(used);
  return result;
}

bool ParsePort(const std::wstring& text, uint16_t& port) {
  if (text.empty() || text.size() > 5 ||
      !std::all_of(text.begin(), text.end(),
                   [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
    return false;
  unsigned long number = std::wcstoul(text.c_str(), nullptr, 10);
  if (!number || number > 65535) return false;
  port = static_cast<uint16_t>(number);
  return true;
}

std::wstring Quote(const std::wstring& value) {
  std::wstring result = L"\"";
  size_t slashes = 0;
  for (wchar_t c : value) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    result += c;
  }
  result.append(2 * slashes, L'\\');
  return result + L'"';
}

std::wstring Trim(std::wstring text) {
  const auto is_space = [](wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n';
  };
  while (!text.empty() && is_space(text.front())) text.erase(text.begin());
  while (!text.empty() && is_space(text.back())) text.pop_back();
  return text;
}

bool ValidateIpv4(const std::wstring& raw, bool allow_any, std::string& out) {
  const auto trimmed = Trim(raw);
  if (trimmed.empty()) return false;
  std::string ip = Utf8(trimmed);
  if (ip == "localhost") ip = "127.0.0.1";
  in_addr addr{};
  if (inet_pton(AF_INET, ip.c_str(), &addr) != 1) return false;
  if (!allow_any && addr.s_addr == INADDR_ANY) return false;
  out = std::move(ip);
  return true;
}

std::string DetectLocalLanIp() {
  ULONG size = 16384;
  std::vector<uint8_t> buffer(size);
  auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
  ULONG ret = GetAdaptersAddresses(
      AF_INET,
      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
      nullptr, adapters, &size);
  if (ret == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    ret = GetAdaptersAddresses(
        AF_INET,
        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
        nullptr, adapters, &size);
  }
  if (ret != NO_ERROR) return {};
  std::string fallback;
  for (auto* a = adapters; a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp ||
        a->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
        a->IfType == IF_TYPE_TUNNEL)
      continue;
    for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
      if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET)
        continue;
      auto* sin = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr);
      const uint32_t host = ntohl(sin->sin_addr.s_addr);
      const uint8_t b0 = static_cast<uint8_t>(host >> 24);
      const uint8_t b1 = static_cast<uint8_t>((host >> 16) & 0xFF);
      if (b0 == 127 || (b0 == 169 && b1 == 254)) continue;
      char text[INET_ADDRSTRLEN]{};
      if (!inet_ntop(AF_INET, &sin->sin_addr, text, sizeof(text))) continue;
      const bool lan = b0 == 192 && b1 == 168 || b0 == 10 ||
                       (b0 == 172 && b1 >= 16 && b1 <= 31);
      if (lan) return text;
      if (fallback.empty()) fallback = text;
    }
  }
  return fallback;
}

std::wstring ExeDirectory() {
  std::wstring exe(32768, L'\0');
  const DWORD used =
      GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
  if (!used || used >= exe.size()) return {};
  exe.resize(used);
  const auto slash = exe.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return {};
  return exe.substr(0, slash);
}

std::wstring SettingsIniPath() {
  const auto dir = ExeDirectory();
  return dir.empty() ? std::wstring{} : dir + L"\\owt_p2p_lab_settings.ini";
}

std::wstring ReadJsonStringField(const std::string& json,
                                 const std::string& key) {
  const std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return {};
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return {};
  pos = json.find('"', pos + 1);
  if (pos == std::string::npos) return {};
  ++pos;
  std::string out;
  while (pos < json.size() && json[pos] != '"') {
    if (json[pos] == '\\' && pos + 1 < json.size()) {
      ++pos;
      if (json[pos] == '\\' || json[pos] == '"' || json[pos] == '/')
        out.push_back(json[pos]);
      else if (json[pos] == 't')
        out.push_back('\t');
    } else {
      out.push_back(json[pos]);
    }
    ++pos;
  }
  return Wide(out);
}

void LoadLocalJsonDefaults(LaunchOptions& out) {
  namespace fs = std::filesystem;
  const auto dir = ExeDirectory();
  if (dir.empty()) return;
  const fs::path base(dir);
  for (const auto& candidate : {base / L"local.json", base.parent_path() / L"local.json"}) {
    std::error_code ec;
    if (!fs::is_regular_file(candidate, ec)) continue;
    std::ifstream file(candidate, std::ios::binary);
    if (!file) continue;
    std::string content((std::istreambuf_iterator<char>(file)),
                        std::istreambuf_iterator<char>());
    auto use_if_exists = [&](std::wstring& dst, const char* key) {
      if (!dst.empty()) return;
      auto val = ReadJsonStringField(content, key);
      if (!val.empty() && fs::exists(fs::path(val), ec)) dst = std::move(val);
    };
    use_if_exists(out.endpoint.algorithms_dir, "AlgorithmsDir");
    use_if_exists(out.endpoint.snac_dll, "SnacDll");
    use_if_exists(out.endpoint.snac_assets, "SnacAssets");
    return;
  }
}

std::wstring ReadIni(const std::wstring& path,
                     const wchar_t* key,
                     const std::wstring& fallback = {}) {
  if (path.empty()) return fallback;
  std::wstring buf(4096, L'\0');
  const DWORD n = GetPrivateProfileStringW(
      L"settings", key, fallback.c_str(), buf.data(),
      static_cast<DWORD>(buf.size()), path.c_str());
  buf.resize(n);
  return buf;
}

void WriteIni(const std::wstring& path,
              const wchar_t* key,
              const std::wstring& value) {
  if (!path.empty())
    WritePrivateProfileStringW(L"settings", key, value.c_str(), path.c_str());
}

void LoadPersistedOptions(LaunchOptions& out) {
  const auto path = SettingsIniPath();
  if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    return;
  std::string ip;
  if (ValidateIpv4(ReadIni(path, L"listen_address"), true, ip))
    out.listen_address = ip;
  uint16_t port = 0;
  if (ParsePort(Trim(ReadIni(path, L"listen_port")), port))
    out.listen_port = port;
  if (ValidateIpv4(ReadIni(path, L"peer_address"), false, ip))
    out.peer_address = ip;
  if (ParsePort(Trim(ReadIni(path, L"peer_port")), port))
    out.peer_port = port;
  const auto src = ReadIni(path, L"source");
  if (src == L"device") out.endpoint.source = lab::Source::Device;
  else if (src == L"synthetic") out.endpoint.source = lab::Source::Synthetic;
  const auto codec = ReadIni(path, L"codec");
  if (codec == L"snac") out.endpoint.codec = lab::Codec::Snac;
  else if (codec == L"encoded") out.endpoint.codec = lab::Codec::EncodedSnac;
  else if (codec == L"opus") out.endpoint.codec = lab::Codec::Opus;
  const auto aec = ReadIni(path, L"aec");
  if (aec == L"custom") out.endpoint.echo = lab::Echo::Custom;
  else if (aec == L"builtin") out.endpoint.echo = lab::Echo::Builtin;
  const auto dll = Trim(ReadIni(path, L"snac_dll"));
  const auto assets = Trim(ReadIni(path, L"snac_assets"));
  const auto algo = Trim(ReadIni(path, L"algorithms_dir"));
  if (!dll.empty()) out.endpoint.snac_dll = dll;
  if (!assets.empty()) out.endpoint.snac_assets = assets;
  if (!algo.empty()) out.endpoint.algorithms_dir = algo;
}

void SavePersistedOptions(const LaunchOptions& opt) {
  const auto path = SettingsIniPath();
  if (path.empty()) return;
  WriteIni(path, L"listen_address", Wide(opt.listen_address));
  WriteIni(path, L"listen_port", std::to_wstring(opt.listen_port));
  WriteIni(path, L"peer_address", Wide(opt.peer_address));
  WriteIni(path, L"peer_port", std::to_wstring(opt.peer_port));
  WriteIni(path, L"source",
           opt.endpoint.source == lab::Source::Device ? L"device" : L"synthetic");
  WriteIni(path, L"codec",
           opt.endpoint.codec == lab::Codec::Snac        ? L"snac"
           : opt.endpoint.codec == lab::Codec::EncodedSnac ? L"encoded"
                                                           : L"opus");
  WriteIni(path, L"aec",
           opt.endpoint.echo == lab::Echo::Custom ? L"custom" : L"builtin");
  WriteIni(path, L"snac_dll", opt.endpoint.snac_dll);
  WriteIni(path, L"snac_assets", opt.endpoint.snac_assets);
  WriteIni(path, L"algorithms_dir", opt.endpoint.algorithms_dir);
}

std::wstring PickDllFile(HWND owner) {
  std::array<wchar_t, 32768> file{};
  OPENFILENAMEW dialog{sizeof(dialog)};
  dialog.hwndOwner = owner;
  dialog.lpstrFilter = L"SNAC 运行库 (*.dll)\0*.dll\0\0";
  dialog.lpstrTitle = L"选择 SNAC 运行库 DLL";
  dialog.lpstrFile = file.data();
  dialog.nMaxFile = static_cast<DWORD>(file.size());
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
  return GetOpenFileNameW(&dialog) ? std::wstring(file.data()) : std::wstring{};
}

bool SameFactory(const lab::Options& a, const lab::Options& b) {
  return a.codec == b.codec && a.source == b.source && a.echo == b.echo &&
         (a.source != lab::Source::Synthetic || a.role == b.role) &&
         a.snac_dll == b.snac_dll && a.snac_assets == b.snac_assets;
}

std::wstring Folder(HWND owner, const wchar_t* title) {
  IFileOpenDialog* dialog = nullptr;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
    return {};
  DWORD flags = 0;
  dialog->GetOptions(&flags);
  dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                     FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
  dialog->SetTitle(title);
  std::wstring path;
  IShellItem* item = nullptr;
  if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
    PWSTR chosen = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &chosen))) {
      path.assign(chosen);
      CoTaskMemFree(chosen);
    }
    item->Release();
  }
  dialog->Release();
  return path;
}

const wchar_t* CodecName(lab::Codec c) {
  if (c == lab::Codec::Snac) return L"SNAC";
  if (c == lab::Codec::EncodedSnac) return L"预编码 SNAC";
  return L"Opus";
}
std::wstring Db(double rms) {
  if (rms <= 0.01) return L"−∞ dBFS";
  wchar_t result[40]{};
  swprintf_s(result, L"%.1f dBFS", 20.0 * std::log10(rms / 32768.0));
  return result;
}

struct Feature {
  H hook;
  const wchar_t* label;
  const wchar_t* description;
};
const std::array<std::vector<Feature>, 4> kGroups{
    {{{H::TrackPre, L"单轨采集前 · 衰减",
       L"选中音轨进入独立 APM，其他音源继续使用共享 APM。"},
      {H::TrackSend, L"单轨编码前 · 衰减",
       L"接收方听到该轨的音量变化，参考接收方 dBFS。"},
      {H::VideoSend, L"本地视频 · 灰度", L"本地预览与对端画面一起变灰。"},
      {H::AlgorithmAudio, L"语音降噪 · NS Default 3",
       L"AlgorithmsUI 16 kHz 单声道降噪，处理后的语音发往对端。"},
      {H::AlgorithmVideo, L"相机区域分割着色",
       L"CameraAlgorithms 对发送画面进行区域分割着色。"}},
     {{H::TrackReceive, L"远端解码后 · 衰减",
       L"修改远端音轨 PCM，本端听到音量变化。"},
      {H::VideoReceive, L"远端视频 · 灰度", L"仅修改此端解码后显示的画面。"},
      {H::AudioEncodedReceive, L"观察编码音频",
       L"统计到达的编码音频负载，播放继续进行。"}},
     {{H::SharedPre, L"共享采集 · APM 前",
       L"对共享采集路径的 PCM 应用固定增益。"},
      {H::SharedPost, L"共享采集 · APM 后",
       L"对经过共享 APM 的发送 PCM 应用固定增益。"},
      {H::Mix, L"最终播放混音", L"改变送到本机播放设备和 AEC 参考的混音。"}},
     {{H::VideoEncodedSend, L"发送端 · 编码帧观察",
       L"统计编码后、RTP 分包前的视频帧。"},
      {H::VideoEncodedReceive, L"接收端 · 编码帧观察",
       L"统计组包后、解码前的视频帧。"},
      {H::VideoDrop, L"发送端 · 受控丢帧",
       L"在发送端有控制地丢弃编码帧，用远端画面对照。"},
      {H::VideoDropReceive, L"接收端 · 受控丢帧",
       L"在本端解码前丢弃编码帧，用本端画面对照。"},
      {H::VideoMarker, L"VP8 载荷改写／还原",
       L"VP8 双端配对实验，收端准备后才发送标记。"}}}};
const wchar_t* const kHints[] = {
    L"发送效果可在对端对照；灰度也出现在本地预览。",
    L"这组处理作用在本机接收到的媒体上。",
    L"设备共享处理与逐轨独立 APM 走不同的采集路径。",
    L"视频负载处理位于编码和 RTP 传输之间。"};

RECT ToRect(const ui::UiRect& rect) {
  return {rect.left, rect.top, rect.right, rect.bottom};
}
void Fill(HDC dc, const RECT& rect, COLORREF color) {
  HBRUSH brush = CreateSolidBrush(color);
  FillRect(dc, &rect, brush);
  DeleteObject(brush);
}

class VideoPreview final : public ui::Control {
 public:
  void Show(std::shared_ptr<const lab::Picture> picture) {
    if (frame_ == picture) return;
    frame_ = std::move(picture);
    Invalidate();
  }
  void Paint(ui::IRenderContext* render, const ui::UiRect& dirty) override {
    ui::Control::Paint(render, dirty);
    const RECT r = ToRect(GetPos());
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 1 || h < 1) return;
    const auto dc = render->GetDC();
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    Fill(dc, r, RGB(16, 21, 28));
    if (frame_ && frame_->width > 0 && frame_->height > 0 &&
        frame_->bgra.size() / 4 >=
            static_cast<size_t>(frame_->width) * frame_->height) {
      const double scale =
          std::min(double(w) / frame_->width, double(h) / frame_->height);
      const int dw = std::max(1, static_cast<int>(scale * frame_->width)),
                dh = std::max(1, static_cast<int>(scale * frame_->height));
      BITMAPINFO bitmap{};
      bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bitmap.bmiHeader.biWidth = frame_->width;
      bitmap.bmiHeader.biHeight = -frame_->height;
      bitmap.bmiHeader.biPlanes = 1;
      bitmap.bmiHeader.biBitCount = 32;
      bitmap.bmiHeader.biCompression = BI_RGB;
      SetStretchBltMode(dc, COLORONCOLOR);
      StretchDIBits(dc, r.left + (w - dw) / 2, r.top + (h - dh) / 2, dw, dh, 0,
                    0, frame_->width, frame_->height, frame_->bgra.data(),
                    &bitmap, DIB_RGB_COLORS, SRCCOPY);
    } else {
      const bool local = GetName() == L"local_preview";
      const COLORREF line = local ? RGB(68, 69, 99) : RGB(49, 86, 79);
      const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
      HPEN pen = CreatePen(PS_SOLID, 1, line);
      HGDIOBJ old = SelectObject(dc, pen);
      SelectObject(dc, GetStockObject(NULL_BRUSH));
      for (int dx : {-1, 1})
        for (int dy : {-1, 1}) {
          const int x = cx + dx * 36, y = cy + dy * 23;
          MoveToEx(dc, x - dx * 8, y, nullptr);
          LineTo(dc, x, y);
          LineTo(dc, x, y - dy * 8);
        }
      RoundRect(dc, cx - 14, cy - 9, cx + 9, cy + 9, 5, 5);
      MoveToEx(dc, cx + 9, cy - 3, nullptr);
      LineTo(dc, cx + 17, cy - 7);
      LineTo(dc, cx + 17, cy + 7);
      LineTo(dc, cx + 9, cy + 3);
      SelectObject(dc, old);
      DeleteObject(pen);
    }
    RestoreDC(dc, saved);
  }

 private:
  std::shared_ptr<const lab::Picture> frame_;
};

class LevelMeter final : public ui::Control {
 public:
  void SetLevel(double rms) {
    const int value =
        rms > 0.01 ? static_cast<int>(
                         std::clamp((20 * std::log10(rms / 32768.0) + 60) / 60,
                                    0.0, 1.0) *
                         100)
                   : 0;
    if (value != value_) {
      value_ = value;
      Invalidate();
    }
  }
  void Paint(ui::IRenderContext* render, const ui::UiRect& dirty) override {
    ui::Control::Paint(render, dirty);
    RECT r = ToRect(GetPos());
    Fill(render->GetDC(), r, RGB(47, 57, 68));
    r.right = r.left + (r.right - r.left) * value_ / 100;
    if (r.right > r.left) Fill(render->GetDC(), r, RGB(110, 211, 180));
  }

 private:
  int value_ = 0;
};

void PutClipboard(HWND owner, const std::wstring& text) {
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL object = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (!object) return;
  auto* dst = GlobalLock(object);
  if (!dst) {
    GlobalFree(object);
    return;
  }
  memcpy(dst, text.c_str(), bytes);
  GlobalUnlock(object);
  if (!OpenClipboard(owner)) {
    GlobalFree(object);
    return;
  }
  EmptyClipboard();
  if (!SetClipboardData(CF_UNICODETEXT, object)) GlobalFree(object);
  CloseClipboard();
}
class SettingsWindow final : public ui::WindowImplBase {
 public:
  SettingsWindow(LaunchOptions initial,
                 bool running,
                 std::function<void(const LaunchOptions&)> on_save)
      : draft_(std::move(initial)),
        running_(running),
        on_save_(std::move(on_save)),
        lan_ip_(DetectLocalLanIp()) {}
  std::wstring GetSkinFolder() override { return L"owt_p2p_lab"; }
  std::wstring GetSkinFile() override { return L"settings.xml"; }
  std::wstring GetWindowClassName() const override {
    return L"OwtP2pLabSettings";
  }
  void InitWindow() override {
    LoadDraftToUi();
    BindEvents();
    UpdateMode();
  }
  LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override {
    if (message == WM_KEYDOWN && w == VK_ESCAPE) {
      Close();
      return 0;
    }
    return WindowImplBase::HandleMessage(message, w, l);
  }

 private:
  template <typename T>
  T* Get(const std::wstring& name) {
    return static_cast<T*>(FindControl(name));
  }
  void LoadDraftToUi() {
    Get<ui::RichEdit>(L"s_listen_addr")->SetText(Wide(draft_.listen_address));
    Get<ui::RichEdit>(L"s_listen_port")
        ->SetText(std::to_wstring(draft_.listen_port));
    Get<ui::RichEdit>(L"s_peer_addr")->SetText(Wide(draft_.peer_address));
    Get<ui::RichEdit>(L"s_peer_port")
        ->SetText(std::to_wstring(draft_.peer_port));
    Get<ui::RichEdit>(L"s_snac_dll")->SetText(draft_.endpoint.snac_dll);
    Get<ui::RichEdit>(L"s_snac_assets")->SetText(draft_.endpoint.snac_assets);
    Get<ui::RichEdit>(L"s_algorithms_dir")
        ->SetText(draft_.endpoint.algorithms_dir);
    UpdateToggleLabels();
    auto* lan = Get<ui::Button>(L"s_fill_lan");
    if (lan_ip_.empty()) {
      lan->SetText(L"未检测到局域网 IP");
      lan->SetEnabled(false);
    } else {
      lan->SetText(L"本机局域网 " + Wide(lan_ip_));
    }
  }
  void UpdateToggleLabels() {
    const auto& o = draft_.endpoint;
    Get<ui::Button>(L"s_source")
        ->SetText(o.source == lab::Source::Synthetic ? L"合成音视频  ↻"
                                                     : L"麦克风／相机  ↻");
    Get<ui::Button>(L"s_codec")
        ->SetText(std::wstring(CodecName(o.codec)) + L"  ↻");
    Get<ui::Button>(L"s_aec")
        ->SetText(o.echo == lab::Echo::Builtin ? L"WebRTC AEC  ↻"
                                               : L"自定义 AEC  ↻");
  }
  void UpdateMode() {
    const bool editable = !running_;
    for (const auto* id :
         {L"s_listen_addr", L"s_listen_port", L"s_peer_addr", L"s_peer_port",
          L"s_fill_loopback", L"s_fill_any", L"s_source", L"s_codec", L"s_aec",
          L"s_snac_dll", L"s_snac_assets", L"s_algorithms_dir",
          L"s_pick_snac_dll", L"s_pick_snac_assets", L"s_pick_algorithms",
          L"s_reset", L"s_save"}) {
      Get<ui::Control>(id)->SetEnabled(editable);
    }
    if (!lan_ip_.empty())
      Get<ui::Control>(L"s_fill_lan")->SetEnabled(editable);
    auto* status = Get<ui::Label>(L"s_status");
    if (running_) {
      status->SetStateTextColor(ui::kControlStateNormal, L"#9EC5E8");
      status->SetText(L"通话进行中，当前仅可查看；断开连接后可修改并保存设置。");
    } else {
      status->SetStateTextColor(ui::kControlStateNormal, L"#F2A6A6");
      status->SetText(L"");
    }
  }
  void SetError(const std::wstring& message) {
    auto* status = Get<ui::Label>(L"s_status");
    status->SetStateTextColor(ui::kControlStateNormal, L"#F2A6A6");
    status->SetText(message);
  }
  void BindEvents() {
    auto click = [this](const std::wstring& id, auto fn) {
      Get<ui::Button>(id)->AttachClick([fn](ui::EventArgs*) {
        fn();
        return true;
      });
    };
    click(L"s_fill_loopback", [this] {
      Get<ui::RichEdit>(L"s_listen_addr")->SetText(L"127.0.0.1");
      SetError(L"");
    });
    click(L"s_fill_any", [this] {
      Get<ui::RichEdit>(L"s_listen_addr")->SetText(L"0.0.0.0");
      SetError(L"");
    });
    click(L"s_fill_lan", [this] {
      if (!lan_ip_.empty()) {
        Get<ui::RichEdit>(L"s_listen_addr")->SetText(Wide(lan_ip_));
        SetError(L"");
      }
    });
    click(L"s_source", [this] {
      auto& s = draft_.endpoint.source;
      s = s == lab::Source::Synthetic ? lab::Source::Device
                                      : lab::Source::Synthetic;
      UpdateToggleLabels();
    });
    click(L"s_codec", [this] {
      auto& c = draft_.endpoint.codec;
      c = c == lab::Codec::Opus   ? lab::Codec::Snac
          : c == lab::Codec::Snac ? lab::Codec::EncodedSnac
                                  : lab::Codec::Opus;
      UpdateToggleLabels();
    });
    click(L"s_aec", [this] {
      auto& e = draft_.endpoint.echo;
      e = e == lab::Echo::Builtin ? lab::Echo::Custom : lab::Echo::Builtin;
      UpdateToggleLabels();
    });
    click(L"s_pick_snac_dll", [this] {
      auto path = PickDllFile(GetHWND());
      if (!path.empty()) Get<ui::RichEdit>(L"s_snac_dll")->SetText(path);
    });
    click(L"s_pick_snac_assets", [this] {
      auto path = Folder(GetHWND(), L"选择 SNAC 模型资源目录");
      if (!path.empty()) Get<ui::RichEdit>(L"s_snac_assets")->SetText(path);
    });
    click(L"s_pick_algorithms", [this] {
      auto path = Folder(GetHWND(), L"选择 AlgorithmsUI 的 app 目录");
      if (!path.empty()) Get<ui::RichEdit>(L"s_algorithms_dir")->SetText(path);
    });
    click(L"s_reset", [this] {
      draft_.listen_address = "127.0.0.1";
      draft_.listen_port = 27654;
      draft_.peer_address = "127.0.0.1";
      draft_.peer_port = 27654;
      draft_.endpoint.source = lab::Source::Synthetic;
      draft_.endpoint.codec = lab::Codec::Opus;
      draft_.endpoint.echo = lab::Echo::Builtin;
      LoadDraftToUi();
      SetError(L"");
    });
    click(L"s_cancel", [this] { Close(); });
    click(L"s_save", [this] { Save(); });
    for (const auto* id :
         {L"s_listen_addr", L"s_listen_port", L"s_peer_addr", L"s_peer_port"}) {
      Get<ui::RichEdit>(id)->AttachReturn([this](ui::EventArgs*) {
        if (!running_) Save();
        return true;
      });
    }
  }
  void Save() {
    if (running_) return;
    std::string listen_ip, peer_ip;
    uint16_t listen_port = 0, peer_port = 0;
    if (!ValidateIpv4(Get<ui::RichEdit>(L"s_listen_addr")->GetText(), true,
                      listen_ip)) {
      SetError(L"本端监听 IP 无效，请输入 IPv4 地址（如 127.0.0.1 或 0.0.0.0）。");
      return;
    }
    if (!ParsePort(Trim(Get<ui::RichEdit>(L"s_listen_port")->GetText()),
                   listen_port)) {
      SetError(L"本端监听端口无效，请输入 1 至 65535 之间的数字。");
      return;
    }
    if (!ValidateIpv4(Get<ui::RichEdit>(L"s_peer_addr")->GetText(), false,
                      peer_ip)) {
      SetError(L"对端连接 IP 无效，请输入对方的 IPv4 地址（不可为 0.0.0.0）。");
      return;
    }
    if (!ParsePort(Trim(Get<ui::RichEdit>(L"s_peer_port")->GetText()),
                   peer_port)) {
      SetError(L"对端连接端口无效，请输入 1 至 65535 之间的数字。");
      return;
    }
    draft_.listen_address = std::move(listen_ip);
    draft_.listen_port = listen_port;
    draft_.peer_address = std::move(peer_ip);
    draft_.peer_port = peer_port;
    draft_.endpoint.snac_dll = Trim(Get<ui::RichEdit>(L"s_snac_dll")->GetText());
    draft_.endpoint.snac_assets =
        Trim(Get<ui::RichEdit>(L"s_snac_assets")->GetText());
    draft_.endpoint.algorithms_dir =
        Trim(Get<ui::RichEdit>(L"s_algorithms_dir")->GetText());
    if (on_save_) on_save_(draft_);
    Close();
  }

  LaunchOptions draft_;
  bool running_ = false;
  std::function<void(const LaunchOptions&)> on_save_;
  std::string lan_ip_;
};
}  // namespace

bool ParseOptions(LaunchOptions& out, std::wstring& error) {
  LoadLocalJsonDefaults(out);
  LoadPersistedOptions(out);
  auto& o = out.endpoint;
  if (auto v = Env(L"OWT_LAB_SNAC_DLL"); !v.empty()) o.snac_dll = std::move(v);
  if (auto v = Env(L"OWT_LAB_SNAC_ASSETS"); !v.empty())
    o.snac_assets = std::move(v);
  if (auto v = Env(L"OWT_LAB_ALGORITHMS_DIR"); !v.empty())
    o.algorithms_dir = std::move(v);
  int argc = 0;
  auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) {
    error = L"无法读取启动参数。";
    return false;
  }
  for (int i = 1; i < argc && error.empty(); ++i) {
    std::wstring key = argv[i];
    if (key == L"--listen" || key == L"--connect") {
      o.role = key == L"--listen" ? lab::Role::Listen : lab::Role::Connect;
      out.start = true;
      continue;
    }
    if (i + 1 >= argc) {
      error = L"参数缺少值：" + key;
      break;
    }
    std::wstring val = argv[++i];
    if (key == L"--address") {
      o.address = Utf8(val);
      out.listen_address = o.address;
      if (o.address != "0.0.0.0") out.peer_address = o.address;
    } else if (key == L"--port" && ParsePort(val, o.port)) {
      out.listen_port = out.peer_port = o.port;
    } else if (key == L"--listen-address") {
      out.listen_address = Utf8(val);
    } else if (key == L"--listen-port" && ParsePort(val, out.listen_port)) {
    } else if (key == L"--peer-address") {
      out.peer_address = Utf8(val);
    } else if (key == L"--peer-port" && ParsePort(val, out.peer_port)) {
    } else if (key == L"--source" && (val == L"synthetic" || val == L"device"))
      o.source =
          val == L"device" ? lab::Source::Device : lab::Source::Synthetic;
    else if (key == L"--codec" &&
             (val == L"opus" || val == L"snac" || val == L"encoded"))
      o.codec = val == L"opus"   ? lab::Codec::Opus
                : val == L"snac" ? lab::Codec::Snac
                                 : lab::Codec::EncodedSnac;
    else if (key == L"--aec" && (val == L"builtin" || val == L"custom"))
      o.echo = val == L"custom" ? lab::Echo::Custom : lab::Echo::Builtin;
    else if (key == L"--snac-dll")
      o.snac_dll = val;
    else if (key == L"--snac-assets")
      o.snac_assets = val;
    else if (key == L"--algorithms-dir")
      o.algorithms_dir = val;
    else
      error = L"未知参数或无效值：" + key + L" " + val;
  }
  LocalFree(argv);
  o.address = o.role == lab::Role::Listen ? out.listen_address : out.peer_address;
  o.port = o.role == lab::Role::Listen ? out.listen_port : out.peer_port;
  return error.empty();
}

LabWindow::LabWindow(LaunchOptions options) : launch_(std::move(options)) {}
ui::Control* LabWindow::CreateControl(const std::wstring& type) {
  if (type == L"VideoPreview") return new VideoPreview;
  if (type == L"LevelMeter") return new LevelMeter;
  return nullptr;
}

void LabWindow::InitWindow() {
  SyncAddressFields();
  BindButtons();
  UpdateConfig();
  Refresh();
  SetTimer(GetHWND(), kRefresh, 80, nullptr);
  if (launch_.start) ::PostMessageW(GetHWND(), kStart, 0, 0);
}

void LabWindow::SyncAddressFields() {
  Get<ui::RichEdit>(L"listen_address")->SetText(Wide(launch_.listen_address));
  Get<ui::RichEdit>(L"listen_port")
      ->SetText(std::to_wstring(launch_.listen_port));
  Get<ui::RichEdit>(L"peer_address")->SetText(Wide(launch_.peer_address));
  Get<ui::RichEdit>(L"peer_port")->SetText(std::to_wstring(launch_.peer_port));
}

void LabWindow::ReadAddressFields() {
  std::string ip;
  uint16_t port = 0;
  if (ValidateIpv4(Get<ui::RichEdit>(L"listen_address")->GetText(), true, ip))
    launch_.listen_address = ip;
  if (ParsePort(Trim(Get<ui::RichEdit>(L"listen_port")->GetText()), port))
    launch_.listen_port = port;
  if (ValidateIpv4(Get<ui::RichEdit>(L"peer_address")->GetText(), false, ip))
    launch_.peer_address = ip;
  if (ParsePort(Trim(Get<ui::RichEdit>(L"peer_port")->GetText()), port))
    launch_.peer_port = port;
}

void LabWindow::OpenSettings() {
  const auto state = session_.Read();
  if (!state.running) ReadAddressFields();
  auto* dialog = new SettingsWindow(
      launch_, state.running, [this](const LaunchOptions& updated) {
        launch_.listen_address = updated.listen_address;
        launch_.listen_port = updated.listen_port;
        launch_.peer_address = updated.peer_address;
        launch_.peer_port = updated.peer_port;
        launch_.endpoint.source = updated.endpoint.source;
        launch_.endpoint.codec = updated.endpoint.codec;
        launch_.endpoint.echo = updated.endpoint.echo;
        launch_.endpoint.snac_dll = updated.endpoint.snac_dll;
        launch_.endpoint.snac_assets = updated.endpoint.snac_assets;
        launch_.endpoint.algorithms_dir = updated.endpoint.algorithms_dir;
        SavePersistedOptions(launch_);
        SyncAddressFields();
        UpdateConfig();
        Note(L"已保存设置：监听 " + Wide(launch_.listen_address) + L":" +
             std::to_wstring(launch_.listen_port) + L"，对端 " +
             Wide(launch_.peer_address) + L":" +
             std::to_wstring(launch_.peer_port));
        Refresh();
      });
  dialog->Create(GetHWND(), L"连接与启动参数设置", WS_POPUP | WS_CLIPCHILDREN,
                 0);
  dialog->CenterWindow();
  dialog->ShowModalFake(GetHWND());
}

void LabWindow::BindButtons() {
  auto bind = [this](const std::wstring& id, auto action) {
    Get<ui::Button>(id)->AttachClick([action](ui::EventArgs*) {
      action();
      return true;
    });
  };
  bind(L"settingsbtn", [this] { OpenSettings(); });
  bind(L"listen", [this] { Start(lab::Role::Listen); });
  bind(L"connect", [this] { Start(lab::Role::Connect); });
  bind(L"stop", [this] { Stop(); });
  bind(L"source", [this] {
    auto& o = launch_.endpoint;
    o.source = o.source == lab::Source::Synthetic ? lab::Source::Device
                                                  : lab::Source::Synthetic;
    UpdateConfig();
  });
  bind(L"codec", [this] {
    auto& c = launch_.endpoint.codec;
    c = c == lab::Codec::Opus   ? lab::Codec::Snac
        : c == lab::Codec::Snac ? lab::Codec::EncodedSnac
                                : lab::Codec::Opus;
    UpdateConfig();
  });
  bind(L"aec", [this] {
    auto& e = launch_.endpoint.echo;
    e = e == lab::Echo::Builtin ? lab::Echo::Custom : lab::Echo::Builtin;
    UpdateConfig();
  });
  bind(L"snac_files", [this] { PickSnac(); });
  bind(L"algorithms", [this] { PickAlgorithms(); });
  bind(L"copy_log", [this] { PutClipboard(GetHWND(), previous_log_); });
  for (size_t i = 0; i < kGroups.size(); ++i)
    bind(L"tab" + std::to_wstring(i), [this, i] {
      group_ = i;
      detail_.clear();
      Refresh();
    });
  for (size_t i = 0; i < 5; ++i)
    bind(L"row" + std::to_wstring(i) + L"_button", [this, i] { ApplyRow(i); });
}

void LabWindow::PickSnac() {
  auto dll = PickDllFile(GetHWND());
  if (dll.empty()) return;
  auto models = Folder(GetHWND(), L"选择 SNAC 模型资源目录");
  if (models.empty()) return;
  launch_.endpoint.snac_dll = std::move(dll);
  launch_.endpoint.snac_assets = std::move(models);
  SavePersistedOptions(launch_);
  UpdateConfig();
  Note(L"已选择 SNAC 运行库和模型目录。");
}
void LabWindow::PickAlgorithms() {
  auto path = Folder(GetHWND(), L"选择 AlgorithmsUI 的 app 目录");
  if (path.empty()) return;
  launch_.endpoint.algorithms_dir = std::move(path);
  SavePersistedOptions(launch_);
  UpdateConfig();
  Note(L"算法目录：" + launch_.endpoint.algorithms_dir);
}

void LabWindow::UpdateConfig() {
  const auto& o = launch_.endpoint;
  Get<ui::Button>(L"source")->SetText(o.source == lab::Source::Synthetic
                                          ? L"合成音视频  ↻"
                                          : L"麦克风／相机  ↻");
  Get<ui::Button>(L"codec")->SetText(std::wstring(CodecName(o.codec)) + L"  ↻");
  Get<ui::Button>(L"aec")->SetText(
      o.echo == lab::Echo::Builtin ? L"WebRTC AEC  ↻" : L"自定义 AEC  ↻");
  Get<ui::Button>(L"source")->SetToolTipText(
      L"切换合成输入或系统麦克风／摄像头。");
  Get<ui::Button>(L"codec")->SetToolTipText(
      L"切换 Opus、SNAC 或预编码 SNAC，两端配置需相容。");
  Get<ui::Button>(L"aec")->SetToolTipText(
      L"切换 WebRTC 或自定义 AEC；此选项在创建工厂时应用。");
  Get<ui::Button>(L"snac_files")
      ->SetToolTipText(o.snac_dll.empty() ? L"选择 SNAC DLL 和模型目录"
                                          : o.snac_dll + L"\n" + o.snac_assets);
  Get<ui::Button>(L"algorithms")
      ->SetToolTipText(o.algorithms_dir.empty()
                           ? L"选择 AlgorithmsUI 的 app 目录"
                           : o.algorithms_dir);
}

void LabWindow::Start(lab::Role role) {
  auto& o = launch_.endpoint;
  o.role = role;
  if (role == lab::Role::Listen) {
    if (!ValidateIpv4(Get<ui::RichEdit>(L"listen_address")->GetText(), true,
                      launch_.listen_address) ||
        !ParsePort(Trim(Get<ui::RichEdit>(L"listen_port")->GetText()),
                   launch_.listen_port)) {
      Note(L"请输入有效的本端监听 IPv4 地址（如 127.0.0.1 或 0.0.0.0）与端口（1–65535）。");
      return;
    }
    o.address = launch_.listen_address;
    o.port = launch_.listen_port;
  } else {
    if (!ValidateIpv4(Get<ui::RichEdit>(L"peer_address")->GetText(), false,
                      launch_.peer_address) ||
        !ParsePort(Trim(Get<ui::RichEdit>(L"peer_port")->GetText()),
                   launch_.peer_port)) {
      Note(L"请输入有效的对端 IPv4 地址（不可为 0.0.0.0）与端口（1–65535）。");
      return;
    }
    o.address = launch_.peer_address;
    o.port = launch_.peer_port;
  }
  if (factory_options_ && !SameFactory(*factory_options_, o)) {
    ::PostMessageW(GetHWND(), kRestart, 0, 0);
    return;
  }
  std::string error;
  if (!session_.Start(o, error)) {
    if (!factory_options_ && session_.Read().factory_configured)
      factory_options_ = o;
    Note(L"启动失败：" + Wide(error));
  } else {
    factory_options_ = o;
    ::SetWindowTextW(GetHWND(), role == lab::Role::Listen
                                    ? L"OWT P2P · 端点 A（监听）"
                                    : L"OWT P2P · 端点 B（连接）");
    Note((role == lab::Role::Listen ? L"监听 " : std::wstring(L"连接 ")) +
         Wide(o.address) + L":" + std::to_wstring(o.port));
  }
  Refresh();
}

void LabWindow::Stop() {
  session_.Stop();
  detail_.clear();
  Refresh();
}

bool LabWindow::Relaunch() {
  const auto& o = launch_.endpoint;
  std::wstring exe(32768, L'\0');
  const DWORD used =
      GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
  if (!used || used >= exe.size()) return false;
  exe.resize(used);
  std::wstring cmd =
      Quote(exe) + (o.role == lab::Role::Listen ? L" --listen" : L" --connect");
  cmd += L" --listen-address " + Quote(Wide(launch_.listen_address)) +
         L" --listen-port " + std::to_wstring(launch_.listen_port) +
         L" --peer-address " + Quote(Wide(launch_.peer_address)) +
         L" --peer-port " + std::to_wstring(launch_.peer_port);
  cmd += o.source == lab::Source::Device ? L" --source device"
                                         : L" --source synthetic";
  cmd += o.echo == lab::Echo::Custom ? L" --aec custom" : L" --aec builtin";
  cmd += o.codec == lab::Codec::Opus   ? L" --codec opus"
         : o.codec == lab::Codec::Snac ? L" --codec snac"
                                       : L" --codec encoded";
  cmd += L" --snac-dll " + Quote(o.snac_dll) + L" --snac-assets " +
         Quote(o.snac_assets) + L" --algorithms-dir " + Quote(o.algorithms_dir);
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0,
                      nullptr, nullptr, &si, &pi))
    return false;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  Close();
  return true;
}

void LabWindow::Note(const std::wstring& text) {
  SYSTEMTIME t{};
  GetLocalTime(&t);
  wchar_t stamp[20]{};
  swprintf_s(stamp, L"%02u:%02u:%02u  ", t.wHour, t.wMinute, t.wSecond);
  notes_.push_back(stamp + text);
  if (notes_.size() > 12) notes_.erase(notes_.begin());
  detail_ = text;
}

void LabWindow::ApplyRow(size_t index) {
  if (index >= kGroups[group_].size()) return;
  const auto& row = kGroups[group_][index];
  auto snapshot = session_.Read();
  const auto& current = snapshot.hooks[static_cast<size_t>(row.hook)];
  std::string error;
  if (!session_.SetHook(row.hook, !current.requested, error))
    Note(Wide(error));
  else {
    detail_ = row.description;
  }
  Refresh();
}

void LabWindow::UpdateRows(const lab::Snapshot& s) {
  Get<ui::Label>(L"group_hint")->SetText(kHints[group_]);
  for (size_t i = 0; i < kGroups.size(); ++i) {
    auto* tab = Get<ui::Button>(L"tab" + std::to_wstring(i));
    tab->SetStateColor(ui::kControlStateNormal,
                       i == group_ ? L"#425568" : L"#282F3B");
    tab->SetStateTextColor(ui::kControlStateNormal,
                           i == group_ ? L"#EBF7FF" : L"#B8C4D3");
  }
  const auto& features = kGroups[group_];
  for (size_t i = 0; i < 5; ++i) {
    const auto id = L"row" + std::to_wstring(i);
    auto* row = Get<ui::Box>(id);
    if (row->IsVisible() != (i < features.size()))
      row->SetVisible(i < features.size());
    if (i >= features.size()) continue;
    const auto& f = features[i];
    const auto& h = s.hooks[static_cast<size_t>(f.hook)];
    Get<ui::Label>(id + L"_name")->SetText(f.label);
    auto* toggle = Get<ui::Button>(id + L"_button");
    toggle->SetText(h.requested ? (h.bound ? L"已启用" : L"等待绑定")
                                : L"关闭");
    toggle->SetStateColor(ui::kControlStateNormal,
                          h.requested ? L"#326055" : L"#313B49");
    toggle->SetStateTextColor(ui::kControlStateNormal,
                              h.requested ? L"#BDF4DC" : L"#D8E1EF");
    const bool track_pre = f.hook == H::TrackPre;
    const bool preencoded =
        launch_.endpoint.codec == lab::Codec::EncodedSnac &&
        (track_pre || f.hook == H::TrackSend || f.hook == H::AlgorithmAudio ||
         f.hook == H::SharedPre || f.hook == H::SharedPost);
    const bool incompatible =
        track_pre && launch_.endpoint.echo == lab::Echo::Custom;
    toggle->SetEnabled(s.running && !incompatible && !preencoded);
    std::wstring metric = h.bound       ? L"已绑定"
                          : h.requested ? L"待生效"
                                        : L"旁路";
    metric += L" · " + std::to_wstring(h.hits);
    if (h.bound && h.hits &&
        (f.hook <= H::TrackReceive || f.hook == H::AlgorithmAudio)) {
      const auto compact = [](double rms) -> std::wstring {
        return rms > .01 ? std::to_wstring(
                               std::lround(20 * std::log10(rms / 32768.0)))
                         : L"−∞";
      };
      metric += L" · " + compact(h.before_rms) + L"→" + compact(h.after_rms) +
                L" dBFS";
    }
    if (incompatible) metric = L"自定义 AEC 互斥";
    if (preencoded) metric = L"预编码绕过 PCM";
    if ((f.hook == H::AlgorithmAudio || f.hook == H::AlgorithmVideo) &&
        h.hits) {
      metric += L" · " + std::to_wstring(h.last_us) + L" µs";
    }
    auto* info = Get<ui::Label>(id + L"_info");
    info->SetText(metric);
    std::wstring tip = f.description;
    if (h.hits && (h.before_rms > 0 || h.after_rms > 0))
      tip += L"\n" + Db(h.before_rms) + L" → " + Db(h.after_rms);
    row->SetToolTipText(tip);
    toggle->SetToolTipText(tip);
    info->SetToolTipText(tip);
  }
  auto footer = detail_;
  if (footer.empty() && group_ == 2 &&
      launch_.endpoint.echo == lab::Echo::Custom)
    footer = L"AEC 参考 " + std::to_wstring(s.echo_render) + L" · 采集 " +
             std::to_wstring(s.echo_capture) + L" · 延迟 " +
             std::to_wstring(s.echo_delay_ms) + L" ms";
  if (footer.empty() && group_ == 3)
    footer = L"已标记 " + std::to_wstring(s.marked_sent) + L" 帧   已还原 " +
             std::to_wstring(s.restored_received) + L" 帧   音频负载 " +
             std::to_wstring(s.encoded_audio_packets);
  Get<ui::Label>(L"effect_detail")->SetText(footer);
  Get<ui::Label>(L"effect_detail")->SetToolTipText(footer);
}

void LabWindow::RefreshLog(const lab::Snapshot& s) {
  std::wstring log;
  for (const auto& line : notes_) log += line + L"\r\n";
  for (const auto& line : s.log) log += Wide(line) + L"\r\n";
  if (log.empty()) log = L"尚无会话事件。";
  if (log == previous_log_) return;
  auto* edit = Get<ui::RichEdit>(L"logs");
  edit->SetText(log);
  edit->SetSel(-1, -1);
  edit->LineScroll(200);
  previous_log_ = std::move(log);
}

void LabWindow::Refresh() {
  auto s = session_.Read();
  if (!s.error.empty() && Wide(s.error) != last_error_) {
    last_error_ = Wide(s.error);
    Note(last_error_);
  }
  if (s.error.empty()) last_error_.clear();
  for (const auto* name :
       {L"listen_address", L"listen_port", L"peer_address", L"peer_port",
        L"listen", L"connect", L"codec", L"aec", L"source", L"snac_files",
        L"algorithms"})
    Get<ui::Control>(name)->SetEnabled(!s.running);
  Get<ui::Button>(L"stop")->SetEnabled(s.running);
  auto* badge = Get<ui::Label>(L"state");
  const bool live = s.remote_frames > 0 || s.remote_audio_blocks > 0;
  const std::wstring side =
      launch_.endpoint.role == lab::Role::Listen ? L"监听端" : L"连接端";
  badge->SetText(!s.running ? L"未连接"
                            : side + L" · " +
                                  (live          ? L"媒体已到达"
                                   : s.signaling ? L"信令已连接"
                                                 : L"等待对端"));
  badge->SetStateTextColor(ui::kControlStateNormal,
                           live && s.running ? L"#8DE2C5" : L"#B7C5D4");
  badge->SetToolTipText(Wide(s.state));
  auto picture = [&](const wchar_t* id,
                     std::shared_ptr<const lab::Picture> frame,
                     uint64_t count) {
    const std::wstring prefix(id);
    Get<VideoPreview>(prefix + L"_preview")->Show(frame);
    auto format = frame ? std::to_wstring(frame->width) + L" × " +
                              std::to_wstring(frame->height) + L"  ·  " +
                              std::to_wstring(count)
                        : std::wstring(L"等待视频帧");
    Get<ui::Label>(prefix + L"_format")->SetText(format);
  };
  picture(L"local", s.local_picture, s.local_frames);
  picture(L"remote", s.remote_picture, s.remote_frames);
  double level = 0;
  bool has_local = false;
  for (H hook : {H::TrackSend, H::AlgorithmAudio, H::TrackPre, H::SharedPost,
                 H::SharedPre}) {
    const auto& h = s.hooks[static_cast<size_t>(hook)];
    if (h.bound && h.hits) {
      level = h.after_rms;
      has_local = true;
      break;
    }
  }
  if (!has_local && s.local_audio_blocks) {
    level = s.local_rms;
    has_local = true;
  }
  Get<LevelMeter>(L"local_meter")->SetLevel(level);
  Get<LevelMeter>(L"remote_meter")->SetLevel(s.remote_rms);
  const std::wstring local_idle =
      s.running && launch_.endpoint.codec == lab::Codec::EncodedSnac
          ? L"预编码绕过"
          : L"未采样";
  Get<ui::Label>(L"local_level")->SetText(has_local ? Db(level) : local_idle);
  Get<ui::Label>(L"local_level")
      ->SetToolTipText(L"本地采集或已绑定发送 PCM 处理器的实时幅值。");
  Get<ui::Label>(L"remote_level")
      ->SetText(s.remote_audio_blocks ? Db(s.remote_rms) : L"等待音频");
  std::wstring codecs = (s.audio_codec.empty() ? std::wstring(L"音频待定")
                                               : Wide(s.audio_codec)) +
                        L"  /  " +
                        (s.video_codec.empty() ? std::wstring(L"视频待定")
                                               : Wide(s.video_codec)) +
                        L"  ·  ↑" + std::to_wstring(s.packets_sent) + L"  ↓" +
                        std::to_wstring(s.packets_received);
  Get<ui::Label>(L"codec_stats")->SetText(codecs);
  UpdateRows(s);
  RefreshLog(s);
}

LRESULT LabWindow::HandleMessage(UINT message, WPARAM w, LPARAM l) {
  if (!closing_ && message == WM_TIMER && w == kRefresh) {
    Refresh();
    return 0;
  }
  if (!closing_ && message == kStart) {
    Start(launch_.endpoint.role);
    return 0;
  }
  if (!closing_ && message == kRestart) {
    if (!Relaunch()) Note(L"无法重启端点，请关闭窗口后重新启动。");
    return 0;
  }
  return WindowImplBase::HandleMessage(message, w, l);
}
LRESULT LabWindow::OnClose(UINT message, WPARAM w, LPARAM l, BOOL& handled) {
  closing_ = true;
  KillTimer(GetHWND(), kRefresh);
  session_.Stop();
  PostQuitMessage(0);
  return WindowImplBase::OnClose(message, w, l, handled);
}
}  // namespace labui
