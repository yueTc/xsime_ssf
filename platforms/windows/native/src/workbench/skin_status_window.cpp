#include "skin_status_window.hpp"
#include "../ui/layered_frame.hpp"
#include <windowsx.h>

namespace rimes::windows::workbench {
namespace {
using engine::ModeButton;
constexpr wchar_t kClass[] = L"RIMES.SsfStatus";
constexpr UINT_PTR kAnimate = 1;

RECT WorkArea(POINT point) {
  MONITORINFO monitor{sizeof(monitor)};
  if (GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor))
    return monitor.rcWork;
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  return work;
}

POINT Clamp(POINT p, int width, int height) {
  const auto work = WorkArea(p);
  return {std::clamp(p.x, work.left, (std::max)(work.left, work.right - width)),
          std::clamp(p.y, work.top, (std::max)(work.top, work.bottom - height))};
}

void Remember(HWND hwnd) {
  RECT rect{};
  if (!GetWindowRect(hwnd, &rect)) return;
  const auto path = skin::Directory() / L"position.txt";
  std::ofstream file(path, std::ios::trunc);
  file << rect.left << ' ' << rect.top;
}
}  // namespace

SkinStatusWindow::~SkinStatusWindow() {
  if (hwnd_) DestroyWindow(hwnd_);
}
void SkinStatusWindow::Select(const std::string& id, std::uint64_t revision) {
  // Reimport can add a missing status cache without changing the skin id.
  // Retry on settings changes only, never on each workbench repaint.
  if (id == id_ && (bar_ || id.empty() || revision == revision_)) return;
  revision_ = revision;
  Hide();
  id_ = id;
  bar_ = id.empty() ? std::nullopt : SkinBar::Load(id);
}
void SkinStatusWindow::CancelPress() {
  holding_ = dragging_ = false;
  pressed_ = ModeButton::none;
  if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
}
void SkinStatusWindow::Hide() {
  CancelPress();
  target_ = {};
  hover_ = ModeButton::none;
  frame_ = 0;
  if (hwnd_) {
    KillTimer(hwnd_, kAnimate);
    ShowWindow(hwnd_, SW_HIDE);
  }
}

void SkinStatusWindow::Tick(Target target) {
  if (!bar_) return;
  if (target != target_) Hide();
  if (!target) return;
  engine::InputModes next;
  if (!handler_(target, ModeButton::none, &next)) return;
  const bool changed = next != modes_;
  modes_ = next;
  target_ = target;
  if (!hwnd_ || !IsWindowVisible(hwnd_)) Show();
  else if (changed) {
    CancelPress();
    Draw();
  }
}

void SkinStatusWindow::Show() {
  if (!hwnd_) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = Procedure;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOPMOST,
        kClass, L"候选窗皮肤状态栏", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_) return;
  }
  POINT point{};
  std::ifstream file(skin::Directory() / L"position.txt");
  if (!(file >> point.x >> point.y) || point.x < -1000000 || point.y < -1000000 ||
      point.x > 1000000 || point.y > 1000000) {
    const auto work = WorkArea({});
    const auto dpi = static_cast<int>(GetDpiForWindow(hwnd_));
    point = {work.right - MulDiv(bar_->panel.width + 24, dpi, 96),
             work.bottom - MulDiv(bar_->panel.height + 32, dpi, 96)};
  }
  SetWindowPos(hwnd_, HWND_TOPMOST, point.x, point.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
  Draw();
  ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  if (bar_->panel.count > 1) SetTimer(hwnd_, kAnimate, bar_->panel.delays[frame_], nullptr);
}

void SkinStatusWindow::Draw() {
  if (!bar_ || !hwnd_) return;
  const auto dpi = static_cast<int>(GetDpiForWindow(hwnd_));
  width_ = MulDiv(bar_->panel.width, dpi, 96);
  height_ = MulDiv(bar_->panel.height, dpi, 96);
  ui::LayeredFrame surface;
  if (!surface.Resize(width_, height_)) return;
  bar_->Draw(surface.pixels(), width_, height_, frame_, modes_, hover_);
  RECT rect{};
  GetWindowRect(hwnd_, &rect);
  const auto point = Clamp({rect.left, rect.top}, width_, height_);
  SetWindowPos(hwnd_, HWND_TOPMOST, point.x, point.y, width_, height_, SWP_NOACTIVATE);
  surface.Present(hwnd_);
}

ModeButton SkinStatusWindow::Hit(LPARAM point) const {
  if (!bar_ || width_ <= 0 || height_ <= 0) return ModeButton::none;
  const int x = GET_X_LPARAM(point), y = GET_Y_LPARAM(point);
  if (x < 0 || y < 0 || x >= width_ || y >= height_) return ModeButton::none;
  return bar_->Hit(x * bar_->panel.width / width_, y * bar_->panel.height / height_, modes_);
}

LRESULT CALLBACK SkinStatusWindow::Procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* self = reinterpret_cast<SkinStatusWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    self = static_cast<SkinStatusWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  if (self && msg == WM_NCDESTROY) {
    self->hwnd_ = nullptr;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    self = nullptr;
  }
  if (self) {
    try { return self->Message(msg, wp, lp); } catch (...) { self->Hide(); return 0; }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT SkinStatusWindow::Message(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_TIMER:
      if (wp == kAnimate && bar_ && target_ && bar_->panel.count > 1) {
        frame_ = (frame_ + 1) % bar_->panel.count;
        Draw();
        SetTimer(hwnd_, kAnimate, bar_->panel.delays[frame_], nullptr);
      }
      return 0;
    case WM_LBUTTONDOWN: {
      if (!target_ || !GetCursorPos(&down_)) return 0;
      RECT rect{};
      GetWindowRect(hwnd_, &rect);
      origin_ = {rect.left, rect.top};
      pressed_ = Hit(lp);
      holding_ = true;
      SetCapture(hwnd_);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (holding_ && GetCapture() == hwnd_) {
        POINT p{};
        if (!GetCursorPos(&p)) return 0;
        const auto dx = p.x - down_.x, dy = p.y - down_.y;
        if (std::abs(dx) >= GetSystemMetrics(SM_CXDRAG) || std::abs(dy) >= GetSystemMetrics(SM_CYDRAG))
          dragging_ = true;
        if (dragging_) {
          const auto pos = Clamp({origin_.x + dx, origin_.y + dy}, width_, height_);
          SetWindowPos(hwnd_, nullptr, pos.x, pos.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
        }
      } else {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&track);
        const auto hit = Hit(lp);
        if (hit != hover_) { hover_ = hit; Draw(); }
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const auto button = pressed_;
      const bool click = holding_ && !dragging_ && GetCapture() == hwnd_ &&
                         button != ModeButton::none && button != ModeButton::decoration &&
                         button == Hit(lp);
      const bool moved = holding_ && dragging_;
      CancelPress();
      if (moved) Remember(hwnd_);
      if (click && target_ && handler_(target_, button, &modes_)) Draw();
      return 0;
    }
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE: CancelPress(); return 0;
    case WM_MOUSELEAVE:
      if (hover_ != ModeButton::none) { hover_ = ModeButton::none; Draw(); }
      return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
      if (target_) Draw();
      return 0;
  }
  return DefWindowProcW(hwnd_, msg, wp, lp);
}
}  // namespace rimes::windows::workbench
