// USB tunnel: runs the bundled adb and keeps `adb reverse tcp:47821 tcp:47821` set for every
// authorised Android device, so the tablet reaches the PC app through the cable.
#pragma once
#include <atomic>
#include <set>
#include <string>
#include <thread>

namespace tp {

class Adb {
 public:
  void start(const std::string& adbPath);   // full path to adb / adb.exe
  void setEnabled(bool on) { enabled_ = on; }
  void stop();
  bool missing() const { return missing_; }

 private:
  void run();
  bool ensureServer();
  bool reverse(const std::string& serial);
  bool runAdb(const char* arg, int timeoutMs);
  std::string exe_;
  std::thread th_;
  std::atomic<bool> running_{false}, enabled_{true}, missing_{false};
  bool startedServer_ = false;
  std::set<std::string> done_, unauthorized_;
};

}  // namespace tp
