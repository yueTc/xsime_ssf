#pragma once

#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace rimes::windows::skin {

// The Broker publishes only a fixed-size descriptor and premultiplied BGRA.
// Never send external file paths, compressed data or image decoders into TSF.
struct Insets {
  int top, bottom, left, right;
  bool Valid() const {
    for (int n : {top, bottom, left, right})
      if (n < 0 || n > 512) return false;
    return true;
  }
};
struct Panel {
  int width, height, count;
  Insets stretch, preedit, candidates;
  unsigned delays[48];  // milliseconds
  bool Valid() const {
    if (width < 16 || height < 16 || width > 2048 || height > 2048 ||
        count < 1 || count > 48 || width * height * count > 4 * 1024 * 1024 ||
        !stretch.Valid() || !preedit.Valid() || !candidates.Valid() ||
        stretch.left + stretch.right >= width || stretch.top + stretch.bottom >= height)
      return false;
    for (int i = 0; i < count; ++i)
      if (delays[i] < 40 || delays[i] > 10000) return false;
    return true;
  }
  int Area() const { return width * height; }
  int Bytes() const { return Area() * count * 4; }
};
struct Header {
  unsigned magic = 0x31535358;  // XSS1, identical layout on x86 and x64
  wchar_t name[80]{};
  COLORREF normal{}, highlighted{}, pinyin{};
  Panel panels[2]{};
  bool Valid() const {
    return magic == 0x31535358 && name[0] && !name[79] &&
        (normal | highlighted | pinyin) <= 0xffffff &&
        panels[0].Valid() && panels[1].Valid();
  }
};
static_assert(sizeof(Header) == 680);

inline bool ValidId(const std::string& id) {
  return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}
inline std::filesystem::path Directory() {
  std::wstring root(32768, L'\0');
  const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", root.data(), 32768);
  if (!n || n >= 32768) throw std::runtime_error("LOCALAPPDATA unavailable");
  root.resize(n);
  return std::filesystem::path(root) / L"RIMES" / L"candidate-skins";
}
inline std::filesystem::path Path(const std::string& id) {
  if (!ValidId(id)) throw std::runtime_error("Invalid skin id");
  return Directory() / (id + ".xss");
}
struct Loaded {
  Header header;
  std::vector<std::uint32_t> pixels;
};

inline std::optional<Loaded> Load(const std::string& id, bool vertical) noexcept {
  try {
    if (!ValidId(id)) return {};
    std::ifstream file(Path(id), std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    Loaded result;
    auto& h = result.header;
    if (!file.seekg(0).read(reinterpret_cast<char*>(&h), sizeof(h)) || !h.Valid() ||
        size != std::streampos(static_cast<std::streamoff>(sizeof(h)) +
                               h.panels[0].Bytes() + h.panels[1].Bytes())) return {};
    if (vertical) file.seekg(h.panels[0].Bytes(), std::ios::cur);
    const auto bytes = h.panels[vertical ? 1 : 0].Bytes();
    result.pixels.resize(static_cast<std::size_t>(bytes) / 4);
    if (file.read(reinterpret_cast<char*>(result.pixels.data()), bytes)) return result;
  } catch (...) {}
  return {};
}
}  // namespace rimes::windows::skin
