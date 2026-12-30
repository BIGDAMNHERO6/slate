#include <cctype>
#include "profiles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace tp {

// Opens a file whose path is UTF-8 (on Windows, user folders can have any characters).
FILE* openUtf8(const std::string& path, const char* mode) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
  std::wstring m(mode, mode + strlen(mode));
  return _wfopen(w.c_str(), m.c_str());
#else
  return fopen(path.c_str(), mode);
#endif
}

// ================================================================ curve
static void splineM(const std::vector<std::pair<float, float>>& p, float* M) {
  int n = (int)p.size();
  for (int i = 0; i < n; i++) M[i] = 0;
  if (n < 3) return;
  float a[Curve::kMaxPoints], b[Curve::kMaxPoints], c[Curve::kMaxPoints], d[Curve::kMaxPoints];
  int m = n - 2;
  for (int i = 1; i < n - 1; i++) {
    float h0 = std::max(1e-4f, p[i].first - p[i - 1].first), h1 = std::max(1e-4f, p[i + 1].first - p[i].first);
    a[i - 1] = h0;
    b[i - 1] = 2 * (h0 + h1);
    c[i - 1] = h1;
    d[i - 1] = 6 * ((p[i + 1].second - p[i].second) / h1 - (p[i].second - p[i - 1].second) / h0);
  }
  for (int k = 1; k < m; k++) {
    float w = a[k] / b[k - 1];
    b[k] -= w * c[k - 1];
    d[k] -= w * d[k - 1];
  }
  M[m] = d[m - 1] / b[m - 1];
  for (int j = m - 2; j >= 0; j--) M[j + 1] = (d[j] - c[j] * M[j + 2]) / b[j];
}

float Curve::eval(float x) const {
  const auto& p = pts;
  int n = (int)p.size();
  if (n == 0) return x;
  auto cl = [](float v) { return std::max(0.f, std::min(1.f, v)); };
  if (x <= p[0].first) return cl(p[0].second);
  if (x >= p[n - 1].first) return cl(p[n - 1].second);
  float M[kMaxPoints];
  splineM(p, M);
  int i = 0;
  while (i < n - 2 && x > p[i + 1].first) i++;
  float h = std::max(1e-4f, p[i + 1].first - p[i].first);
  float A = (p[i + 1].first - x) / h, B = (x - p[i].first) / h;
  float y = A * p[i].second + B * p[i + 1].second + ((A * A * A - A) * M[i] + (B * B * B - B) * M[i + 1]) * h * h / 6;
  return cl(y);
}

float Curve::feel() const {
  if (pts.size() < 2) return 0;
  float x0 = pts.front().first, xn = pts.back().first, y0 = pts.front().second, yn = pts.back().second;
  if (yn - y0 < 0.05f) return 0;
  float v = (eval((x0 + xn) / 2) - y0) / (yn - y0);
  v = std::max(0.02f, std::min(0.98f, v));
  float g = std::log(v) / std::log(0.5f);
  return std::max(-1.f, std::min(1.f, std::log2(g) / 1.6f));
}

void Curve::setFeel(float v) {
  if (pts.size() < 2) pts = {{0.f, 0.f}, {1.f, 1.f}};
  if (pts.size() == 2) pts.insert(pts.begin() + 1, {(pts[0].first + pts[1].first) / 2, 0.f});
  float g = std::pow(2.f, v * 1.6f);
  size_t n = pts.size();
  float x0 = pts[0].first, xn = pts[n - 1].first, y0 = pts[0].second, yn = pts[n - 1].second;
  for (size_t k = 1; k + 1 < n; k++) {
    float u = (pts[k].first - x0) / std::max(1e-4f, xn - x0);
    pts[k].second = y0 + (yn - y0) * std::pow(u, g);
  }
}

void Curve::clampPoints() {
  auto cl = [](float v) { return std::max(0.f, std::min(1.f, v)); };
  for (auto& q : pts) { q.first = cl(q.first); q.second = cl(q.second); }
  std::sort(pts.begin(), pts.end());
  std::vector<std::pair<float, float>> out;
  for (auto& q : pts) if (out.empty() || q.first - out.back().first >= 0.03f) out.push_back(q);
  if (out.size() > (size_t)kMaxPoints) out.resize(kMaxPoints);
  if (out.size() < 2) out = {{0.f, 0.f}, {1.f, 1.f}};
  pts = out;
}

// ================================================================ profiles

Profile ProfileStore::defaults(const std::string& name, const std::string& exe) {
  Profile p;
  p.name = name;
  p.exe = exe;
  p.slots[0].enabled = true; p.slots[0].icon = "undo"; p.slots[0].mods = 1; p.slots[0].vk = 'Z'; p.slots[0].keyLabel = "Z";
  p.slots[1].enabled = true; p.slots[1].icon = "redo"; p.slots[1].mods = 3; p.slots[1].vk = 'Z'; p.slots[1].keyLabel = "Z";
  // Clip Studio Paint uses Ctrl+Y for redo.
  if (exe.find("clipstudio") != std::string::npos) { p.slots[1].mods = 1; p.slots[1].vk = 'Y'; p.slots[1].keyLabel = "Y"; }
  return p;
}

ProfileStore::ProfileStore() { list.push_back(defaults("Global", "")); }

int ProfileStore::match(const std::string& exe) const {
  if (exe.empty()) return 0;
  for (size_t i = 1; i < list.size(); i++)
    if (list[i].exe == exe) return (int)i;
  return 0;
}

static std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '\\') o += "\\\\";
    else if (c == '\n') o += "\\n";
    else if (c == '=') o += "\\e";
    else o += c;
  }
  return o;
}

static std::string unesc(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      char n = s[++i];
      o += n == 'n' ? '\n' : n == 'e' ? '=' : n;
    } else {
      o += s[i];
    }
  }
  return o;
}

bool ProfileStore::save(const std::string& path) const {
  std::ostringstream f;
  f << "# Slate pen profiles v1\n";
  for (auto& p : list) {
    f << "[profile]\n";
    f << "name=" << esc(p.name) << "\nexe=" << esc(p.exe) << "\npath=" << esc(p.path) << "\n";
    char b[200];
    {
      std::string pl = "points=";
      for (auto& q : p.curve.pts) {
        snprintf(b, sizeof b, "%.4f %.4f ", q.first, q.second);
        pl += b;
      }
      f << pl << "\n";
    }
    f << "area=" << p.areaMode << " " << p.area.l << " " << p.area.t << " " << p.area.r << " " << p.area.b << "\n";
    f << "pen=" << p.penMode << " " << p.penMods << " " << p.penVk << "\npenkey=" << esc(p.penKeyLabel) << "\n";
    for (int i = 0; i < 5; i++) {
      const Slot& s = p.slots[i];
      f << "slot" << i << "=" << (s.enabled ? 1 : 0) << " " << s.mods << " " << s.vk << "\n";
      f << "slot" << i << "icon=" << esc(s.icon) << "\nslot" << i << "name=" << esc(s.name) << "\nslot" << i << "key=" << esc(s.keyLabel) << "\n";
    }
  }
  std::string data = f.str();
  std::string tmp = path + ".tmp";
  FILE* out = openUtf8(tmp, "wb");
  if (!out) return false;
  bool ok = fwrite(data.data(), 1, data.size(), out) == data.size();
  ok = fclose(out) == 0 && ok;
  if (!ok) return false;
#ifdef _WIN32
  int n1 = MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, nullptr, 0), n2 = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
  std::wstring a(n1, L'\0'), b(n2, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, tmp.c_str(), -1, &a[0], n1);
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &b[0], n2);
  return MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
  return rename(tmp.c_str(), path.c_str()) == 0;
#endif
}

bool ProfileStore::load(const std::string& path) {
  FILE* in = openUtf8(path, "rb");
  if (!in) return false;
  std::string data;
  char buf[4096];
  size_t got;
  while ((got = fread(buf, 1, sizeof buf, in)) > 0) data.append(buf, got);
  fclose(in);
  std::istringstream f(data);
  std::vector<Profile> out;
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == "[profile]") { out.push_back(Profile()); continue; }
    if (out.empty() || line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    Profile& p = out.back();
    std::istringstream is(v);
    if (k == "name") p.name = unesc(v);
    else if (k == "exe") p.exe = unesc(v);
    else if (k == "path") p.path = unesc(v);
    else if (k == "points" || k == "curve") {  // "curve" = the 0.2 three-point format
      std::vector<std::pair<float, float>> pts;
      float x, y;
      while (is >> x >> y) pts.push_back({x, y});
      if (pts.size() >= 2) p.curve.pts = pts;
    }
    else if (k == "area") {
      is >> p.areaMode >> p.area.l >> p.area.t >> p.area.r >> p.area.b;
      if (p.areaMode < AREA_MAIN || p.areaMode > AREA_CUSTOM) p.areaMode = AREA_MAIN;
    }
    else if (k == "pen") is >> p.penMode >> p.penMods >> p.penVk;
    else if (k == "penkey") p.penKeyLabel = unesc(v);
    else if (k.size() >= 5 && k.compare(0, 4, "slot") == 0 && k[4] >= '0' && k[4] <= '4') {
      Slot& s = p.slots[k[4] - '0'];
      std::string rest = k.substr(5);
      if (rest.empty()) { int e = 0; is >> e >> s.mods >> s.vk; s.enabled = e != 0; }
      else if (rest == "icon") s.icon = unesc(v);
      else if (rest == "name") s.name = unesc(v);
      else if (rest == "key") s.keyLabel = unesc(v);
    }
  }
  if (out.empty()) return false;
  for (auto& p : out) p.curve.clampPoints();
  out[0].exe = "";
  list = out;
  return true;
}

// ================================================================ pen mapping

void PenMapper::setProfile(const Profile& p) {
  std::lock_guard<std::mutex> l(mu_);
  prof_ = p;
}

void PenMapper::release() {
  std::lock_guard<std::mutex> l(mu_);
  if (keyHeld_ && sendKey) sendKey(heldMods_, heldVk_, false);
  keyHeld_ = false;
}

PenState PenMapper::map(const PenState& raw) {
  std::lock_guard<std::mutex> l(mu_);
  PenState p = raw;
  if (p.contact) p.pressure = prof_.curve.eval(raw.pressure);
  // A touch so light it maps to zero ink still counts as touching, with the lightest pressure.
  if (p.contact && p.pressure <= 0) p.pressure = 0.001f;
  bool button = raw.barrel && raw.inRange;
  p.barrel = false;
  switch (prof_.penMode) {
    case PEN_RIGHT: p.barrel = button; break;
    case PEN_ERASER: if (button) p.eraser = true; break;
    case PEN_SHORTCUT:
      if (button && !keyHeld_ && prof_.penVk && sendKey) {
        keyHeld_ = true;
        heldMods_ = prof_.penMods;
        heldVk_ = prof_.penVk;
        sendKey(heldMods_, heldVk_, true);
      }
      break;
    default: break;
  }
  if (!button && keyHeld_) {
    if (sendKey) sendKey(heldMods_, heldVk_, false);
    keyHeld_ = false;
  }
  return p;
}

// ================================================================ log

Log& Log::get() {
  static Log l;
  return l;
}

// The log is kept across restarts (so a crash leaves a trace). Over 1 MB it moves to "-old" and starts again.
static std::string oldName(const std::string& path) {
  size_t dot = path.rfind('.');
  return dot == std::string::npos ? path + "-old" : path.substr(0, dot) + "-old" + path.substr(dot);
}

void Log::setFile(const std::string& path, const std::string& sessionTitle) {
  std::lock_guard<std::mutex> l(mu_);
  file_ = path;
  std::string data;
  if (FILE* in = openUtf8(path, "rb")) {
    char buf[8192];
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, in)) > 0) data.append(buf, got);
    fclose(in);
  }
  if (data.size() > 1024 * 1024) {
    std::string old = oldName(path);
#ifdef _WIN32
    int n1 = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0), n2 = MultiByteToWideChar(CP_UTF8, 0, old.c_str(), -1, nullptr, 0);
    std::wstring a(n1, L'\0'), b(n2, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &a[0], n1);
    MultiByteToWideChar(CP_UTF8, 0, old.c_str(), -1, &b[0], n2);
    MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
    rename(path.c_str(), old.c_str());
#endif
  }
  // Show the end of the previous sessions in the Log window, so what happened before a restart stays visible.
  std::vector<std::string> prev;
  size_t pos = 0;
  while (pos < data.size()) {
    size_t e = data.find('\n', pos);
    if (e == std::string::npos) e = data.size();
    std::string line = data.substr(pos, e - pos);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) prev.push_back(line);
    pos = e + 1;
  }
  size_t from = prev.size() > 400 ? prev.size() - 400 : 0;
  for (size_t i = from; i < prev.size(); i++) {
    const std::string& line = prev[i];
    LogLine ll;
    if (line.size() > 10 && line[2] == ':' && line[5] == ':') {
      ll.time = line.substr(0, 8);
      size_t k = 8;
      while (k < line.size() && line[k] == ' ') k++;
      size_t sp = line.find(' ', k);
      if (sp == std::string::npos) sp = line.size();
      ll.source = line.substr(k, sp - k);
      while (sp < line.size() && line[sp] == ' ') sp++;
      ll.text = sp < line.size() ? line.substr(sp) : "";
    } else {
      ll.text = line;  // session header
    }
    lines_.push_back(ll);
  }
  // Session header with the date.
  time_t now = time(nullptr);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &now);
#else
  localtime_r(&now, &tmv);
#endif
  char d[32];
  strftime(d, sizeof d, "%Y-%m-%d %H:%M", &tmv);
  std::string head = std::string("———— ") + d + "  " + sessionTitle + " ————";
  lines_.push_back({"", "", head});
  if (FILE* f = openUtf8(path, "ab")) {
    fprintf(f, "%s\n", head.c_str());
    fclose(f);
  }
}

// Called while the app is crashing: no locks, no allocation-heavy work.
void Log::crash(const char* text) {
  if (file_.empty()) return;
  FILE* f = openUtf8(file_, "ab");
  if (!f) return;
  time_t now = time(nullptr);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &now);
#else
  localtime_r(&now, &tmv);
#endif
  char t[16];
  strftime(t, sizeof t, "%H:%M:%S", &tmv);
  fprintf(f, "%s  %-6s %s\n", t, "PC", text);
  fclose(f);
}

void Log::add(const std::string& source, const std::string& text) {
  char t[16];
  time_t now = time(nullptr);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &now);
#else
  localtime_r(&now, &tmv);
#endif
  strftime(t, sizeof t, "%H:%M:%S", &tmv);
  std::function<void()> cb;
  {
    std::lock_guard<std::mutex> l(mu_);
    lines_.push_back({t, source, text});
    while (lines_.size() > 2000) lines_.pop_front();
    if (!file_.empty()) {
      FILE* f = openUtf8(file_, "ab");
      if (f) {
        fprintf(f, "%s  %-6s %s\n", t, source.c_str(), text.c_str());
        fclose(f);
      }
    }
    cb = onChange;
  }
  if (cb) cb();
}

std::vector<LogLine> Log::snapshot() {
  std::lock_guard<std::mutex> l(mu_);
  return std::vector<LogLine>(lines_.begin(), lines_.end());
}

void Log::clear() {
  std::lock_guard<std::mutex> l(mu_);
  lines_.clear();
}

std::string Log::asText() {
  std::string out;
  for (auto& l : snapshot()) out += l.source.empty() ? l.text + "\n" : l.time + "  " + l.source + "  " + l.text + "\n";
  return out;
}

std::string keyLabel(int mods, const std::string& key, const char* ctrl, const char* shift, const char* alt) {
  std::string s;
  if (mods & 1) s += std::string(ctrl) + "+";
  if (mods & 2) s += std::string(shift) + "+";
  if (mods & 4) s += std::string(alt) + "+";
  return s + key;
}

// ---------------------------------------------------------------- update check
const char* kItchPage = "https://bigdamnhero6.itch.io/slate-tablet";
const char* kDevlogUrl = "https://bigdamnhero6.itch.io/slate-tablet/devlog";
const char* kVersionUrl = "https://raw.githubusercontent.com/BIGDAMNHERO6/slate/main/VERSION";

static bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Reads "X.Y" or "X.Y.Z" at s[i]; returns the length read (0 = not a version).
static size_t readVersion(const std::string& s, size_t i, int out[3]) {
  size_t start = i;
  int parts = 0;
  out[0] = out[1] = out[2] = 0;
  while (parts < 3) {
    if (i >= s.size() || !isDigit(s[i])) break;
    long v = 0;
    size_t d = 0;
    while (i < s.size() && isDigit(s[i]) && d < 6) v = v * 10 + (s[i++] - '0'), d++;
    if (i < s.size() && isDigit(s[i])) return 0;  // absurdly long number
    out[parts++] = (int)v;
    if (parts < 3 && i + 1 < s.size() && s[i] == '.' && isDigit(s[i + 1])) i++;
    else break;
  }
  if (parts < 2) return 0;
  return i - start;
}

bool parseVersion(const std::string& in, int out[3]) {
  size_t a = 0, b = in.size();
  while (a < b && (unsigned char)in[a] <= ' ') a++;
  while (b > a && (unsigned char)in[b - 1] <= ' ') b--;
  std::string s = in.substr(a, b - a);
  size_t i = (!s.empty() && (s[0] == 'v' || s[0] == 'V')) ? 1 : 0;
  size_t n = readVersion(s, i, out);
  return n > 0 && i + n == s.size();
}

bool newerVersion(const std::string& a, const std::string& b) {
  int x[3], y[3];
  if (!parseVersion(a, x)) return false;
  if (!parseVersion(b, y)) return true;
  for (int i = 0; i < 3; i++)
    if (x[i] != y[i]) return x[i] > y[i];
  return false;
}

std::string highestSlateVersion(const std::string& page) {
  std::string best;
  int bv[3] = {-1, -1, -1};
  for (size_t i = 0; i + 6 < page.size(); i++) {
    // "Slate" (any case), not inside a longer word, then a space or &nbsp;
    const char* w = "slate";
    size_t k = 0;
    while (k < 5 && i + k < page.size() && (char)tolower((unsigned char)page[i + k]) == w[k]) k++;
    if (k < 5) continue;
    if (i > 0 && (isalnum((unsigned char)page[i - 1]) || page[i - 1] == '-' || page[i - 1] == '_' || page[i - 1] == '/')) continue;
    size_t j = i + 5;
    if (j < page.size() && page[j] == ' ') j++;
    else if (page.compare(j, 6, "&nbsp;") == 0) j += 6;
    else continue;
    if (j < page.size() && (page[j] == 'v' || page[j] == 'V')) j++;
    int v[3];
    size_t n = readVersion(page, j, v);
    if (!n) continue;
    size_t e = j + n;
    if (e < page.size() && (isalnum((unsigned char)page[e]) || (page[e] == '.' && e + 1 < page.size() && isDigit(page[e + 1])))) continue;
    bool better = false;
    for (int q = 0; q < 3; q++)
      if (v[q] != bv[q]) { better = v[q] > bv[q]; break; }
    if (better) {
      for (int q = 0; q < 3; q++) bv[q] = v[q];
      best = std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
    }
  }
  return best;
}

std::string versionFileValue(const std::string& text) {
  std::string first = text.substr(0, text.find('\n'));
  int v[3];
  if (first.size() > 32 || !parseVersion(first, v)) return "";
  return std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
}

std::string pickUpdate(const std::string& current, const std::string& itchPage, const std::string& versionFile) {
  std::string a = highestSlateVersion(itchPage), b = versionFileValue(versionFile);
  std::string best = newerVersion(b, a) ? b : a;
  if (best.empty()) best = b;
  return newerVersion(best, current) ? best : "";
}

}  // namespace tp
