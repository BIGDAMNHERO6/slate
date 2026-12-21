#include "inject.h"

#include <ApplicationServices/ApplicationServices.h>

#include <algorithm>
#include <cmath>

namespace tp {

// What the pen looks like to apps: one tablet with one pen (and its eraser end).
static const int kVendor = 0x1209;    // pid.codes open-source vendor id
static const int kDeviceId = 0x7470;  // ties point events to the proximity event
static const int kPointerPen = 1, kPointerEraser = 3;  // NX_TABLET_POINTER_PEN / _ERASER
// Device id, x, y, buttons, tilt x, tilt y, pressure (NX_TABLET_CAPABILITY_* bits).
static const int kCapabilities = 0x0001 | 0x0002 | 0x0004 | 0x0040 | 0x0080 | 0x0100 | 0x0400;
static const CGEventField kScrollPhase = (CGEventField)99;      // kCGScrollWheelEventScrollPhase
static const CGEventField kScrollContinuous = (CGEventField)88;  // kCGScrollWheelEventIsContinuous

#define SRC ((CGEventSourceRef)src_)

MacInput::MacInput() {
  CGEventSourceRef s = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
  // Don't block the real mouse and trackpad for a moment after each pen event.
  if (s) CGEventSourceSetLocalEventsSuppressionInterval(s, 0.0);
  src_ = s;
}

MacInput::~MacInput() {
  release();
  if (src_) CFRelease(SRC);
}

bool MacInput::allowed(bool askNow) {
  if (!askNow) return AXIsProcessTrusted();
  const void* keys[] = {kAXTrustedCheckOptionPrompt};
  const void* vals[] = {kCFBooleanTrue};
  CFDictionaryRef opts = CFDictionaryCreate(nullptr, keys, vals, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  bool ok = AXIsProcessTrustedWithOptions(opts);
  CFRelease(opts);
  return ok;
}

void MacInput::setArea(const Rect& monitor) {
  std::lock_guard<std::mutex> l(mu_);
  mon_ = monitor;
}

void MacInput::proximity(bool enter, bool eraser) {
  CGEventRef e = CGEventCreate(SRC);
  if (!e) return;
  CGEventSetType(e, kCGEventTabletProximity);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventVendorID, kVendor);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventTabletID, 1);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventPointerID, eraser ? 2 : 1);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventDeviceID, kDeviceId);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventSystemTabletID, 1);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventVendorPointerType, 0x0802);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventVendorPointerSerialNumber, 1);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventVendorUniqueID, 1);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventCapabilityMask, kCapabilities);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventPointerType, eraser ? kPointerEraser : kPointerPen);
  CGEventSetIntegerValueField(e, kCGTabletProximityEventEnterProximity, enter ? 1 : 0);
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
  proxIn_ = enter;
  proxEraser_ = eraser;
}

void MacInput::postMouse(int type, double x, double y, int button, const PenState& p) {
  CGEventRef e = CGEventCreateMouseEvent(SRC, (CGEventType)type, CGPointMake(x, y), (CGMouseButton)button);
  if (!e) return;
  double pressure = p.contact ? std::min(1.f, std::max(0.f, p.pressure)) : 0.0;
  CGEventSetIntegerValueField(e, kCGMouseEventSubtype, kCGEventMouseSubtypeTabletPoint);
  CGEventSetDoubleValueField(e, kCGMouseEventPressure, pressure);
  if (type == kCGEventLeftMouseDown || type == kCGEventLeftMouseUp || type == kCGEventRightMouseDown || type == kCGEventRightMouseUp)
    CGEventSetIntegerValueField(e, kCGMouseEventClickState, 1);
  CGEventSetIntegerValueField(e, kCGTabletEventPointX, (int64_t)std::lround(std::min(1.f, std::max(0.f, p.x)) * 65535));
  CGEventSetIntegerValueField(e, kCGTabletEventPointY, (int64_t)std::lround(std::min(1.f, std::max(0.f, p.y)) * 65535));
  CGEventSetIntegerValueField(e, kCGTabletEventPointButtons, (p.contact ? 1 : 0) | (p.barrel ? 2 : 0));
  CGEventSetDoubleValueField(e, kCGTabletEventPointPressure, pressure);
  CGEventSetDoubleValueField(e, kCGTabletEventTiltX, p.tiltX == 127 ? 0.0 : p.tiltX / 90.0);
  CGEventSetDoubleValueField(e, kCGTabletEventTiltY, p.tiltY == 127 ? 0.0 : p.tiltY / 90.0);
  CGEventSetIntegerValueField(e, kCGTabletEventDeviceID, kDeviceId);
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
}

void MacInput::pen(const PenState& p) {
  std::lock_guard<std::mutex> l(mu_);
  double x = mon_.x + std::min(1.f, std::max(0.f, p.x)) * mon_.w;
  double y = mon_.y + std::min(1.f, std::max(0.f, p.y)) * mon_.h;
  if (p.inRange) {
    // Switching between the tip and the eraser: leave with the old tool first.
    if (proxIn_ && proxEraser_ != p.eraser) {
      if (down_) postMouse(kCGEventLeftMouseUp, x, y, kCGMouseButtonLeft, prev_), down_ = false;
      proximity(false, proxEraser_);
    }
    if (!proxIn_) proximity(true, p.eraser);
    if (p.contact && !down_) {
      postMouse(kCGEventLeftMouseDown, x, y, kCGMouseButtonLeft, p);
      down_ = true;
    } else if (p.contact) {
      postMouse(kCGEventLeftMouseDragged, x, y, kCGMouseButtonLeft, p);
    } else if (down_) {
      postMouse(kCGEventLeftMouseUp, x, y, kCGMouseButtonLeft, p);
      down_ = false;
    } else {
      postMouse(rightDown_ ? kCGEventRightMouseDragged : kCGEventMouseMoved, x, y, rightDown_ ? kCGMouseButtonRight : kCGMouseButtonLeft, p);
    }
    // The pen's side button is a right-click (unless the profile maps it to something else).
    if (p.barrel && !rightDown_) {
      postMouse(kCGEventRightMouseDown, x, y, kCGMouseButtonRight, p);
      rightDown_ = true;
    } else if (!p.barrel && rightDown_) {
      postMouse(kCGEventRightMouseUp, x, y, kCGMouseButtonRight, p);
      rightDown_ = false;
    }
  } else {
    PenState up = prev_;
    up.contact = false;
    up.barrel = false;
    double px = mon_.x + std::min(1.f, std::max(0.f, prev_.x)) * mon_.w;
    double py = mon_.y + std::min(1.f, std::max(0.f, prev_.y)) * mon_.h;
    if (down_) postMouse(kCGEventLeftMouseUp, px, py, kCGMouseButtonLeft, up), down_ = false;
    if (rightDown_) postMouse(kCGEventRightMouseUp, px, py, kCGMouseButtonRight, up), rightDown_ = false;
    if (proxIn_) proximity(false, proxEraser_);
  }
  prev_ = p;
}

// ---------------------------------------------------------------- touch: two-finger pan and pinch-zoom

void MacInput::scroll(double dx, double dy, int phase) {
  CGEventRef e = CGEventCreateScrollWheelEvent(SRC, kCGScrollEventUnitPixel, 2, (int32_t)dy, (int32_t)dx);
  if (!e) return;
  CGEventSetIntegerValueField(e, kScrollContinuous, 1);
  CGEventSetIntegerValueField(e, kScrollPhase, phase);  // 1 began, 2 changed, 4 ended
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
}

static void postKey(CGEventSourceRef src, int mods, int code, bool down) {
  CGEventRef e = CGEventCreateKeyboardEvent(src, (CGKeyCode)code, down);
  if (!e) return;
  CGEventFlags f = 0;
  if (mods & 1) f |= kCGEventFlagMaskCommand;  // Ctrl+Z on Windows is Cmd+Z on Mac
  if (mods & 2) f |= kCGEventFlagMaskShift;
  if (mods & 4) f |= kCGEventFlagMaskAlternate;
  CGEventSetFlags(e, f);
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
}

void MacInput::touch(const TouchPoint* pts, int n) {
  std::lock_guard<std::mutex> l(mu_);
  if (n >= 2) {
    double cx = (pts[0].x + pts[1].x) / 2 * mon_.w, cy = (pts[0].y + pts[1].y) / 2 * mon_.h;
    double dist = std::hypot((pts[1].x - pts[0].x) * mon_.w, (pts[1].y - pts[0].y) * mon_.h);
    if (!gest_) {
      gest_ = true;
      gx_ = cx, gy_ = cy, gZoomBase_ = gDist_ = std::max(1.0, dist);
      accX_ = accY_ = 0;
      scroll(0, 0, 1);
      return;
    }
    // Pan: the canvas follows the fingers.
    accX_ += cx - gx_;
    accY_ += cy - gy_;
    gx_ = cx, gy_ = cy;
    int sx = (int)accX_, sy = (int)accY_;
    if (sx || sy) {
      scroll(sx, sy, 2);
      accX_ -= sx;
      accY_ -= sy;
    }
    // Pinch: one zoom step (Cmd + or Cmd -) for every 20% change in finger distance.
    double ratio = dist / gZoomBase_;
    if (ratio > 1.2 || ratio < 1 / 1.2) {
      int code = ratio > 1 ? 0x18 /* = */ : 0x1B /* - */;
      postKey(SRC, 1, code, true);
      postKey(SRC, 1, code, false);
      gZoomBase_ = std::max(1.0, dist);
    }
  } else if (gest_) {
    scroll(0, 0, 4);
    gest_ = false;
  }
}

// ---------------------------------------------------------------- keys

// Windows virtual-key codes (what the profiles store) to Mac key codes (US layout positions).
static int macKey(int vk) {
  static const int letters[26] = {0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
                                  0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06};
  static const int digits[10] = {0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19};
  static const int fkeys[12] = {0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D, 0x67, 0x6F};
  if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
  if (vk >= '0' && vk <= '9') return digits[vk - '0'];
  if (vk >= 0x70 && vk <= 0x7B) return fkeys[vk - 0x70];
  switch (vk) {
    case 0x20: return 0x31;  // space
    case 0x09: return 0x30;  // tab
    case 0x0D: return 0x24;  // return
    case 0x1B: return 0x35;  // escape
    case 0x2E: return 0x75;  // forward delete
    case 0x08: return 0x33;  // delete (backspace)
    case 0x2D: return 0x72;  // insert -> help
    case 0x24: return 0x73;  // home
    case 0x23: return 0x77;  // end
    case 0x21: return 0x74;  // page up
    case 0x22: return 0x79;  // page down
    case 0x25: return 0x7B;  // left
    case 0x27: return 0x7C;  // right
    case 0x26: return 0x7E;  // up
    case 0x28: return 0x7D;  // down
    case 0xDB: return 0x21;  // [
    case 0xDD: return 0x1E;  // ]
    case 0xBD: return 0x1B;  // -
    case 0xBB: return 0x18;  // =
    case 0xBC: return 0x2B;  // ,
    case 0xBE: return 0x2F;  // .
    case 0xBF: return 0x2C;  // /
    case 0xBA: return 0x29;  // ;
    case 0xDE: return 0x27;  // '
    case 0xDC: return 0x2A;  // backslash
    case 0xC0: return 0x32;  // `
  }
  return -1;
}

void MacInput::keyEdge(int mods, int vk, bool down) {
  std::lock_guard<std::mutex> l(mu_);
  int code = macKey(vk);
  if (code >= 0) postKey(SRC, mods, code, down);
}

void MacInput::key(int mods, int vk) {
  keyEdge(mods, vk, true);
  keyEdge(mods, vk, false);
}

void MacInput::release() {
  PenState out;
  out.inRange = false;
  pen(out);
  std::lock_guard<std::mutex> l(mu_);
  if (gest_) scroll(0, 0, 4), gest_ = false;
}

}  // namespace tp
