// Windows helpers shared by the app: strings, settings, monitors, injection, adb.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "../common/core.h"
#include "../common/profiles.h"
#include "../common/strings_gen.h"

// ---------------------------------------------------------------- text
std::wstring W(const std::string& s);
std::string U8(const std::wstring& s);

struct Lang {
  int index = 0;           // into str::kLocales
  std::string tag() const { return str::kLocales[index]; }
};
extern Lang gLang;
std::string S8(str::Id id);
std::wstring S(str::Id id);
int systemLocaleIndex();

// ---------------------------------------------------------------- settings
// Where settings, profiles and the log live: %APPDATA%\\Slate, or .\\Data in a portable copy.
std::wstring dataDir();

struct Settings {
  std::wstring monitor;     // device name, "" = main
  bool wifi = true, usb = true;
  std::string lang;         // "" = system
  bool firstCloseShown = false;
  std::string appearance = "system";  // system | light | dark
  bool initialized = false;
  bool customArea = false;  // pen maps to `area` instead of the whole monitor
  tp::Area area;            // desktop pixels
  bool updateCheck = true;  // check itch.io and GitHub for a new version at startup
  std::vector<tp::PairedTablet> paired;
  void load();
  void save();
};
bool getStartup();
void setStartup(bool on);

// ---------------------------------------------------------------- monitors
struct Monitor {
  std::wstring device;
  RECT rc;
  bool primary;
  int number;
};
std::vector<Monitor> listMonitors();
Monitor pickMonitor(const std::wstring& device);

// ---------------------------------------------------------------- injection
class Injector {
 public:
  bool init();               // false = this Windows can't create a synthetic pen
  bool available() const { return pen_ != nullptr; }
  void setMonitor(const RECT& r);
  void pen(const tp::PenState& p);
  void touch(const tp::TouchPoint* pts, int n);
  void key(int mods, int vk);                    // full tap
  void keyEdge(int mods, int vk, bool down);     // press or release (held shortcuts)

 private:
  POINT map(float x, float y);
  void injectPen(POINTER_FLAGS flags, POINTER_BUTTON_CHANGE_TYPE change, const tp::PenState& p, POINT pt);
  HANDLE pen_ = nullptr, touch_ = nullptr;
  std::mutex mu_;
  RECT mon_{0, 0, 1920, 1080};
  tp::PenState prev_;
  POINT prevPt_{0, 0};
  std::map<int, POINT> touches_;   // id -> last point
  std::map<int, int> slots_;       // id -> pointer slot
};

