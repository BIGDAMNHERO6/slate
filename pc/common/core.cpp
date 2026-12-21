#include "core.h"
#include "profiles.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <random>

#include "web_gen.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define CLOSESOCK closesocket
static void setNonBlocking(intptr_t s) { u_long one = 1; ioctlsocket((SOCKET)s, FIONBIO, &one); }
static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSESOCK close
#define INVALID_SOCKET (-1)
static void setNonBlocking(intptr_t s) { fcntl((int)s, F_SETFL, fcntl((int)s, F_GETFL) | O_NONBLOCK); }
static bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK; }
#endif

namespace tp {

enum : uint8_t {
  HELLO = 1, WELCOME = 2, PAIR_RESULT = 3, MONITOR = 4,
  PEN = 10, TOUCH = 11, KEY = 12, STATUS = 13, PING = 14, PONG = 15,
  ACK = 16, PROBE = 17, PROBE_OK = 18, FLAGS = 19,
  DISCOVER = 20, DISCOVER_REPLY = 21,
  LOG = 30, BUTTONS = 31, BUTTON = 32
};

int64_t nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static std::mt19937_64& rng() {
  static std::mt19937_64 r((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^ (uint64_t)(uintptr_t)&r);
  return r;
}

std::string randomDigits(int n) {
  std::string s;
  for (int i = 0; i < n; i++) s += char('0' + rng()() % 10);
  return s;
}

std::string randomHex(int n) {
  static const char* h = "0123456789abcdef";
  std::string s;
  for (int i = 0; i < n; i++) s += h[rng()() % 16];
  return s;
}

std::string fmt(std::string t, std::initializer_list<std::pair<const char*, std::string>> kv) {
  for (auto& p : kv) {
    std::string key = std::string("{") + p.first + "}";
    size_t pos = 0;
    while ((pos = t.find(key, pos)) != std::string::npos) {
      t.replace(pos, key.size(), p.second);
      pos += p.second.size();
    }
  }
  return t;
}

// Minimal ICU plural support: "{n, plural, one {# x} few {...} many {...} other {# xs}}"
static std::string category(int n, const std::string& loc) {
  std::string l = loc.substr(0, 2);
  if (l == "ja" || l == "zh" || l == "ko") return "other";
  if (l == "ru") {
    int m10 = n % 10, m100 = n % 100;
    if (m10 == 1 && m100 != 11) return "one";
    if (m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14)) return "few";
    return "many";
  }
  if (l == "fr") return (n == 0 || n == 1) ? "one" : "other";
  return n == 1 ? "one" : "other";
}

std::string plural(const std::string& icu, int n, const std::string& locale) {
  size_t p = icu.find("plural,");
  if (p == std::string::npos) return icu;
  std::map<std::string, std::string> forms;
  size_t i = p + 7;
  while (i < icu.size()) {
    while (i < icu.size() && (icu[i] == ' ')) i++;
    size_t b = icu.find('{', i);
    if (b == std::string::npos) break;
    std::string key = icu.substr(i, b - i);
    while (!key.empty() && key.back() == ' ') key.pop_back();
    int depth = 1;
    size_t e = b + 1;
    while (e < icu.size() && depth) {
      if (icu[e] == '{') depth++;
      else if (icu[e] == '}') depth--;
      if (depth) e++;
    }
    forms[key] = icu.substr(b + 1, e - b - 1);
    i = e + 1;
    if (i < icu.size() && icu[i] == '}') break;
  }
  std::string cat = category(n, locale);
  std::string f = forms.count(cat) ? forms[cat] : forms["other"];
  std::string out;
  for (char ch : f) {
    if (ch == '#') out += std::to_string(n);
    else out += ch;
  }
  return out;
}

// ------------------------------------------------------------------ byte helpers

namespace {
struct W {
  std::vector<uint8_t> b;
  explicit W(uint8_t t) { b.push_back(t); }
  W& u8(int v) { b.push_back((uint8_t)v); return *this; }
  W& u16(int v) { b.push_back(v & 0xFF); b.push_back((v >> 8) & 0xFF); return *this; }
  W& u32(uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xFF); return *this; }
  W& str(const std::string& s) { u16((int)s.size()); b.insert(b.end(), s.begin(), s.end()); return *this; }
};
struct R {
  const uint8_t* p; size_t n, i = 0; bool bad = false;
  R(const uint8_t* d, size_t len) : p(d), n(len) {}
  bool need(size_t k) { if (i + k > n) { bad = true; return false; } return true; }
  int u8() { return need(1) ? p[i++] : 0; }
  int i8() { return (int8_t)u8(); }
  int u16() { if (!need(2)) return 0; int v = p[i] | (p[i + 1] << 8); i += 2; return v; }
  uint32_t u32() { if (!need(4)) return 0; uint32_t v = p[i] | (p[i + 1] << 8) | (p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24); i += 4; return v; }
  std::string str() { int k = u16(); if (!need(k)) return ""; std::string s((const char*)p + i, k); i += k; return s; }
};
}  // namespace

struct Server::Conn {
  intptr_t fd = -1;
  int kind = 0;       // 0 not known yet, 1 Slate app (length-prefixed), 2 iPad page (WebSocket), 3 web request
  bool usb = false;
  uint32_t ip = 0;
  std::vector<uint8_t> buf;
  std::string id, name;
  bool hello = false;
  bool dead = false;
};

Server::Server(Platform* p) : plat_(p) {}

Server::~Server() { stop(); }

static intptr_t makeUdp(int port, bool broadcast) {
  intptr_t s = (intptr_t)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == (intptr_t)INVALID_SOCKET) return -1;
  int one = 1;
  setsockopt((int)s, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
  if (broadcast) setsockopt((int)s, SOL_SOCKET, SO_BROADCAST, (const char*)&one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind((int)s, (sockaddr*)&a, sizeof a) != 0) { CLOSESOCK((int)s); return -1; }
  setNonBlocking(s);
#ifdef _WIN32
  // Stop ICMP "port unreachable" replies from breaking the UDP socket.
  DWORD off = 0, ret = 0;
  WSAIoctl((SOCKET)s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &ret, nullptr, nullptr);
#endif
  return s;
}

bool Server::start(const std::string& pcName, const std::string& os) {
  pcName_ = pcName;
  os_ = os;
#ifdef _WIN32
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
#endif
  tcp_ = (intptr_t)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  int one = 1;
#ifndef _WIN32
  setsockopt((int)tcp_, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(kTcpPort);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  bool ok = bind((int)tcp_, (sockaddr*)&a, sizeof a) == 0 && listen((int)tcp_, 8) == 0;
  if (!ok) {
    setError("err.port", kTcpPort);
    CLOSESOCK((int)tcp_);
    tcp_ = -1;
  } else {
    setNonBlocking(tcp_);
  }
  udp_ = makeUdp(kUdpPort, false);
  disc_ = makeUdp(kDiscPort, true);
  if (udp_ < 0) setError("err.port", kUdpPort);
  if (disc_ < 0) setError("err.port", kDiscPort);
  (void)one;
  running_ = true;
  th_ = std::thread([this] { loop(); });
  return ok;
}

void Server::stop() {
  if (!running_) return;
  running_ = false;
  if (th_.joinable()) th_.join();
  for (Conn* c : conns_) { CLOSESOCK((int)c->fd); delete c; }
  conns_.clear();
  if (tcp_ >= 0) CLOSESOCK((int)tcp_);
  if (udp_ >= 0) CLOSESOCK((int)udp_);
  if (disc_ >= 0) CLOSESOCK((int)disc_);
  tcp_ = udp_ = disc_ = -1;
}

void Server::setError(const std::string& id, int port) {
  Log::get().pc("Problem: " + id + (port ? " (port " + std::to_string(port) + ")" : std::string()));
  std::lock_guard<std::mutex> l(mu_);
  st_.error = id;
  st_.errorPort = port;
}

Status Server::status() {
  std::lock_guard<std::mutex> l(mu_);
  return st_;
}

void Server::setMonitor(int w, int h, int index) {
  std::lock_guard<std::mutex> l(mu_);
  monW_ = w;
  monH_ = h;
  monIndex_ = index;
  monitorDirty_ = true;
}

void Server::setPaired(const std::vector<PairedTablet>& list) {
  std::lock_guard<std::mutex> l(mu_);
  paired_ = list;
}

std::vector<PairedTablet> Server::paired() {
  std::lock_guard<std::mutex> l(mu_);
  return paired_;
}

void Server::removePaired(const std::string& id) {
  std::vector<PairedTablet> copy;
  {
    std::lock_guard<std::mutex> l(mu_);
    for (size_t i = 0; i < paired_.size(); i++)
      if (paired_[i].id == id) { paired_.erase(paired_.begin() + i); break; }
    copy = paired_;
    kickId_ = id;
  }
  plat_->savePaired(copy);
}

void Server::answerPairing(bool accept) { pairAnswer_ = accept ? 1 : 0; }

void Server::setButtons(const std::vector<ButtonInfo>& b) {
  std::lock_guard<std::mutex> l(mu_);
  buttons_ = b;
  buttonsDirty_ = true;
}

void Server::sendButtons(Conn* c) {
  std::vector<ButtonInfo> b;
  {
    std::lock_guard<std::mutex> l(mu_);
    b = buttons_;
  }
  if (b.empty()) return;
  W w(BUTTONS);
  w.u8((int)b.size());
  for (auto& x : b) w.u8(x.enabled ? 1 : 0).str(x.icon).str(x.name);
  sendFrame(c, w.b);
}

void Server::sendAck(Conn* c) {
  W w(ACK);
  w.u32(lastSeq_).u32(rxCount_);
  sendFrame(c, w.b);
  ackedCount_ = rxCount_;
  lastAck_ = nowMs();
}

// ------------------------------------------------------------------ main loop

void Server::loop() {
  uint8_t buf[2048];
  while (running_) {
    fd_set rs;
    FD_ZERO(&rs);
    intptr_t maxfd = 0;
    auto add = [&](intptr_t s) { if (s >= 0) { FD_SET((unsigned)s, &rs); if (s > maxfd) maxfd = s; } };
    add(tcp_);
    add(udp_);
    add(disc_);
    for (Conn* c : conns_) add(c->fd);
    timeval tv{0, 10000};
    int n = select((int)maxfd + 1, &rs, nullptr, nullptr, &tv);
    if (n > 0) {
      if (tcp_ >= 0 && FD_ISSET((unsigned)tcp_, &rs)) accept();
      if (udp_ >= 0 && FD_ISSET((unsigned)udp_, &rs)) {
        for (;;) {
          sockaddr_in from{};
          socklen_t fl = sizeof from;
          int r = recvfrom((int)udp_, (char*)buf, sizeof buf, 0, (sockaddr*)&from, &fl);
          if (r <= 0) break;
          if (!active_ || active_->usb || from.sin_addr.s_addr != active_->ip) continue;
          if (r >= 9 && buf[0] == PROBE) {
            R pr(buf + 1, r - 1);
            uint32_t sess = pr.u32(), nonce = pr.u32();
            if (sess == session_) {
              W w(PROBE_OK);
              w.u32(nonce);
              sendFrame(active_, w.b);
              Log::get().pc("Wi-Fi pen path checked: OK");
            }
            continue;
          }
          handleFast(buf, r, false);
        }
      }
      if (disc_ >= 0 && FD_ISSET((unsigned)disc_, &rs)) {
        for (;;) {
          sockaddr_in from{};
          socklen_t fl = sizeof from;
          int r = recvfrom((int)disc_, (char*)buf, sizeof buf, 0, (sockaddr*)&from, &fl);
          if (r <= 0) break;
          if (r >= 5 && buf[0] == DISCOVER && memcmp(buf + 1, "TPD1", 4) == 0 && wifiAllowed_) {
            W w(DISCOVER_REPLY);
            w.b.insert(w.b.end(), {'T', 'P', 'R', '1'});
            w.str(pcName_).str(os_).u16(kTcpPort);
            sendto((int)disc_, (const char*)w.b.data(), (int)w.b.size(), 0, (sockaddr*)&from, fl);
          }
        }
      }
      for (size_t i = 0; i < conns_.size(); i++)
        if (FD_ISSET((unsigned)conns_[i]->fd, &rs)) readConn(conns_[i]);
    }
    timers();
    // reap dead connections
    for (size_t i = 0; i < conns_.size();) {
      if (conns_[i]->dead) closeConn(conns_[i]);
      else i++;
    }
  }
}

void Server::accept() {
  for (;;) {
    sockaddr_in from{};
    socklen_t fl = sizeof from;
    intptr_t s = (intptr_t)::accept((int)tcp_, (sockaddr*)&from, &fl);
    if (s == (intptr_t)INVALID_SOCKET || s < 0) return;
    bool loop = (ntohl(from.sin_addr.s_addr) >> 24) == 127;
    if (loop && !usbAllowed_) { CLOSESOCK((int)s); continue; }
    setNonBlocking(s);
    int one = 1;
    setsockopt((int)s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
    Conn* c = new Conn();
    c->fd = s;
    c->usb = loop;
    c->ip = from.sin_addr.s_addr;
    conns_.push_back(c);
  }
}

void Server::readConn(Conn* c) {
  uint8_t tmp[4096];
  for (;;) {
    int r = recv((int)c->fd, (char*)tmp, sizeof tmp, 0);
    if (r == 0) { c->dead = true; break; }
    if (r < 0) {
      if (!wouldBlock()) c->dead = true;
      break;
    }
    c->buf.insert(c->buf.end(), tmp, tmp + r);
  }
  if (c->kind == 0 && c->buf.size() >= 4) c->kind = memcmp(c->buf.data(), "GET ", 4) == 0 ? 3 : 1;
  if (c->kind == 3) {
    readHttp(c);
    if (c->kind != 2) return;
  }
  if (c->kind == 2) {
    readWebSocket(c);
    return;
  }
  if (c->kind != 1) return;
  size_t off = 0;
  while (c->buf.size() - off >= 2) {
    size_t len = c->buf[off] | (c->buf[off + 1] << 8);
    if (len == 0 || len > 8192) { c->dead = true; break; }
    if (c->buf.size() - off - 2 < len) break;
    handle(c, c->buf.data() + off + 2, len);
    off += 2 + len;
  }
  c->buf.erase(c->buf.begin(), c->buf.begin() + off);
}

void Server::sendFrame(Conn* c, const std::vector<uint8_t>& msg) {
  std::vector<uint8_t> f;
  f.reserve(msg.size() + 4);
  if (c->kind == 2) {
    // WebSocket: one binary frame per message (server frames are not masked).
    f.push_back(0x82);
    if (msg.size() < 126) {
      f.push_back((uint8_t)msg.size());
    } else {
      f.push_back(126);
      f.push_back((msg.size() >> 8) & 0xFF);
      f.push_back(msg.size() & 0xFF);
    }
  } else {
    f.push_back(msg.size() & 0xFF);
    f.push_back((msg.size() >> 8) & 0xFF);
  }
  f.insert(f.end(), msg.begin(), msg.end());
  sendRaw(c, f, 200);
}

void Server::sendRaw(Conn* c, const std::vector<uint8_t>& f, int timeoutMs) {
  size_t sent = 0;
  int64_t until = nowMs() + timeoutMs;
  while (sent < f.size() && nowMs() < until) {
    int r = send((int)c->fd, (const char*)f.data() + sent, (int)(f.size() - sent), 0);
    if (r > 0) sent += r;
    else if (r < 0 && !wouldBlock()) { c->dead = true; return; }
  }
}

// ------------------------------------------------------------------ iPad page (web)
// The PC app serves the iPad page on the same TCP port, then the page talks the same protocol over a
// WebSocket. A page is always treated as a Wi-Fi tablet (pairing needed), even from this PC itself.

namespace {
uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

std::string sha1(const std::string& in) {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  std::string m = in;
  uint64_t bits = (uint64_t)in.size() * 8;
  m += (char)0x80;
  while (m.size() % 64 != 56) m += (char)0;
  for (int i = 7; i >= 0; i--) m += (char)((bits >> (8 * i)) & 0xFF);
  for (size_t off = 0; off < m.size(); off += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
      w[i] = ((uint32_t)(uint8_t)m[off + 4 * i] << 24) | ((uint32_t)(uint8_t)m[off + 4 * i + 1] << 16) |
             ((uint32_t)(uint8_t)m[off + 4 * i + 2] << 8) | (uint32_t)(uint8_t)m[off + 4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      uint32_t f, k;
      if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
      else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
      else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
      else f = b ^ c ^ d, k = 0xCA62C1D6;
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d, d = c, c = rol(b, 30), b = a, a = t;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
  }
  std::string out;
  for (int i = 0; i < 5; i++)
    for (int j = 3; j >= 0; j--) out += (char)((h[i] >> (8 * j)) & 0xFF);
  return out;
}

std::string base64(const std::string& in) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    uint32_t v = ((uint8_t)in[i] << 16) | ((uint8_t)in[i + 1] << 8) | (uint8_t)in[i + 2];
    out += t[v >> 18], out += t[(v >> 12) & 63], out += t[(v >> 6) & 63], out += t[v & 63];
  }
  if (i + 1 == in.size()) {
    uint32_t v = (uint8_t)in[i] << 16;
    out += t[v >> 18], out += t[(v >> 12) & 63], out += "==";
  } else if (i + 2 == in.size()) {
    uint32_t v = ((uint8_t)in[i] << 16) | ((uint8_t)in[i + 1] << 8);
    out += t[v >> 18], out += t[(v >> 12) & 63], out += t[(v >> 6) & 63], out += '=';
  }
  return out;
}

std::string header(const std::string& req, const char* name) {
  std::string lower = req;
  for (auto& ch : lower) ch = (char)tolower((unsigned char)ch);
  std::string key = std::string("\r\n") + name + ":";
  size_t p = lower.find(key);
  if (p == std::string::npos) return "";
  p += key.size();
  size_t e = req.find("\r\n", p);
  std::string v = req.substr(p, e == std::string::npos ? std::string::npos : e - p);
  while (!v.empty() && (v[0] == ' ' || v[0] == '\t')) v.erase(0, 1);
  while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
  return v;
}
}  // namespace

void Server::readHttp(Conn* c) {
  std::string data(c->buf.begin(), c->buf.end());
  size_t end = data.find("\r\n\r\n");
  if (end == std::string::npos) {
    if (data.size() > 8192) c->dead = true;
    return;
  }
  std::string req = data.substr(0, end + 2);
  c->buf.erase(c->buf.begin(), c->buf.begin() + end + 4);
  size_t sp = req.find(' ', 4);
  std::string path = req.substr(4, sp == std::string::npos ? std::string::npos : sp - 4);
  size_t q = path.find('?');
  if (q != std::string::npos) path = path.substr(0, q);
  std::string lowerUpgrade = header(req, "upgrade");
  for (auto& ch : lowerUpgrade) ch = (char)tolower((unsigned char)ch);
  if (lowerUpgrade == "websocket") {
    std::string key = header(req, "sec-websocket-key"), origin = header(req, "origin"), host = header(req, "host");
    // Only Slate's own page (served from this PC) may connect.
    if (key.empty() || host.empty() || origin != "http://" + host) {
      Log::get().pc("Refused a web connection from another site (" + origin + ")");
      std::string r = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      sendRaw(c, std::vector<uint8_t>(r.begin(), r.end()), 1000);
      c->dead = true;
      return;
    }
    std::string accept = base64(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
    std::string r = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + "\r\n\r\n";
    sendRaw(c, std::vector<uint8_t>(r.begin(), r.end()), 1000);
    c->kind = 2;
    c->usb = false;  // a web page always pairs, even when it runs on this PC
    return;
  }
  if (path == "/") path = "/index.html";
  const web::File* f = nullptr;
  for (const auto& w : web::kFiles)
    if (path == w.path) f = &w;
  std::string head;
  if (!f) {
    head = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
  } else {
    head = std::string("HTTP/1.1 200 OK\r\nContent-Type: ") + f->mime + "\r\nContent-Length: " + std::to_string(f->size) +
           "\r\nCache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
  }
  std::vector<uint8_t> out(head.begin(), head.end());
  if (f) out.insert(out.end(), f->data, f->data + f->size);
  sendRaw(c, out, 3000);
  c->dead = true;
}

void Server::readWebSocket(Conn* c) {
  size_t off = 0;
  for (;;) {
    size_t avail = c->buf.size() - off;
    if (avail < 2) break;
    const uint8_t* b = c->buf.data() + off;
    int op = b[0] & 0x0F;
    bool masked = (b[1] & 0x80) != 0;
    uint64_t len = b[1] & 0x7F;
    size_t hl = 2;
    if (len == 126) {
      if (avail < 4) break;
      len = ((uint64_t)b[2] << 8) | b[3];
      hl = 4;
    } else if (len == 127) {
      c->dead = true;  // never this big
      break;
    }
    if (!masked || len > 8192) { c->dead = true; break; }
    if (avail < hl + 4 + len) break;
    const uint8_t* mask = b + hl;
    std::vector<uint8_t> msg(len);
    for (uint64_t i = 0; i < len; i++) msg[i] = b[hl + 4 + i] ^ mask[i % 4];
    off += hl + 4 + len;
    if (op == 2 && !msg.empty()) {
      handle(c, msg.data(), msg.size());
    } else if (op == 8) {
      c->dead = true;
      break;
    } else if (op == 9) {
      std::vector<uint8_t> pong;
      pong.push_back(0x8A);
      pong.push_back((uint8_t)msg.size());
      pong.insert(pong.end(), msg.begin(), msg.end());
      if (msg.size() < 126) sendRaw(c, pong, 200);
    }
    if (c->dead) break;
  }
  c->buf.erase(c->buf.begin(), c->buf.begin() + std::min(off, c->buf.size()));
}

void Server::handle(Conn* c, const uint8_t* m, size_t n) {
  if (n == 0) return;
  if (c == active_) {
    lastRecv_ = nowMs();
  }
  R r(m + 1, n - 1);
  switch (m[0]) {
    case HELLO: {
      r.u8();
      c->id = r.str();
      c->name = r.str();
      std::string token = r.str();
      if (r.bad) { c->dead = true; return; }
      c->hello = true;
      uint32_t sess = (uint32_t)(rng()() & 0x7FFFFFFF) | 1;
      std::string pairCode, newToken;
      int result = 0;
      if (c->usb) {
        if (!usbAllowed_) result = 2;
      } else if (!wifiAllowed_) {
        result = 3;
      } else {
        bool known = false;
        {
          std::lock_guard<std::mutex> l(mu_);
          for (auto& p : paired_) if (p.id == c->id && p.token == token && !token.empty()) known = true;
        }
        if (!known) {
          if (pending_ && pending_ != c) result = 2;
          else { result = 1; pairCode = randomDigits(6); }
        }
      }
      int mw, mh, mi;
      {
        std::lock_guard<std::mutex> l(mu_);
        mw = monW_; mh = monH_; mi = monIndex_;
      }
      W w(WELCOME);
      w.u8(result).u32(sess).str(pcName_).str(os_).str(pairCode).str(newToken).u16(mw).u16(mh).u8(mi);
      sendFrame(c, w.b);
      if (result == 0) {
        session_ = sess;
        activate(c);
      } else if (result == 1) {
        Log::get().pc("Pairing requested by " + c->name);
        pending_ = c;
        pendingSession_ = sess;
        pendingSince_ = nowMs();
        pendingCode_ = pairCode;
        pairAnswer_ = -1;
        plat_->onPairingRequest(c->name, pairCode);
      } else {
        Log::get().pc(std::string("Refused ") + c->name + (result == 3 ? ": Wi-Fi connections are turned off" : result == 2 && c->usb ? ": USB connections are turned off" : ": another pairing is in progress"));
        c->dead = true;
      }
      break;
    }
    case PEN:
    case TOUCH:
      if (c == active_) handleFast(m, n, true);
      break;
    case BUTTON:
      if (c == active_) {
        int idx = r.u8();
        if (!r.bad) plat_->onButton(idx);
      }
      break;
    case FLAGS:
      if (c == active_) {
        int f = r.u8();
        bool bg = (f & 1) == 0, tcpPen = (f & 2) != 0;
        bool changed;
        {
          std::lock_guard<std::mutex> l(mu_);
          changed = st_.background != bg || st_.penOverTcp != tcpPen;
          st_.background = bg;
          st_.penOverTcp = tcpPen;
        }
        if (changed) {
          Log::get().pc(bg ? "Tablet app went to the background" : "Tablet app is in front");
          if (tcpPen) Log::get().pc("Pen data is using the control link (Wi-Fi pen path was blocked)");
          plat_->onStateChanged();
        }
      }
      break;
    case LOG:
      if (c == active_ || c == pending_) {
        std::string line = r.str();
        if (!r.bad) Log::get().add("Tablet", line);
      }
      break;
    case KEY:
      if (c == active_) {
        int mods = r.u8();
        int vk = r.u16();
        if (!r.bad) plat_->onKey(mods, vk);
      }
      break;
    case STATUS:
      if (c == active_) {
        int b = r.u8();
        bool chg = r.u8() != 0;
        std::string dev;
        bool notify = false;
        {
          std::lock_guard<std::mutex> l(mu_);
          st_.battery = b;
          st_.charging = chg;
          dev = st_.device;
          if (b > 20 || chg) lowBatteryShown_ = false;
          if (b <= 15 && !chg && !lowBatteryShown_) { lowBatteryShown_ = true; notify = true; }
        }
        plat_->onStateChanged();
        if (notify) plat_->onLowBattery(b, dev);
      }
      break;
    case PING: {
      uint32_t t = r.u32();
      W w(PONG);
      w.u32(t);
      sendFrame(c, w.b);
      break;
    }
    case PONG: {
      uint32_t t = r.u32();
      int rtt = (int)((uint32_t)nowMs() - t);
      {
        std::lock_guard<std::mutex> l(mu_);
        st_.rttMs = rtt;
      }
      break;
    }
    default:
      break;
  }
}

void Server::activate(Conn* c) {
  if (active_ && active_ != c) {
    liftPen();
    liftTouch();
    active_->dead = true;
  }
  active_ = c;
  lastSeq_ = 0;
  rxCount_ = ackedCount_ = 0;
  lastRecv_ = nowMs();
  lastPing_ = 0;
  Log::get().pc(std::string("Connected to ") + c->name + (c->usb ? " over USB" : " over Wi-Fi"));
  sendButtons(c);
  {
    std::lock_guard<std::mutex> l(mu_);
    st_.connected = true;
    st_.reconnecting = false;
    st_.usb = c->usb;
    st_.device = c->name;
    st_.battery = -1;
    st_.rttMs = -1;
    st_.background = false;
    st_.nodata = false;
    st_.penOverTcp = false;
    st_.lastPenMs = 0;
    lowBatteryShown_ = false;
  }
  plat_->onStateChanged();
}

void Server::dropActive(bool reconnecting) {
  if (!active_) return;
  Log::get().pc(std::string("Disconnected from ") + active_->name);
  liftPen();
  liftTouch();
  active_->dead = true;
  active_ = nullptr;
  {
    std::lock_guard<std::mutex> l(mu_);
    st_.connected = false;
    st_.reconnecting = reconnecting;
  }
  droppedAt_ = nowMs();
  plat_->onStateChanged();
}

void Server::closeConn(Conn* c) {
  if (c == active_) dropActive(true);
  if (c == pending_) {
    pending_ = nullptr;
    plat_->onPairingClosed();
  }
  CLOSESOCK((int)c->fd);
  for (size_t i = 0; i < conns_.size(); i++)
    if (conns_[i] == c) { conns_.erase(conns_.begin() + i); break; }
  delete c;
}

void Server::handleFast(const uint8_t* m, size_t n, bool fromTcp) {
  (void)fromTcp;
  R r(m + 1, n - 1);
  uint32_t sess = r.u32();
  uint32_t seq = r.u32();
  if (r.bad) return;
  if (sess != session_) {
    // Packets for an old session keep arriving: the tablet is out of sync. Force a clean reconnect.
    int64_t now = nowMs();
    if (now - badSince_ > 1000) { badSince_ = now; badSession_ = 0; }
    if (++badSession_ > 30 && active_) {
      Log::get().pc("Pen data had the wrong session; reconnecting to resync");
      badSession_ = 0;
      nodataUntil_ = now + 4000;
      dropActive(true);
    }
    return;
  }
  if (seq <= lastSeq_ && lastSeq_ - seq < 0x40000000u) {
    if (lastSeq_ - seq > 2000) {
      Log::get().pc("Tablet restarted its pen counter; resynced");
    } else {
      return;  // stale or duplicate
    }
  }
  lastSeq_ = seq;
  rxCount_++;
  if (active_) lastRecv_ = nowMs();
  if (m[0] == PEN) {
    int flags = r.u8();
    int x = r.u16(), y = r.u16(), pr = r.u16();
    int tx = r.i8(), ty = r.i8();
    if (r.bad) return;
    PenState p;
    p.inRange = (flags & 1) != 0;
    p.contact = (flags & 2) != 0;
    p.barrel = (flags & 4) != 0;
    p.eraser = (flags & 8) != 0;
    p.x = x / 65535.f;
    p.y = y / 65535.f;
    p.pressure = pr / 65535.f;
    p.tiltX = tx;
    p.tiltY = ty;
    pen_ = p;
    lastPen_ = nowMs();
    plat_->onPen(p);
    std::lock_guard<std::mutex> l(mu_);
    st_.penNear = p.inRange;
    st_.lastPenMs = lastPen_;
  } else if (m[0] == TOUCH) {
    int cnt = r.u8();
    TouchPoint pts[10];
    int k = 0;
    for (int i = 0; i < cnt && i < 10; i++) {
      pts[k].id = r.u8();
      pts[k].x = r.u16() / 65535.f;
      pts[k].y = r.u16() / 65535.f;
      k++;
    }
    if (r.bad) return;
    lastTouch_ = nowMs();
    touchDown_ = k > 0;
    plat_->onTouch(pts, k);
    std::lock_guard<std::mutex> l(mu_);
    st_.touchActive = k > 0;
    st_.touchCount = k;
  }
}

void Server::liftPen() {
  if (!pen_.inRange && !pen_.contact) return;
  pen_.contact = false;
  pen_.inRange = false;
  pen_.pressure = 0;
  plat_->onPen(pen_);
  std::lock_guard<std::mutex> l(mu_);
  st_.penNear = false;
}

void Server::liftTouch() {
  if (!touchDown_) return;
  touchDown_ = false;
  plat_->onTouch(nullptr, 0);
  std::lock_guard<std::mutex> l(mu_);
  st_.touchActive = false;
  st_.touchCount = 0;
}

void Server::sendMonitor(Conn* c) {
  int mw, mh, mi;
  {
    std::lock_guard<std::mutex> l(mu_);
    mw = monW_; mh = monH_; mi = monIndex_;
  }
  W w(MONITOR);
  w.u16(mw).u16(mh).u8(mi);
  sendFrame(c, w.b);
}

void Server::timers() {
  int64_t now = nowMs();
  // Safety: never leave a stroke stuck down if packets stop arriving.
  if (pen_.contact && now - lastPen_ > 150) {
    pen_.contact = false;
    pen_.pressure = 0;
    plat_->onPen(pen_);
  }
  if (pen_.inRange && now - lastPen_ > 300) liftPen();
  if (touchDown_ && now - lastTouch_ > 300) liftTouch();

  if (active_) {
    if (now - lastPing_ > 1000) {
      lastPing_ = now;
      W w(PING);
      w.u32((uint32_t)now);
      sendFrame(active_, w.b);
    }
    if (active_ && (now - lastAck_ > 1000 || (rxCount_ != ackedCount_ && now - lastAck_ > 400))) sendAck(active_);
    if (active_ && now - lastRecv_ > 3000) {
      Log::get().pc("No reply from the tablet for 3 seconds");
      dropActive(true);
    }
  }
  {
    bool send = false;
    {
      std::lock_guard<std::mutex> l(mu_);
      send = buttonsDirty_;
      buttonsDirty_ = false;
      bool nd = now < nodataUntil_;
      if (st_.nodata != nd) { st_.nodata = nd; }
    }
    if (send && active_) sendButtons(active_);
  }
  bool dirty = false;
  {
    std::lock_guard<std::mutex> l(mu_);
    dirty = monitorDirty_;
    monitorDirty_ = false;
  }
  if (dirty && active_) sendMonitor(active_);

  // A removed tablet is disconnected immediately.
  std::string kick;
  {
    std::lock_guard<std::mutex> l(mu_);
    kick.swap(kickId_);
  }
  if (!kick.empty() && active_ && !active_->usb && active_->id == kick) dropActive(false);

  // Reconnecting state expires after 10 s.
  {
    bool changed = false;
    {
      std::lock_guard<std::mutex> l(mu_);
      if (st_.reconnecting && now - droppedAt_ > 10000) { st_.reconnecting = false; changed = true; }
    }
    if (changed) plat_->onStateChanged();
  }

  // Pairing decision / timeout.
  if (pending_) {
    int ans = pairAnswer_.exchange(-1);
    if (ans == -1 && now - pendingSince_ > 60000) ans = 0;
    if (ans != -1) {
      Conn* c = pending_;
      pending_ = nullptr;
      if (ans == 1) {
        PairedTablet t;
        t.id = c->id;
        t.name = c->name;
        t.token = randomHex(32);
        t.date = plat_->today();
        std::vector<PairedTablet> copy;
        {
          std::lock_guard<std::mutex> l(mu_);
          for (size_t i = 0; i < paired_.size(); i++)
            if (paired_[i].id == t.id) { paired_.erase(paired_.begin() + i); break; }
          paired_.push_back(t);
          copy = paired_;
        }
        plat_->savePaired(copy);
        Log::get().pc("Paired with " + c->name);
        W w(PAIR_RESULT);
        w.u8(1).str(t.token);
        sendFrame(c, w.b);
        session_ = pendingSession_;
        activate(c);
      } else {
        Log::get().pc("Pairing declined or timed out");
        W w(PAIR_RESULT);
        w.u8(0).str("");
        sendFrame(c, w.b);
        c->dead = true;
      }
      plat_->onPairingClosed();
    }
  }
}

}  // namespace tp
