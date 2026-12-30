#pragma once

#include "../engine/input_modes.hpp"
#include "../ui/candidate_skin.hpp"
#include <array>

namespace rimes::windows::workbench {
struct BarImage {
  int x{}, y{}, width{}, height{};
  engine::ModeButton button{};
  unsigned variant{}; // 0 default, 1 alternate, 2 hover, 3 alternate hover
  std::vector<std::uint32_t> pixels;
};

struct SkinBar {
  skin::Panel panel{};
  std::vector<std::uint32_t> frames;
  std::vector<BarImage> images;

  static std::optional<SkinBar> Load(const std::string& id) noexcept;
  void Save(const std::filesystem::path& path) const;
  engine::ModeButton Hit(int x, int y, engine::InputModes modes) const;
  void Draw(std::uint32_t* out, int width, int height, int frame, engine::InputModes modes,
            engine::ModeButton hover) const;
};
}  // namespace rimes::windows::workbench
