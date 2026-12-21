// Per-app pen profiles, the pressure curve, pen-button mapping, and the shared log.
#pragma once
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"

namespace tp {

// ---------------------------------------------------------------- pressure curve
// One smooth monotone curve through three points (Min, middle, Max), like Xencelabs' editor.
// Below Min the output is 0 (no ink); above Max it stays at Max's output.
// A smooth curve through 2 to 8 points (like Photoshop's Curves): a natural cubic spline,
// flat before the first point and after the last, output kept between 0 and 1.
struct Curve {
  static const int kMaxPoints = 8;
  std::vector<std::pair<float, float>> pts{{0.f, 0.f}, {1.f, 1.f}};
  float eval(float x) const;
  // Soft (-1) .. Heavy (+1): how far the curve bows away from straight.
  float feel() const;
  // Bends the curve; keeps the points, adds a middle one if there is none.
  void setFeel(float v);
  // Sorted by x, inside 0..1, at least 0.03 apart, 2..8 points.
  void clampPoints();
};

// ---------------------------------------------------------------- profiles
struct Slot {
  bool enabled = false;
  std::string icon, name, keyLabel;
  int mods = 0, vk = 0;
  bool empty() const { return vk == 0 || icon.empty(); }
};

enum PenMode { PEN_RIGHT = 0, PEN_ERASER = 1, PEN_SHORTCUT = 2, PEN_OFF = 3 };

struct Profile {
  std::string name;   // display name
  std::string exe;    // lower-case program file name ("photoshop.exe"); "" = Global
  std::string path;   // full program path (for its icon)
  Curve curve;
  int penMode = PEN_RIGHT;
  int penMods = 0, penVk = 0x20;
  std::string penKeyLabel = "Space";
  Slot slots[5];
};

class ProfileStore {
 public:
  ProfileStore();
  std::vector<Profile> list;  // [0] is Global
  bool load(const std::string& path);
  bool save(const std::string& path) const;
  int match(const std::string& exeLower) const;  // index, 0 if none
  static Profile defaults(const std::string& name, const std::string& exe);
};

// ---------------------------------------------------------------- pen mapping
// Applies the active profile: pressure curve + what the pen's side button does.
class PenMapper {
 public:
  std::function<void(int mods, int vk, bool down)> sendKey;
  void setProfile(const Profile& p);
  PenState map(const PenState& raw);
  void release();

 private:
  std::mutex mu_;
  Profile prof_;
  bool keyHeld_ = false;
  int heldMods_ = 0, heldVk_ = 0;
};

// ---------------------------------------------------------------- log
struct LogLine {
  std::string time, source, text;  // source: "PC" or "Tablet"
};

class Log {
 public:
  static Log& get();
  void add(const std::string& source, const std::string& text);
  void pc(const std::string& text) { add("PC", text); }
  std::vector<LogLine> snapshot();
  void clear();
  std::string asText();
  void setFile(const std::string& path, const std::string& sessionTitle);
  void crash(const char* text);  // safe to call while crashing
  std::function<void()> onChange;  // called from any thread

 private:
  std::mutex mu_;
  std::deque<LogLine> lines_;
  std::string file_;
};

FILE* openUtf8(const std::string& path, const char* mode);
std::string keyLabel(int mods, const std::string& key, const char* ctrl, const char* shift, const char* alt);

}  // namespace tp
