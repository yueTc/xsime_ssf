#include "ssf_import.hpp"
#include "skin_bar.hpp"
#include "../ui/candidate_skin.hpp"
#include "../ui/icons.hpp"

#include <bcrypt.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <miniz.h>
#include <cstring>
#include <map>
#include <sstream>

namespace rimes::windows::workbench {
namespace {
using Bytes = std::vector<BYTE>;
using Microsoft::WRL::ComPtr;

void Require(bool ok) {
  if (!ok) throw std::runtime_error("皮肤损坏、超出大小限制或缺少横排/竖排 PNG、GIF 资源。");
}

struct Archive {
  mz_zip_archive zip{};
  ~Archive() { if (zip.m_pState) mz_zip_reader_end(&zip); }

  // Read only explicitly referenced, flat entries. Never extract to disk.
  Bytes Read(const std::string& name, unsigned limit) {
    Require(!name.empty() && name.size() < 128 &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. ") == std::string::npos);
    const int index = mz_zip_reader_locate_file(&zip, name.c_str(), nullptr, 0);
    mz_zip_archive_file_stat stat{};
    Require(index >= 0 && mz_zip_reader_file_stat(&zip, static_cast<mz_uint>(index), &stat) &&
            !stat.m_is_encrypted && !stat.m_is_directory && stat.m_uncomp_size &&
            stat.m_uncomp_size <= limit);
    Bytes data(static_cast<std::size_t>(stat.m_uncomp_size));
    Require(mz_zip_reader_extract_to_mem(&zip, static_cast<mz_uint>(index), data.data(), data.size(), 0) != 0);
    return data;
  }
};

std::wstring Trim(const std::wstring& s) {
  const auto first = s.find_first_not_of(L" \r\t");
  return first == std::wstring::npos ? L"" : s.substr(first, s.find_last_not_of(L" \r\t") - first + 1);
}
struct Ini {
  std::map<std::wstring, std::wstring> fields;
  explicit Ini(const Bytes& data) {
    Require(data.size() >= 4 && data.size() % 2 == 0 && data[0] == 255 && data[1] == 254);
    std::wstring source(data.size() / 2 - 1, L' ');
    std::memcpy(source.data(), data.data() + 2, data.size() - 2);
    std::wistringstream stream(source);
    std::wstring line, section;
    while (std::getline(stream, line)) {
      line = Trim(line);
      if (line.empty() || line.front() == L';') continue;
      if (line.front() == L'[' && line.back() == L']') {
        section = line.substr(1, line.size() - 2) + L".";
      } else if (const auto pos = line.find(L'='); pos != line.npos) {
        fields[section + Trim(line.substr(0, pos))] = Trim(line.substr(pos + 1));
      }
    }
  }
  std::wstring Get(const std::wstring& key) const {
    const auto it = fields.find(key);
    Require(it != fields.end());
    return it->second;
  }
  COLORREF Color(const wchar_t* key) const {
    std::wistringstream stream(Get(key));
    unsigned value = 0;
    Require(static_cast<bool>(stream >> std::hex >> value) && stream.eof() && value <= 0xffffff);
    return value;  // SSF stores Windows COLORREF (BGR).
  }
  std::vector<int> List(const std::wstring& key, int count) const {
    std::wistringstream stream(Get(key));
    std::vector<int> values;
    for (int i = 0; i < count; ++i) {
      wchar_t comma{};
      int n = 0;
      if (i) Require(static_cast<bool>(stream >> comma) && comma == L',');
      Require(static_cast<bool>(stream >> n) && n >= 0 && n <= 512);
      values.push_back(n);
    }
    Require(stream.eof());
    return values;
  }
  skin::Insets Margins(const std::wstring& key) const {
    const auto v = List(key, 4);
    return {v[0], v[1], v[2], v[3]};
  }
};

Bytes Decode(const Bytes& image, skin::Panel& panel) {
  Require(image.size() >= 24);
  const bool gif = !std::memcmp(image.data(), "GIF89a", 6) || !std::memcmp(image.data(), "GIF87a", 6);
  if (gif) {
    Require(image[7] * 256 + image[6] <= 2048 && image[9] * 256 + image[8] <= 2048);
  } else {
    Require(!std::memcmp(image.data(), "\x89PNG\r\n\x1a\n", 8));
    for (int i : {16, 20})
      Require(!image[i] && !image[i + 1] && image[i + 2] * 256 + image[i + 3] <= 2048);
  }
  ComPtr<IStream> stream;
  stream.Attach(SHCreateMemStream(image.data(), static_cast<UINT>(image.size())));
  Require(stream.Get() != nullptr);
  Gdiplus::Bitmap bitmap(stream.Get());
  Require(bitmap.GetLastStatus() == Gdiplus::Ok);
  panel.width = static_cast<int>(bitmap.GetWidth());
  panel.height = static_cast<int>(bitmap.GetHeight());
  panel.count = gif ? static_cast<int>(bitmap.GetFrameCount(&Gdiplus::FrameDimensionTime)) : 1;
  std::fill_n(panel.delays, 48, 100U);
  Require(panel.Valid());
  if (panel.count > 1) {
    const UINT size = bitmap.GetPropertyItemSize(PropertyTagFrameDelay);
    if (size && size <= 65536) {
      Bytes storage(size);
      auto* item = reinterpret_cast<Gdiplus::PropertyItem*>(storage.data());
      if (bitmap.GetPropertyItem(PropertyTagFrameDelay, size, item) == Gdiplus::Ok &&
          item->type == PropertyTagTypeLong && item->value &&
          item->length >= static_cast<UINT>(panel.count) * 4) {
        for (int i = 0; i < panel.count; ++i)
          panel.delays[i] = std::clamp(static_cast<UINT*>(item->value)[i], 4U, 1000U) * 10;
      }
    }
  }
  Bytes pixels(static_cast<std::size_t>(panel.Bytes()));
  const Gdiplus::Rect rect(0, 0, panel.width, panel.height);
  for (int i = 0; i < panel.count; ++i) {
    if (i) Require(bitmap.SelectActiveFrame(&Gdiplus::FrameDimensionTime, static_cast<UINT>(i)) == Gdiplus::Ok);
    Gdiplus::BitmapData data{};
    Require(bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) == Gdiplus::Ok);
    for (int y = 0; y < panel.height; ++y)
      std::memcpy(pixels.data() + (i * panel.Area() + y * panel.width) * 4,
                  static_cast<const BYTE*>(data.Scan0) + y * data.Stride,
                  static_cast<std::size_t>(panel.width) * 4);
    bitmap.UnlockBits(&data);
  }
  return pixels;
}

Bytes Picture(Archive& archive, const std::wstring& name, skin::Panel& panel) {
  std::string entry;
  for (wchar_t c : name) {
    Require(c < 128);
    entry += static_cast<char>(c);
  }
  return Decode(archive.Read(entry, 4 * 1024 * 1024), panel);
}

std::optional<SkinBar> ReadBar(Archive& archive, const Ini& ini) {
  using engine::ModeButton;
  if (!ini.fields.contains(L"StatusBar.pic")) return {};
  SkinBar bar;
  const auto data = Picture(archive, ini.Get(L"StatusBar.pic"), bar.panel);
  Require(bar.panel.width <= 768 && bar.panel.height <= 768);
  bar.frames.resize(data.size() / 4);
  std::memcpy(bar.frames.data(), data.data(), data.size());
  int budget = 8 * 1024 * 1024 - bar.panel.Bytes() / 4;
  const auto add = [&](const std::wstring& base, ModeButton button) {
    const auto key = L"StatusBar." + base;
    const auto enabled = ini.fields.find(key + L"_display");
    if (enabled == ini.fields.end() || enabled->second != L"1") return;
    const auto position = ini.List(key + L"_pos", 2);
    for (unsigned hover : {0U, 1U}) {
      const auto field = ini.fields.find(key + (hover ? L"_hover" : L""));
      if (field == ini.fields.end()) continue;
      std::wistringstream list(field->second);
      for (unsigned index = 0; index < (button == ModeButton::decoration ? 1U : 2U); ++index) {
        std::wstring name;
        if (!std::getline(list, name, L',')) break;
        skin::Panel dimensions{};
        const auto pixels = Picture(archive, Trim(name), dimensions);
        Require(dimensions.count == 1 && dimensions.Area() <= budget &&
                dimensions.width + position[0] <= bar.panel.width &&
                dimensions.height + position[1] <= bar.panel.height);
        budget -= dimensions.Area();
        BarImage image{position[0], position[1], dimensions.width, dimensions.height,
                       button, index + 2 * hover, {}};
        image.pixels.resize(pixels.size() / 4);
        std::memcpy(image.pixels.data(), pixels.data(), pixels.size());
        bar.images.push_back(std::move(image));
      }
    }
  };
  add(L"cn_en", ModeButton::language);
  add(L"quan_ban", ModeButton::width);
  add(L"fan_jian", ModeButton::script);
  add(L"biaodian", ModeButton::punctuation);
  // Only the visual layer is imported. Never execute custom commands or links.
  add(L"custom0", ModeButton::decoration);
  return bar;
}

std::string Digest(Bytes& bytes) {
  BYTE hash[32]{};
  Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes.data(),
                     static_cast<ULONG>(bytes.size()), hash, 32) == 0);
  std::string result;
  constexpr char digits[] = "0123456789abcdef";
  for (BYTE b : hash) {
    result += digits[b >> 4];
    result += digits[b & 15];
  }
  return result;
}
}  // namespace

std::string ImportSsf(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  const auto size = static_cast<std::streamoff>(in.tellg());
  Require(size > 8 && size <= 16 * 1024 * 1024);
  Bytes bytes(static_cast<std::size_t>(size));
  Require(static_cast<bool>(in.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size)));
  if (!std::memcmp(bytes.data(), "Skin\3\0\0\0", 8))
    throw std::runtime_error("暂不支持受保护的 Skin V3 文件。请选择普通 ZIP 格式的 .ssf 皮肤。");
  Archive archive;
  Require(mz_zip_reader_init_mem(&archive.zip, bytes.data(), bytes.size(), 0) &&
          archive.zip.m_total_files <= 512);
  const Ini ini(archive.Read("skin.ini", 128 * 1024));
  skin::Header header;
  skin::Style style;
  const auto face = [&](const wchar_t* key, wchar_t* target) {
    const auto it = ini.fields.find(key);
    if (it == ini.fields.end()) return;
    const auto& value = it->second;
    if (value.empty() || value.size() >= LF_FACESIZE || value.front() == L'@' ||
        value.find_first_of(L"/\\:") != value.npos ||
        std::any_of(value.begin(), value.end(), [](wchar_t c) { return c < 32; })) return;
    std::copy(value.begin(), value.end(), target);
  };
  face(L"Display.font_ch", style.chinese);
  face(L"Display.font_en", style.latin);
  if (ini.fields.contains(L"Display.font_size"))
    style.size = static_cast<unsigned>(std::clamp(ini.List(L"Display.font_size", 1).front(), 10, 40));
  auto name = ini.Get(L"General.skin_name");
  if (name.empty() || name == L"new") name = file.stem().wstring();
  std::copy_n(name.data(), (std::min)(name.size(), std::size_t{79}), header.name);
  header.normal = ini.Color(L"Display.zhongwen_color");
  header.highlighted = ini.Color(L"Display.zhongwen_first_color");
  header.pinyin = ini.Color(L"Display.pinyin_color");
  const auto session = ui::AcquireSmoothShapes();
  Require(session && session->token);
  Bytes pixels[2];
  for (int i = 0; i < 2; ++i) {
    const std::wstring prefix = i ? L"Scheme_V1." : L"Scheme_H1.";
    auto& panel = header.panels[i];
    panel.preedit = ini.Margins(prefix + L"pinyin_marge");
    panel.candidates = ini.Margins(prefix + L"zhongwen_marge");
    const auto x = ini.List(prefix + L"layout_horizontal", 3);
    const auto y = ini.List(prefix + L"layout_vertical", 3);
    style.x[i] = static_cast<skin::Mode>(x[0]);
    style.y[i] = static_cast<skin::Mode>(y[0]);
    Require(style.Valid());
    panel.stretch = {y[1], y[2], x[1], x[2]};
    pixels[i] = Picture(archive, ini.Get(prefix + L"pic"), panel);
  }
  Require(header.Valid());
  const auto id = Digest(bytes);
  const auto target = skin::Path(id);
  std::filesystem::create_directories(target.parent_path());
  GUID nonce{};
  wchar_t suffix[40]{};
  Require(SUCCEEDED(CoCreateGuid(&nonce)) && StringFromGUID2(nonce, suffix, 40));
  auto temporary = target;
  temporary += std::wstring(suffix) + L".tmp";
  try {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (const auto& data : pixels)
      out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.write(reinterpret_cast<const char*>(&style), sizeof(style));
    out.close();
    Require(out.good() && MoveFileExW(temporary.c_str(), target.c_str(),
                                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH));
  } catch (...) {
    DeleteFileW(temporary.c_str());
    throw;
  }
  // Optional artwork cannot invalidate a usable candidate skin. The
  // content-addressed sidecar also lets earlier imports be upgraded in place.
  auto status_path = target;
  status_path.replace_extension(L".xsb");
  try {
    if (const auto status = ReadBar(archive, ini)) {
      status->Save(temporary);
      Require(MoveFileExW(temporary.c_str(), status_path.c_str(),
                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE);
    }
  } catch (...) { DeleteFileW(temporary.c_str()); }
  return id;
}
}  // namespace rimes::windows::workbench
