#include "uinput.h"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>

namespace tp {

static const int kRange = 32767;

static void absSetup(int fd, int code, int min, int max, int res = 0) {
  struct uinput_abs_setup a;
  memset(&a, 0, sizeof a);
  a.code = code;
  a.absinfo.minimum = min;
  a.absinfo.maximum = max;
  a.absinfo.resolution = res;
  ioctl(fd, UI_ABS_SETUP, &a);
}

static int openDevice() { return open("/dev/uinput", O_WRONLY | O_NONBLOCK); }

static bool finish(int fd, const char* name, int product, int bus = BUS_VIRTUAL) {
  struct uinput_setup s;
  memset(&s, 0, sizeof s);
  s.id.bustype = bus;
  s.id.vendor = 0x1209;   // pid.codes open-source vendor id
  s.id.product = product;
  s.id.version = 1;
  strncpy(s.name, name, UINPUT_MAX_NAME_SIZE - 1);
  if (ioctl(fd, UI_DEV_SETUP, &s) < 0) return false;
  return ioctl(fd, UI_DEV_CREATE) >= 0;
}

int Uinput::makePen() {
  int fd = openDevice();
  if (fd < 0) return -1;
  ioctl(fd, UI_SET_EVBIT, EV_KEY);
  ioctl(fd, UI_SET_EVBIT, EV_ABS);
  ioctl(fd, UI_SET_EVBIT, EV_SYN);
  for (int k : {BTN_TOOL_PEN, BTN_TOOL_RUBBER, BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2}) ioctl(fd, UI_SET_KEYBIT, k);
  ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_POINTER);
  for (int a : {ABS_X, ABS_Y, ABS_PRESSURE, ABS_TILT_X, ABS_TILT_Y}) ioctl(fd, UI_SET_ABSBIT, a);
  absSetup(fd, ABS_X, 0, kRange, 100);
  absSetup(fd, ABS_Y, 0, kRange, 100);
  absSetup(fd, ABS_PRESSURE, 0, 4095);
  absSetup(fd, ABS_TILT_X, -90, 90);
  absSetup(fd, ABS_TILT_Y, -90, 90);
  if (!finish(fd, "Slate Pen", 0x7470, BUS_USB)) {
    ::close(fd);
    return -1;
  }
  return fd;
}

int Uinput::makeTouch() {
  int fd = openDevice();
  if (fd < 0) return -1;
  ioctl(fd, UI_SET_EVBIT, EV_KEY);
  ioctl(fd, UI_SET_EVBIT, EV_ABS);
  ioctl(fd, UI_SET_EVBIT, EV_SYN);
  ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH);
  ioctl(fd, UI_SET_KEYBIT, BTN_TOOL_FINGER);
  ioctl(fd, UI_SET_KEYBIT, BTN_TOOL_DOUBLETAP);
  ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT);
  for (int a : {ABS_X, ABS_Y, ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y}) ioctl(fd, UI_SET_ABSBIT, a);
  absSetup(fd, ABS_X, 0, kRange, 100);
  absSetup(fd, ABS_Y, 0, kRange, 100);
  absSetup(fd, ABS_MT_SLOT, 0, 9);
  absSetup(fd, ABS_MT_TRACKING_ID, 0, 65535);
  absSetup(fd, ABS_MT_POSITION_X, 0, kRange, 100);
  absSetup(fd, ABS_MT_POSITION_Y, 0, kRange, 100);
  if (!finish(fd, "Slate Touch", 0x7471)) {
    ::close(fd);
    return -1;
  }
  return fd;
}

int Uinput::makeKeys() {
  int fd = openDevice();
  if (fd < 0) return -1;
  ioctl(fd, UI_SET_EVBIT, EV_KEY);
  ioctl(fd, UI_SET_EVBIT, EV_SYN);
  for (int k = 1; k < 249; k++) ioctl(fd, UI_SET_KEYBIT, k);
  if (!finish(fd, "Slate Keys", 0x7472)) {
    ::close(fd);
    return -1;
  }
  return fd;
}

bool Uinput::init() {
  pen_ = makePen();
  if (pen_ < 0) return false;
  touch_ = makeTouch();
  keys_ = makeKeys();
  return true;
}

void Uinput::close() {
  std::lock_guard<std::mutex> l(mu_);
  for (int* fd : {&pen_, &touch_, &keys_}) {
    if (*fd >= 0) {
      ioctl(*fd, UI_DEV_DESTROY);
      ::close(*fd);
      *fd = -1;
    }
  }
}

void Uinput::emit(int fd, int type, int code, int value) {
  if (fd < 0) return;
  struct input_event e;
  memset(&e, 0, sizeof e);
  e.type = type;
  e.code = code;
  e.value = value;
  ssize_t r = write(fd, &e, sizeof e);
  (void)r;
}

void Uinput::setArea(const Rect& desktop, const Rect& monitor) {
  std::lock_guard<std::mutex> l(mu_);
  desk_ = desktop;
  mon_ = monitor;
}

// The device covers the whole desktop; the point is placed inside the chosen monitor.
void Uinput::map(float x, float y, int& ox, int& oy) {
  float px = mon_.x + std::min(1.f, std::max(0.f, x)) * mon_.w;
  float py = mon_.y + std::min(1.f, std::max(0.f, y)) * mon_.h;
  ox = (int)std::lround((px - desk_.x) / std::max(1, desk_.w) * kRange);
  oy = (int)std::lround((py - desk_.y) / std::max(1, desk_.h) * kRange);
  ox = std::min(kRange, std::max(0, ox));
  oy = std::min(kRange, std::max(0, oy));
}

void Uinput::pen(const PenState& p) {
  std::lock_guard<std::mutex> l(mu_);
  if (pen_ < 0) return;
  int x, y;
  map(p.x, p.y, x, y);
  bool rubber = p.eraser;
  if (p.inRange) {
    // Switching tool while in range: leave with the old tool first.
    if (prev_.inRange && prev_.eraser != rubber) {
      emit(pen_, EV_KEY, prev_.eraser ? BTN_TOOL_RUBBER : BTN_TOOL_PEN, 0);
      emit(pen_, EV_SYN, SYN_REPORT, 0);
    }
    emit(pen_, EV_ABS, ABS_X, x);
    emit(pen_, EV_ABS, ABS_Y, y);
    emit(pen_, EV_ABS, ABS_PRESSURE, p.contact ? std::max(1, (int)std::lround(p.pressure * 4095)) : 0);
    if (p.tiltX != 127) emit(pen_, EV_ABS, ABS_TILT_X, p.tiltX);
    if (p.tiltY != 127) emit(pen_, EV_ABS, ABS_TILT_Y, p.tiltY);
    emit(pen_, EV_KEY, rubber ? BTN_TOOL_RUBBER : BTN_TOOL_PEN, 1);
    emit(pen_, EV_KEY, BTN_TOUCH, p.contact ? 1 : 0);
    emit(pen_, EV_KEY, BTN_STYLUS, p.barrel ? 1 : 0);
  } else if (prev_.inRange) {
    emit(pen_, EV_ABS, ABS_PRESSURE, 0);
    emit(pen_, EV_KEY, BTN_TOUCH, 0);
    emit(pen_, EV_KEY, BTN_STYLUS, 0);
    emit(pen_, EV_KEY, prev_.eraser ? BTN_TOOL_RUBBER : BTN_TOOL_PEN, 0);
  }
  emit(pen_, EV_SYN, SYN_REPORT, 0);
  prev_ = p;
}

void Uinput::touch(const TouchPoint* pts, int n) {
  std::lock_guard<std::mutex> l(mu_);
  if (touch_ < 0) return;
  bool seen[10] = {};
  for (int i = 0; i < n && i < 10; i++) {
    int slot = i;
    int x, y;
    map(pts[i].x, pts[i].y, x, y);
    emit(touch_, EV_ABS, ABS_MT_SLOT, slot);
    if (!slotOn_[slot]) emit(touch_, EV_ABS, ABS_MT_TRACKING_ID, pts[i].id & 0xFFFF);
    emit(touch_, EV_ABS, ABS_MT_POSITION_X, x);
    emit(touch_, EV_ABS, ABS_MT_POSITION_Y, y);
    if (i == 0) {
      emit(touch_, EV_ABS, ABS_X, x);
      emit(touch_, EV_ABS, ABS_Y, y);
    }
    slotOn_[slot] = true;
    seen[slot] = true;
  }
  for (int s = 0; s < 10; s++) {
    if (slotOn_[s] && !seen[s]) {
      emit(touch_, EV_ABS, ABS_MT_SLOT, s);
      emit(touch_, EV_ABS, ABS_MT_TRACKING_ID, -1);
      slotOn_[s] = false;
    }
  }
  emit(touch_, EV_KEY, BTN_TOUCH, n > 0 ? 1 : 0);
  emit(touch_, EV_KEY, BTN_TOOL_FINGER, n == 1 ? 1 : 0);
  emit(touch_, EV_KEY, BTN_TOOL_DOUBLETAP, n == 2 ? 1 : 0);
  emit(touch_, EV_SYN, SYN_REPORT, 0);
}

// Windows virtual-key codes (what the profiles store) to Linux key codes.
static int linuxKey(int vk) {
  static const int letters[26] = {KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
                                  KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
  static const int digits[10] = {KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
  static const int fkeys[12] = {KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12};
  if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
  if (vk >= '0' && vk <= '9') return digits[vk - '0'];
  if (vk >= 0x70 && vk <= 0x7B) return fkeys[vk - 0x70];
  switch (vk) {
    case 0x20: return KEY_SPACE;
    case 0x09: return KEY_TAB;
    case 0x0D: return KEY_ENTER;
    case 0x1B: return KEY_ESC;
    case 0x2E: return KEY_DELETE;
    case 0x08: return KEY_BACKSPACE;
    case 0x2D: return KEY_INSERT;
    case 0x24: return KEY_HOME;
    case 0x23: return KEY_END;
    case 0x21: return KEY_PAGEUP;
    case 0x22: return KEY_PAGEDOWN;
    case 0x25: return KEY_LEFT;
    case 0x27: return KEY_RIGHT;
    case 0x26: return KEY_UP;
    case 0x28: return KEY_DOWN;
    case 0xDB: return KEY_LEFTBRACE;
    case 0xDD: return KEY_RIGHTBRACE;
    case 0xBD: return KEY_MINUS;
    case 0xBB: return KEY_EQUAL;
    case 0xBC: return KEY_COMMA;
    case 0xBE: return KEY_DOT;
    case 0xBF: return KEY_SLASH;
    case 0xBA: return KEY_SEMICOLON;
    case 0xDE: return KEY_APOSTROPHE;
    case 0xDC: return KEY_BACKSLASH;
    case 0xC0: return KEY_GRAVE;
  }
  return 0;
}

void Uinput::keyEdge(int mods, int vk, bool down) {
  std::lock_guard<std::mutex> l(mu_);
  int k = linuxKey(vk);
  if (keys_ < 0 || !k) return;
  if (down) {
    if (mods & 1) emit(keys_, EV_KEY, KEY_LEFTCTRL, 1);
    if (mods & 2) emit(keys_, EV_KEY, KEY_LEFTSHIFT, 1);
    if (mods & 4) emit(keys_, EV_KEY, KEY_LEFTALT, 1);
    emit(keys_, EV_KEY, k, 1);
  } else {
    emit(keys_, EV_KEY, k, 0);
    if (mods & 4) emit(keys_, EV_KEY, KEY_LEFTALT, 0);
    if (mods & 2) emit(keys_, EV_KEY, KEY_LEFTSHIFT, 0);
    if (mods & 1) emit(keys_, EV_KEY, KEY_LEFTCTRL, 0);
  }
  emit(keys_, EV_SYN, SYN_REPORT, 0);
}

void Uinput::key(int mods, int vk) {
  keyEdge(mods, vk, true);
  keyEdge(mods, vk, false);
}

}  // namespace tp
