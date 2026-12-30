#pragma once
#include "../ui/candidate_skin.hpp"
#include "../ui/candidate_strip.hpp"

namespace rimes::windows::tsf {

// Source pixel for a destination coordinate along a single axis. The
// fixed case scales only for the monitor DPI. The layout keeps its DIP size.
inline std::vector<int> SkinAxis(int source, int target, int leading, int trailing,
                                 unsigned dpi, skin::Mode mode) {
  const int start = ui::ScaleDip(leading, dpi);
  const int end = (std::max)(start + 1, target - ui::ScaleDip(trailing, dpi));
  const int middle = source - leading - trailing;
  const int period = (std::max)(1, ui::ScaleDip(middle, dpi));
  std::vector<int> map(static_cast<std::size_t>(target));
  for (int i = 0; i < target; ++i) {
    if (mode == skin::Mode::fixed) map[i] = i * source / target;
    else if (i < start) map[i] = i * leading / start;
    else if (i >= end) map[i] = source - trailing + (i - end) * trailing / (target - end);
    else if (mode == skin::Mode::tile) map[i] = leading + ((i - start) % period) * middle / period;
    else map[i] = leading + (i - start) * middle / (end - start);
  }
  return map;
}

// Keep decorations outside the measured text and hit rectangles. A small
// work area must never lose candidates to a large illustration.
struct SkinLayout {
  float left = 0, top = 0, right = 0, bottom = 0;
  float preedit_height = 0;
  ui::DipRect preedit{};

  bool Prepare(const skin::Panel& panel, int font, float width, float height) {
    left = static_cast<float>(panel.candidates.left);
    right = static_cast<float>(panel.candidates.right);
    bottom = static_cast<float>(panel.candidates.bottom);
    preedit_height = static_cast<float>(font + 4);
    top = static_cast<float>(panel.preedit.top + panel.preedit.bottom +
                             panel.candidates.top) + preedit_height;
    return width >= (std::max)({static_cast<float>(panel.width), left + right + 180.f,
                               static_cast<float>(panel.preedit.left + panel.preedit.right + 64)}) &&
           height >= (std::max)(static_cast<float>(panel.height), top + bottom + 80.f);
  }

  float RowSpace(const skin::Panel& panel) const {
    return static_cast<float>(panel.height) - top - bottom;
  }

  void Apply(const skin::Panel& panel, ui::CandidateStripLayout& strip,
             ui::CandidateCompactLayout& compact) {
    strip.width_dip = (std::max)({strip.width_dip + left + right,
        static_cast<float>(panel.width),
        static_cast<float>(panel.preedit.left + panel.preedit.right + 64)});
    strip.height_dip = (std::max)(static_cast<float>(panel.height), strip.height_dip + top + bottom);
    preedit = {static_cast<float>(panel.preedit.left), static_cast<float>(panel.preedit.top),
               strip.width_dip - static_cast<float>(panel.preedit.right),
               static_cast<float>(panel.preedit.top) + preedit_height};
    const auto translate = [&](ui::DipRect& box) {
      if (box.width() <= 0) return;
      box.left += left;
      box.right += left;
      box.top += top;
      box.bottom += top;
    };
    for (auto& pill : strip.pills) translate(pill);
    translate(compact.previous);
    translate(compact.next);
  }
};
}  // namespace rimes::windows::tsf
