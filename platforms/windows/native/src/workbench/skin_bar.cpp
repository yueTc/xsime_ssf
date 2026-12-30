#include "skin_bar.hpp"

namespace rimes::windows::workbench {
namespace {
using engine::ModeButton;
constexpr unsigned kMagic = 0x31425358; // XSB1
constexpr int kMaxLayers = 32;
constexpr int kMaxPixels = 8 * 1024 * 1024;
struct Layer {
  int x, y, width, height;
  ModeButton button;
  unsigned variant;
};
static_assert(sizeof(Layer) == 24);

const BarImage* Find(const SkinBar& bar, ModeButton button, engine::InputModes modes, bool hot) {
  const auto variant = modes.Alternate(button) ? 1U : 0U;
  const BarImage* normal = nullptr;
  for (const auto& image : bar.images) {
    if (image.button != button) continue;
    if (hot && image.variant == variant + 2) return &image;
    if (image.variant == variant) normal = &image;
  }
  return normal;
}
std::uint32_t Over(std::uint32_t src, std::uint32_t dst) {
  const auto inverse = 255U - (src >> 24);
  if (!inverse) return src;
  if (inverse == 255) return dst;
  std::uint32_t result = 0;
  for (int shift : {0, 8, 16, 24}) {
    const auto channel = ((src >> shift) & 255) + (((dst >> shift) & 255) * inverse + 127) / 255;
    result |= (std::min)(255U, channel) << shift;
  }
  return result;
}
}  // namespace

void SkinBar::Save(const std::filesystem::path& path) const {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.exceptions(std::ios::failbit | std::ios::badbit);
  const auto count = static_cast<int>(images.size());
  file.write(reinterpret_cast<const char*>(&kMagic), sizeof(kMagic));
  file.write(reinterpret_cast<const char*>(&panel), sizeof(panel));
  file.write(reinterpret_cast<const char*>(frames.data()), panel.Bytes());
  file.write(reinterpret_cast<const char*>(&count), sizeof(count));
  for (const auto& image : images) {
    const Layer layer{image.x, image.y, image.width, image.height, image.button, image.variant};
    file.write(reinterpret_cast<const char*>(&layer), sizeof(layer));
    file.write(reinterpret_cast<const char*>(image.pixels.data()), layer.width * layer.height * 4);
  }
  file.close();
}

std::optional<SkinBar> SkinBar::Load(const std::string& id) noexcept {
  try {
    auto path = skin::Path(id);
    std::ifstream file(path.replace_extension(L".xsb"), std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    unsigned magic{};
    SkinBar bar;
    auto& p = bar.panel;
    file.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    file.read(reinterpret_cast<char*>(&p), sizeof(p));
    if (magic != kMagic || !p.Valid() || p.width > 768 || p.height > 768) return {};
    bar.frames.resize(static_cast<std::size_t>(p.Bytes()) / 4);
    file.read(reinterpret_cast<char*>(bar.frames.data()), p.Bytes());
    int count{};
    file.read(reinterpret_cast<char*>(&count), sizeof(count));
    if (count < 0 || count > kMaxLayers) return {};
    int remaining = kMaxPixels - p.Bytes() / 4;
    for (int i = 0; i < count; ++i) {
      Layer layer{};
      file.read(reinterpret_cast<char*>(&layer), sizeof(layer));
      if (layer.width < 1 || layer.height < 1 || layer.width > p.width || layer.height > p.height ||
          layer.x < 0 || layer.y < 0 || layer.x > p.width - layer.width || layer.y > p.height - layer.height ||
          layer.button == ModeButton::none || layer.button > ModeButton::decoration ||
          layer.variant > 3 || layer.width * layer.height > remaining) return {};
      remaining -= layer.width * layer.height;
      BarImage image{layer.x, layer.y, layer.width, layer.height, layer.button, layer.variant, {}};
      image.pixels.resize(static_cast<std::size_t>(layer.width * layer.height));
      file.read(reinterpret_cast<char*>(image.pixels.data()), layer.width * layer.height * 4);
      bar.images.push_back(std::move(image));
    }
    if (file.peek() != std::char_traits<char>::eof()) return {};
    return bar;
  } catch (...) { return {}; }
}

ModeButton SkinBar::Hit(int x, int y, engine::InputModes modes) const {
  for (auto button : {ModeButton::language, ModeButton::script, ModeButton::width,
                      ModeButton::punctuation, ModeButton::decoration}) {
    const auto* layer = Find(*this, button, modes, false);
    if (!layer) continue;
    const int u = x - layer->x, v = y - layer->y;
    if (u >= 0 && v >= 0 && u < layer->width && v < layer->height &&
        (layer->pixels[v * layer->width + u] >> 24) >= 32) return button;
  }
  return ModeButton::none;
}

void SkinBar::Draw(std::uint32_t* out, int width, int height, int frame,
                   engine::InputModes modes, ModeButton hover) const {
  if (frame < 0 || frame >= panel.count || !out) return;
  const auto* start = frames.data() + frame * panel.Area();
  std::vector<std::uint32_t> merged(start, start + panel.Area());
  for (auto button : {ModeButton::decoration, ModeButton::punctuation, ModeButton::width,
                      ModeButton::script, ModeButton::language}) {
    const auto* layer = Find(*this, button, modes, hover == button);
    if (!layer) continue;
    for (int y = 0; y < layer->height; ++y) {
      for (int x = 0; x < layer->width; ++x) {
        auto& dst = merged[(y + layer->y) * panel.width + x + layer->x];
        dst = Over(layer->pixels[y * layer->width + x], dst);
      }
    }
  }
  for (int y = 0; y < height; ++y) {
    const auto* row = merged.data() + (y * panel.height / height) * panel.width;
    for (int x = 0; x < width; ++x) *out++ = row[x * panel.width / width];
  }
}
}  // namespace rimes::windows::workbench
