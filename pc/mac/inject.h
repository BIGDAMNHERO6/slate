// Mac input (beta): the pen as tablet events (pressure, tilt, eraser), keys, and two-finger
// pan / pinch-zoom, all posted with Quartz events. Needs the Accessibility permission.
#pragma once
#include <mutex>

#include "../common/core.h"

namespace tp {

struct Rect {
  double x = 0, y = 0, w = 1440, h = 900;  // global display points, origin top-left of the main display
};

class MacInput {
 public:
  MacInput();
  ~MacInput();
  // Whether macOS lets Slate post input (System Settings › Privacy & Security › Accessibility).
  static bool allowed(bool askNow);
  void setArea(const Rect& monitor);
  void pen(const PenState& p);
  void touch(const TouchPoint* pts, int n);
  // mods: 1 Ctrl (sent as Command on Mac), 2 Shift, 4 Alt (Option). vk: Windows virtual-key code.
  void key(int mods, int winVk);
  void keyEdge(int mods, int winVk, bool down);
  void release();

 private:
  void proximity(bool enter, bool eraser);
  void postMouse(int type, double x, double y, int button, const PenState& p);
  void scroll(double dx, double dy, int phase);
  std::mutex mu_;
  void* src_ = nullptr;  // CGEventSourceRef
  Rect mon_;
  PenState prev_;
  bool proxIn_ = false, proxEraser_ = false, down_ = false, rightDown_ = false;
  // two-finger gesture
  bool gest_ = false;
  double gx_ = 0, gy_ = 0, gDist_ = 0, gZoomBase_ = 0, accX_ = 0, accY_ = 0;
};

}  // namespace tp
