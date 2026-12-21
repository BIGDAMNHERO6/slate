#include "adb.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core.h"
#include "profiles.h"

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
typedef SOCKET sock_t;
#define BADSOCK INVALID_SOCKET
#define CLOSES closesocket
static void sleepMs(int ms) { Sleep(ms); }
static bool fileExists(const std::string& p) {
  int n = MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, &w[0], n);
  return GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES;
}
static bool timedOut() { return WSAGetLastError() == WSAETIMEDOUT; }
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
typedef int sock_t;
#define BADSOCK (-1)
#define CLOSES close
static void sleepMs(int ms) { usleep(ms * 1000); }
static bool fileExists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
static bool timedOut() { return errno == EAGAIN || errno == EWOULDBLOCK; }
#endif

namespace tp {

static sock_t adbConnect() {
  sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(5037);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(s, (sockaddr*)&a, sizeof a) != 0) {
    CLOSES(s);
    return BADSOCK;
  }
#ifdef _WIN32
  DWORD to = 5000;
#else
  timeval to{5, 0};
#endif
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
  return s;
}

static bool recvAll(sock_t s, char* buf, int n) {
  int got = 0;
  while (got < n) {
    int r = recv(s, buf + got, n - got, 0);
    if (r <= 0) return false;
    got += r;
  }
  return true;
}

static bool request(sock_t s, const std::string& req) {
  char hdr[5];
  snprintf(hdr, sizeof hdr, "%04x", (unsigned)req.size());
  std::string m = std::string(hdr) + req;
  if (send(s, m.data(), (int)m.size(), 0) != (int)m.size()) return false;
  char st[4];
  if (!recvAll(s, st, 4)) return false;
  return memcmp(st, "OKAY", 4) == 0;
}

void Adb::start(const std::string& adbPath) {
  exe_ = adbPath;
  if (!fileExists(exe_)) {
    missing_ = true;
    Log::get().pc("USB tool (adb) not found at " + exe_);
    return;
  }
  running_ = true;
  th_ = std::thread([this] { run(); });
}

bool Adb::runAdb(const char* arg, int timeoutMs) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, exe_.c_str(), -1, nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, exe_.c_str(), -1, &w[0], n);
  w.resize(wcslen(w.c_str()));
  std::wstring cmd = L"\"" + w + L"\" ";
  for (const char* p = arg; *p; p++) cmd += (wchar_t)*p;
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
  WaitForSingleObject(pi.hProcess, timeoutMs);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return true;
#else
  pid_t pid = fork();
  if (pid == 0) {
    setsid();
    freopen("/dev/null", "w", stdout);
    freopen("/dev/null", "w", stderr);
    execl(exe_.c_str(), exe_.c_str(), arg, (char*)nullptr);
    _exit(127);
  }
  if (pid < 0) return false;
  for (int waited = 0; waited < timeoutMs; waited += 50) {
    int st;
    if (waitpid(pid, &st, WNOHANG) == pid) return true;
    sleepMs(50);
  }
  return true;
#endif
}

void Adb::stop() {
  running_ = false;
  if (th_.joinable()) th_.detach();
  if (startedServer_) runAdb("kill-server", 0);  // don't wait for it; quitting must be instant
}

bool Adb::ensureServer() {
  sock_t s = adbConnect();
  if (s != BADSOCK) {
    CLOSES(s);
    return true;
  }
  Log::get().pc("Starting the USB tool (adb)");
  if (!runAdb("start-server", 15000)) return false;
  startedServer_ = true;
  for (int i = 0; i < 20; i++) {
    s = adbConnect();
    if (s != BADSOCK) {
      CLOSES(s);
      return true;
    }
    sleepMs(250);
  }
  Log::get().pc("The USB tool (adb) did not start");
  return false;
}

bool Adb::reverse(const std::string& serial) {
  sock_t s = adbConnect();
  if (s == BADSOCK) return false;
  bool ok = request(s, "host:transport:" + serial) &&
            request(s, "reverse:forward:tcp:" + std::to_string(kTcpPort) + ";tcp:" + std::to_string(kTcpPort));
  CLOSES(s);
  return ok;
}

void Adb::run() {
  while (running_) {
    if (!enabled_) {
      sleepMs(500);
      continue;
    }
    if (!ensureServer()) {
      sleepMs(3000);
      continue;
    }
    sock_t s = adbConnect();
    if (s == BADSOCK || !request(s, "host:track-devices")) {
      if (s != BADSOCK) CLOSES(s);
      sleepMs(2000);
      continue;
    }
#ifdef _WIN32
    DWORD to = 1000;
#else
    timeval to{1, 0};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to);
    done_.clear();
    while (running_ && enabled_) {
      char lenbuf[5] = {0};
      int r = recv(s, lenbuf, 4, MSG_PEEK);
      if (r <= 0) {
        if (r < 0 && timedOut()) continue;
        break;
      }
      if (!recvAll(s, lenbuf, 4)) break;
      int len = (int)strtol(lenbuf, nullptr, 16);
      std::string list(len, 0);
      if (len > 0 && !recvAll(s, &list[0], len)) break;
      std::set<std::string> present;
      size_t pos = 0;
      while (pos < list.size()) {
        size_t nl = list.find('\n', pos);
        std::string line = list.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? list.size() : nl + 1;
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string serial = line.substr(0, tab), state = line.substr(tab + 1);
        if (state == "unauthorized" && !unauthorized_.count(serial)) {
          unauthorized_.insert(serial);
          Log::get().pc("Tablet on USB is waiting for you to tap Allow on it");
        }
        if (state != "device") continue;
        present.insert(serial);
        if (!done_.count(serial)) {
          bool ok = false;
          for (int attempt = 0; attempt < 5 && !(ok = reverse(serial)); attempt++) sleepMs(400);
          Log::get().pc(ok ? "USB tunnel ready" : "Could not set up the USB tunnel");
          done_.insert(serial);
        }
      }
      for (auto it = done_.begin(); it != done_.end();) {
        if (!present.count(*it)) {
          Log::get().pc("USB device unplugged");
          it = done_.erase(it);
        } else {
          ++it;
        }
      }
    }
    CLOSES(s);
    sleepMs(1000);
  }
}

}  // namespace tp
