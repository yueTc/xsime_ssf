#pragma once

namespace rimes::windows::engine {
// Only these live-session switches are available to the native status window.
enum class ModeButton : unsigned { none, language, width, script, punctuation, decoration };
struct InputModes {
  bool ascii = false;
  bool full = false;
  bool traditional = false;
  bool ascii_punctuation = false;
  bool operator==(const InputModes&) const = default;
  bool Alternate(ModeButton button) const {
    switch (button) {
      case ModeButton::language: return ascii;
      case ModeButton::width: return !full;
      case ModeButton::script: return !traditional;
      case ModeButton::punctuation: return ascii_punctuation;
      default: return false;
    }
  }
};
}  // namespace rimes::windows::engine
