// Virtual pen, touchscreen and keyboard through /dev/uinput (Linux beta).
#pragma once
#include <mutex>
#include <string>

#include "../common/core.h"

namespace tp {

struct Rect {
  int x = 0, y = 0, w = 1920, h = 1080;
};

class Uinput {
 public:
  // false = no permission for /dev/uinput (run the setup script)
  bool init();
  bool available() const { return pen_ >= 0; }
  // The whole desktop and the monitor the pen should cover, in desktop pixels.
  void setArea(const Rect& desktop, const Rect& monitor);
  void pen(const PenState& p);
  void touch(const TouchPoint* pts, int n);
  void key(int mods, int winVk);
  void keyEdge(int mods, int winVk, bool down);
  void close();

 private:
  int makePen();
  int makeTouch();
  int makeKeys();
  void emit(int fd, int type, int code, int value);
  void map(float x, float y, int& ox, int& oy);
  int pen_ = -1, touch_ = -1, keys_ = -1;
  std::mutex mu_;
  Rect desk_, mon_;
  PenState prev_;
  bool slotOn_[10] = {};
};

}  // namespace tp
