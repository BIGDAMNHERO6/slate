// Slate PC core: protocol, networking, pairing, safety timers.
// Platform independent (Windows, Linux, Mac). See PROTOCOL.md.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tp {

static const int kTcpPort = 47821, kUdpPort = 47820, kDiscPort = 47822;

struct PenState {
  bool inRange = false, contact = false, barrel = false, eraser = false;
  float x = 0, y = 0;          // 0..1 across the chosen monitor
  float pressure = 0;          // 0..1
  int tiltX = 127, tiltY = 127; // degrees, 127 = unknown
};

struct TouchPoint {
  int id;
  float x, y;
};

struct PairedTablet {
  std::string id, name, token, date;
};

// Implemented by the platform layer. Input callbacks run on the network thread.
class Platform {
 public:
  virtual ~Platform() {}
  virtual void onPen(const PenState& p) = 0;
  virtual void onTouch(const TouchPoint* pts, int n) = 0;
  virtual void onKey(int mods, int vk) = 0;
  virtual void onButton(int index) = 0;     // tablet shortcut button pressed
  // These must be marshalled to the UI thread by the platform.
  virtual void onStateChanged() = 0;
  virtual void onPairingRequest(const std::string& device, const std::string& code) = 0;
  virtual void onPairingClosed() = 0;
  virtual void onLowBattery(int pct, const std::string& device) = 0;
  virtual void savePaired(const std::vector<PairedTablet>& list) = 0;
  virtual std::string today() = 0;
};

struct Status {
  bool connected = false, reconnecting = false, usb = false;
  std::string device;
  int battery = -1;
  bool charging = false;
  int rttMs = -1;
  bool touchActive = false;
  int touchCount = 0;
  bool penNear = false;
  std::string error;   // string id of a problem to show, or ""
  int errorPort = 0;
  bool background = false;  // tablet app minimized or locked
  bool nodata = false;      // link was up but pen data stopped; reconnecting
  bool penOverTcp = false;  // Wi-Fi pen data had to fall back to the control link
  int64_t lastPenMs = 0;    // when the last pen/touch packet arrived (0 = never)
};

struct ButtonInfo {
  bool enabled = false;
  std::string icon, name;
};

class Server {
 public:
  explicit Server(Platform* p);
  ~Server();

  bool start(const std::string& pcName, const std::string& os);
  void stop();

  // Settings (thread-safe).
  void setWifiAllowed(bool v) { wifiAllowed_ = v; }
  void setUsbAllowed(bool v) { usbAllowed_ = v; }
  void setMonitor(int w, int h, int index);
  void setPaired(const std::vector<PairedTablet>& list);
  std::vector<PairedTablet> paired();
  void removePaired(const std::string& id);

  // Tablet buttons for the current profile (icons shown on the tablet).
  void setButtons(const std::vector<ButtonInfo>& b);

  // Pairing decisions from the UI.
  void answerPairing(bool accept);

  Status status();
  void setError(const std::string& id, int port = 0);

 private:
  struct Conn;
  void loop();
  void accept();
  void readConn(Conn* c);
  void handle(Conn* c, const uint8_t* m, size_t n);
  void handleFast(const uint8_t* m, size_t n, bool fromTcp);
  void sendFrame(Conn* c, const std::vector<uint8_t>& msg);
  void sendRaw(Conn* c, const std::vector<uint8_t>& bytes, int timeoutMs);
  void readHttp(Conn* c);
  void readWebSocket(Conn* c);
  void activate(Conn* c);
  void dropActive(bool reconnecting);
  void closeConn(Conn* c);
  void timers();
  void liftPen();
  void liftTouch();
  void sendMonitor(Conn* c);

  Platform* plat_;
  std::thread th_;
  std::atomic<bool> running_{false};
  std::atomic<bool> wifiAllowed_{true}, usbAllowed_{true};
  intptr_t tcp_ = -1, udp_ = -1, disc_ = -1;
  std::string pcName_, os_;
  std::vector<Conn*> conns_;
  Conn* active_ = nullptr;
  Conn* pending_ = nullptr;     // waiting for pairing confirmation
  int64_t pendingSince_ = 0;
  std::string pendingCode_;
  std::atomic<int> pairAnswer_{-1};
  uint32_t session_ = 0;
  uint32_t lastSeq_ = 0;
  int64_t lastPen_ = 0, lastTouch_ = 0, lastPing_ = 0, lastRecv_ = 0, droppedAt_ = 0;
  PenState pen_;
  bool touchDown_ = false;
  std::mutex mu_;
  Status st_;
  std::vector<PairedTablet> paired_;
  int monW_ = 16, monH_ = 9, monIndex_ = 1;
  bool lowBatteryShown_ = false;
  bool monitorDirty_ = false;
  std::string kickId_;
  uint32_t pendingSession_ = 0;
  std::vector<ButtonInfo> buttons_;
  bool buttonsDirty_ = false;
  void sendButtons(Conn* c);
  void sendAck(Conn* c);
  uint32_t rxCount_ = 0, ackedCount_ = 0;
  int64_t lastAck_ = 0;
  int badSession_ = 0;
  int64_t badSince_ = 0, nodataUntil_ = 0;
};

// ---- strings
std::string fmt(std::string t, std::initializer_list<std::pair<const char*, std::string>> kv);
std::string plural(const std::string& icu, int n, const std::string& locale);

int64_t nowMs();
std::string randomDigits(int n);
std::string randomHex(int n);

}  // namespace tp
