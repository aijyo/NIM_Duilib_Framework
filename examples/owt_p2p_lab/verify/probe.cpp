#include <algorithm>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include "../lab.h"

namespace {
std::string Quoted(const std::string& text) {
  std::ostringstream s;
  s << '"';
  for (const unsigned char c : text) {
    switch (c) {
      case '"':
        s << "\\\"";
        break;
      case '\\':
        s << "\\\\";
        break;
      case '\n':
        s << "\\n";
        break;
      case '\r':
        s << "\\r";
        break;
      case '\t':
        s << "\\t";
        break;
      default:
        if (c >= 32)
          s << static_cast<char>(c);
    }
  }
  return s.str() + '"';
}
void Hashes(std::ostream& out, const std::vector<uint64_t>& hashes) {
  out << '[';
  for (size_t i = 0; i < hashes.size(); ++i) {
    if (i)
      out << ',';
    out << hashes[i];
  }
  out << ']';
}
// mean channel range and channel means from the pixels actually rendered.
void Pixels(std::ostream& out, const std::shared_ptr<const lab::Picture>& pic) {
  double delta = 0, r = 0, g = 0, b = 0;
  size_t count = 0;
  if (pic)
    for (size_t i = 0; i + 3 < pic->bgra.size(); i += 52) {
      const auto* p = pic->bgra.data() + i;
      delta += std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]});
      b += p[0];
      g += p[1];
      r += p[2];
      ++count;
    }
  const auto n = std::max<size_t>(count, 1);
  // Top portion is a static checkerboard. The moving marker stays below it.
  double texture = 0;
  size_t pairs = 0;
  if (pic && pic->width >= 32 && pic->height >= 16) {
    for (int y = 2; y < pic->height / 5; y += 4) {
      for (int x = 2; x + 8 < pic->width; x += 16) {
        const auto* left = pic->bgra.data() + 4 * (y * pic->width + x);
        for (int ch = 0; ch < 3; ++ch)
          texture += std::abs(int(left[ch]) - int(left[8 * 4 + ch]));
        pairs += 3;
      }
    }
  }
  out << '[' << delta / n << ',' << r / n << ',' << g / n << ',' << b / n << ','
      << texture / std::max<size_t>(1, pairs) << ']';
}
std::string Read(const lab::Snapshot& s) {
  std::ostringstream o;
  o << "{\"ok\":true,\"running\":" << s.running << ",\"signal\":" << s.signaling
    << ",\"published\":" << s.published << ",\"local\":" << s.local_frames
    << ",\"video\":" << s.remote_frames
    << ",\"audio\":" << s.remote_audio_blocks << ",\"rms\":" << s.remote_rms
    << ",\"state\":" << Quoted(s.state) << ",\"error\":" << Quoted(s.error)
    << ",\"acodec\":" << Quoted(s.audio_codec)
    << ",\"vcodec\":" << Quoted(s.video_codec) << ",\"sent\":" << s.packets_sent
    << ",\"received\":" << s.packets_received
    << ",\"rtpaudio\":" << s.encoded_audio_packets
    << ",\"accepted\":" << s.provider_accepted
    << ",\"marked\":" << s.marked_sent
    << ",\"restored\":" << s.restored_received
    << ",\"decoded_marked\":" << s.marked_decoded
    << ",\"ec_render\":" << s.echo_render
    << ",\"ec_capture\":" << s.echo_capture << ",\"txhash\":";
  Hashes(o, s.provider_recent_hashes);
  o << ",\"rxhash\":";
  Hashes(o, s.received_recent_hashes);
  o << ",\"local_rgb\":";
  Pixels(o, s.local_picture);
  o << ",\"remote_rgb\":";
  Pixels(o, s.remote_picture);
  o << ",\"hooks\":[";
  for (size_t i = 0; i < s.hooks.size(); ++i) {
    if (i)
      o << ',';
    auto& h = s.hooks[i];
    o << '[' << h.requested << ',' << h.bound << ',' << h.hits << ','
      << h.before_rms << ',' << h.after_rms << ',' << h.last_us << ']';
  }
  o << "],\"log\":[";
  for (size_t i = 0; i < s.log.size(); ++i) {
    if (i)
      o << ',';
    o << Quoted(s.log[i]);
  }
  return o.str() + "]}";
}
}  // namespace
int wmain(int argc, wchar_t** argv) {
  lab::Options options;
  for (int i = 1; i < argc; ++i) {
    const std::wstring key = argv[i];
    if (i + 1 >= argc)
      return 2;
    const std::wstring value = argv[++i];
    if (key == L"--role")
      options.role = value == L"A" ? lab::Role::Listen : lab::Role::Connect;
    else if (key == L"--port")
      options.port = static_cast<uint16_t>(std::stoi(value));
    else if (key == L"--dll")
      options.snac_dll = value;
    else if (key == L"--models")
      options.snac_assets = value;
    else if (key == L"--algorithms")
      options.algorithms_dir = value;
    else if (key == L"--echo")
      options.echo =
          value == L"custom" ? lab::Echo::Custom : lab::Echo::Builtin;
    else
      return 2;
  }
  try {
    lab::Session session;
    std::string line;
    while (std::getline(std::cin, line)) {
      std::istringstream command(line);
      std::string name, arg, error;
      command >> name;
      bool ok = false;
      if (name == "read") {
        std::cout << "LAB " << Read(session.Read()) << std::endl;
        continue;
      } else if (name == "start" && command >> arg) {
        if (arg == "opus")
          options.codec = lab::Codec::Opus;
        else if (arg == "snac")
          options.codec = lab::Codec::Snac;
        else if (arg == "encoded")
          options.codec = lab::Codec::EncodedSnac;
        else
          throw std::runtime_error("Unsupported probe format");
        ok = session.Start(options, error);
      } else if (name == "set") {
        int hook = -1, enable = 0;
        if (command >> hook >> enable && hook >= 0 &&
            hook < static_cast<int>(lab::HookCount))
          ok =
              session.SetHook(static_cast<lab::Hook>(hook), enable != 0, error);
      } else if (name == "stop" || name == "quit") {
        session.Stop();
        ok = true;
      } else
        error = "Invalid probe command";
      std::cout << "LAB {\"ok\":" << (ok ? "true" : "false")
                << ",\"error\":" << Quoted(error) << "}" << std::endl;
      if (name == "quit")
        break;
    }
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
  return 0;
}
