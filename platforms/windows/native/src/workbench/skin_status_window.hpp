#pragma once
#include "model.hpp"
#include "skin_bar.hpp"

namespace rimes::windows::workbench {
class SkinStatusWindow {
 public:
  using Handler = std::function<bool(Target, engine::ModeButton, engine::InputModes*)>;
  explicit SkinStatusWindow(Handler handler) : handler_(std::move(handler)) {}
  ~SkinStatusWindow();
  SkinStatusWindow(const SkinStatusWindow&) = delete;
  SkinStatusWindow& operator=(const SkinStatusWindow&) = delete;
  void Select(const std::string& id, std::uint64_t revision);
  bool Enabled() const { return bar_.has_value(); }
  void Tick(Target target);
  void Hide();

 private:
  static LRESULT CALLBACK Procedure(HWND, UINT, WPARAM, LPARAM);
  LRESULT Message(UINT, WPARAM, LPARAM);
  void Show();
  void Draw();
  void CancelPress();
  engine::ModeButton Hit(LPARAM point) const;
  Handler handler_;
  std::string id_;
  std::uint64_t revision_ = 0;
  std::optional<SkinBar> bar_;
  HWND hwnd_ = nullptr;
  Target target_{};
  engine::InputModes modes_{};
  engine::ModeButton hover_{}, pressed_{};
  bool holding_ = false, dragging_ = false;
  POINT origin_{}, down_{};
  int frame_ = 0, width_ = 0, height_ = 0;
};
}  // namespace rimes::windows::workbench
