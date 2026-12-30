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
// Optional trailer after both pixel arrays. Early XSS1 caches have no
// trailer and continue to use the user's existing fonts and stretch rules.
enum class Mode : unsigned { stretch, tile, fixed };
struct Style {
  wchar_t chinese[LF_FACESIZE]{}, latin[LF_FACESIZE]{};
  unsigned size = 0;
  Mode x[2]{}, y[2]{};
  bool Valid() const {
    if (chinese[LF_FACESIZE - 1] || latin[LF_FACESIZE - 1] ||
        (size && (size < 10 || size > 40))) return false;
    for (int i : {0, 1})
      if (x[i] > Mode::tile || y[i] > Mode::fixed) return false;
    return true;
  }
};
static_assert(sizeof(Style) == 148);

struct Loaded {
  Header header;
  Style style;
  std::vector<std::uint32_t> pixels;
};

inline std::optional<Loaded> Load(const std::string& id, bool vertical) noexcept {
  try {
    if (!ValidId(id)) return {};
    std::ifstream file(Path(id), std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    Loaded result;
    auto& h = result.header;
    if (!file.seekg(0).read(reinterpret_cast<char*>(&h), sizeof(h)) || !h.Valid()) return {};
    const auto end = static_cast<std::streamoff>(sizeof(h)) + h.panels[0].Bytes() + h.panels[1].Bytes();
    if (size != end) {
      if (size != end + static_cast<std::streamoff>(sizeof(Style)) ||
          !file.seekg(end).read(reinterpret_cast<char*>(&result.style), sizeof(Style)) ||
          !result.style.Valid()) return {};
    }
    file.seekg(static_cast<std::streamoff>(sizeof(h)) + (vertical ? h.panels[0].Bytes() : 0));
    const auto bytes = h.panels[vertical ? 1 : 0].Bytes();
    result.pixels.resize(static_cast<std::size_t>(bytes) / 4);
    if (file.read(reinterpret_cast<char*>(result.pixels.data()), bytes)) return result;
  } catch (...) {}
  return {};
}
}  // namespace rimes::windows::skin
