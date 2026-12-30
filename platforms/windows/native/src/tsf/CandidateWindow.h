#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../ui/candidate_strip.hpp"
#include "../ui/theme.hpp"
#include "skin_layout.hpp"

namespace rimes::windows::tsf {

struct CandidateItem {
  std::wstring label;
  std::wstring text;
  std::wstring comment;
  bool operator==(const CandidateItem&) const = default;
};

struct CandidateSnapshot {
  bool visible = false;
  std::uint16_t highlighted = 0xffff;
  std::uint16_t page_start = 0;
  std::uint16_t page_size = 0;
  bool has_previous_page = false;
  bool has_next_page = false;
  RECT window_rect{};
  RECT caret_rect{};
  std::wstring composition;
  std::vector<CandidateItem> items;
  // Indices actually painted in the current viewport, after native measurement.
  // Engine-page items remain intact for TSF accessibility and selection guards.
  std::vector<std::size_t> visible_indices;
  std::vector<std::size_t> matrix_rows;
};

class CandidateWindow {
 public:
  CandidateWindow() noexcept = default;
  ~CandidateWindow();

  CandidateWindow(const CandidateWindow&) = delete;
  CandidateWindow& operator=(const CandidateWindow&) = delete;

  void Update(const CandidateSnapshot& snapshot) noexcept;
  void Hide() noexcept;
  void SetOwner(HWND owner) noexcept {
    owner_ = owner;
    if (window_) SetWindowLongPtrW(window_, GWLP_HWNDPARENT,
                                  reinterpret_cast<LONG_PTR>(owner));
  }
  bool IsVisible() const noexcept { return window_ && IsWindowVisible(window_); }
  void SetSelect(std::function<void(std::size_t)> select) {
    select_ = std::move(select);
  }
  void SetPage(std::function<void(int)> page) { page_ = std::move(page); }
  void SetFont(unsigned size) {
    size = (std::clamp)(size, 10U, 40U);
    if (font_size_ == size) return;
    font_size_ = size;
    pressed_index_ = -1;
    if (window_ && GetCapture() == window_) ReleaseCapture();
    if (snapshot_.visible) Update(snapshot_);
  }
  void SetSkin(const std::string& id);
  void SetVertical(bool vertical) {
    if (vertical_ == vertical) return;
    vertical_ = vertical;
    ReloadSkin();
    pressed_index_ = -1;
    if (window_ && GetCapture() == window_) ReleaseCapture();
    if (snapshot_.visible) Update(snapshot_);
  }
  void SetMetrics(unsigned width, unsigned height, unsigned label) {
    max_width_ = (std::clamp)(width, 240U, 1200U);
    strip_height_ = (std::clamp)(height, 28U, 72U); label_size_ = (std::clamp)(label, 8U, 24U);
    if (snapshot_.visible) LayoutAndShow(snapshot_);
  }
  ui::CandidateStripMetrics Metrics() const {
    // At the default setting the package determines the type size.
    auto metrics = ui::MakeCandidateMetrics(ActivePanel() && font_size_ == 16 && skin_->style.size
                                              ? skin_->style.size : font_size_);
    metrics.max_strip_width_dip = static_cast<int>(max_width_);
    metrics.strip_height_dip = (std::max)(metrics.strip_height_dip, static_cast<int>(strip_height_));
    metrics.label_font_dip = static_cast<int>(label_size_);
    if (ActivePanel()) {
      // SSF margins already include the space around the text. Adding
      // native pill padding again pushes glyphs onto the lower border.
      const int font = metrics.candidate_font_dip;
      const int extra = (std::max)(0, static_cast<int>(strip_height_) - 34);
      metrics.strip_height_dip = font + (vertical_ ? 10 : 4) + extra;
      metrics.pill_height_dip = metrics.strip_height_dip;
      metrics.separator_width_dip = 0;
      metrics.bar_horizontal_padding_dip = 0;
      if (label_size_ == 10) metrics.label_font_dip = font * 3 / 4;
    }
    return metrics;
  }
  void SetTheme(ui::ThemeId theme) {
    if (theme_ == theme) return;
    theme_ = theme;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
  }
  [[nodiscard]] CandidateSnapshot snapshot() const noexcept;

  std::optional<std::size_t> MatrixDigitIndex(std::size_t digit) const noexcept;
  bool IsCompact() const noexcept {
    return IsVisible() && !vertical_ && snapshot_.matrix_rows.empty();
  }
  bool UsesNumericSelectionKeys() const noexcept { return numeric_labels_; }
  std::optional<std::size_t> CompactDigitIndex(std::size_t digit) const noexcept;
  std::optional<std::size_t> CompactPageIndex(int delta) const noexcept;
  std::optional<std::size_t> CompactEdgeIndex(int direction) const noexcept;
  bool CanPage(int direction) const noexcept;

  static bool GetLastSnapshot(CandidateSnapshot* snapshot) noexcept;

 private:
  void ReloadSkin();
  const skin::Panel* ActivePanel() const noexcept;
  std::string skin_id_;
  std::optional<skin::Loaded> skin_;
  SkinLayout skin_layout_;
  bool use_skin_ = false;
  int skin_frame_ = 0;
  std::shared_ptr<void> smooth_shapes_;
  bool skin_window_ = false;
  bool EnsureWindow(bool skinned) noexcept;
  void LayoutAndShow(const CandidateSnapshot& snapshot);
  void Paint(HDC device) const;
  int HitIndex(int x_px, int y_px) const noexcept;

  static LRESULT CALLBACK WindowProcedure(HWND window, UINT message,
                                          WPARAM wparam, LPARAM lparam);
  static void PublishSnapshot(const CandidateSnapshot& snapshot) noexcept;

  std::function<void(std::size_t)> select_;
  std::function<void(int)> page_;
  unsigned font_size_ = 16;
  unsigned max_width_ = 460, strip_height_ = 34, label_size_ = 10;
  bool vertical_ = false;
  ui::ThemeId theme_ = ui::ThemeId::kNight;
  int hover_index_ = -1;
  int pressed_index_ = -1;
  HWND window_ = nullptr;
  HWND owner_ = nullptr;
  CandidateSnapshot snapshot_{};
  // Last computed DIP hit rectangles in window client space (DIP).
  mutable std::vector<ui::DipRect> hit_pills_;
  std::vector<std::wstring> matrix_labels_;
  ui::CandidateCompactLayout compact_;
  bool numeric_labels_ = false;
  mutable float layout_width_dip_ = 0;
  mutable float layout_height_dip_ = 0;
};

}  // namespace rimes::windows::tsf
