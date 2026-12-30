#include "platform_win.h"

#include <shlobj.h>
#include <ws2tcpip.h>

#include <cmath>
#include <cstdio>

Lang gLang;

std::wstring W(const std::string& s) {
  if (s.empty()) return L"";
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}

std::string U8(const std::wstring& w) {
  if (w.empty()) return "";
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}

std::string S8(str::Id id) { return str::kTable[gLang.index][id]; }
std::wstring S(str::Id id) { return W(S8(id)); }

int systemLocaleIndex() {
  wchar_t name[LOCALE_NAME_MAX_LENGTH] = {0};
  LCIDToLocaleName(GetUserDefaultUILanguage(), name, LOCALE_NAME_MAX_LENGTH, 0);
  std::string n = U8(name);
  for (auto& c : n) c = (char)tolower(c);
  auto starts = [&](const char* p) { return n.rfind(p, 0) == 0; };
  if (starts("pt")) return 2;  // pt-BR is our only Portuguese
  if (starts("zh")) return 5;
  const char* simple[] = {"en", "es", "", "fr", "ja", "", "ko", "ru", "de", "it"};
  for (int i = 0; i < 10; i++)
    if (simple[i][0] && starts(simple[i])) return i;
  return 0;
}

// ---------------------------------------------------------------- settings

std::wstring dataDir() {
  static std::wstring dir;
  if (!dir.empty()) return dir;
  // A portable copy (made by the installer) has portable.txt next to Slate.exe and keeps everything in .\\Data.
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring exeDir = exe;
  exeDir = exeDir.substr(0, exeDir.find_last_of(L'\\'));
  if (GetFileAttributesW((exeDir + L"\\portable.txt").c_str()) != INVALID_FILE_ATTRIBUTES) {
    dir = exeDir + L"\\Data";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
  }
  wchar_t path[MAX_PATH];
  SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, path);
  dir = std::wstring(path) + L"\\Slate";
  // The app used to be called Tablet Project: keep its settings.
  if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES)
    MoveFileW((std::wstring(path) + L"\\TabletProject").c_str(), dir.c_str());
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

static std::wstring iniPath() { return dataDir() + L"\\settings.ini"; }

static std::wstring iniGet(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
  wchar_t buf[2048];
  GetPrivateProfileStringW(sec, key, def, buf, 2048, iniPath().c_str());
  return buf;
}

void Settings::load() {
  monitor = iniGet(L"General", L"Monitor", L"");
  wifi = iniGet(L"General", L"Wifi", L"1") == L"1";
  usb = iniGet(L"General", L"Usb", L"1") == L"1";
  lang = U8(iniGet(L"General", L"Language", L""));
  firstCloseShown = iniGet(L"General", L"FirstCloseShown", L"0") == L"1";
  appearance = U8(iniGet(L"General", L"Appearance", L"system"));
  initialized = iniGet(L"General", L"Initialized", L"0") == L"1";
  customArea = iniGet(L"General", L"CustomArea", L"0") == L"1";
  swscanf(iniGet(L"General", L"Area", L"0 0 0 0").c_str(), L"%d %d %d %d", &area.l, &area.t, &area.r, &area.b);
  updateCheck = iniGet(L"General", L"UpdateCheck", L"1") == L"1";
  paired.clear();
  wchar_t keys[16384];
  DWORD n = GetPrivateProfileStringW(L"Paired", nullptr, L"", keys, 16384, iniPath().c_str());
  for (wchar_t* k = keys; k < keys + n && *k; k += wcslen(k) + 1) {
    std::wstring v = iniGet(L"Paired", k, L"");
    tp::PairedTablet t;
    t.id = U8(k);
    size_t a = v.find(L'\t'), b = v.find(L'\t', a + 1);
    if (a == std::wstring::npos || b == std::wstring::npos) continue;
    t.name = U8(v.substr(0, a));
    t.token = U8(v.substr(a + 1, b - a - 1));
    t.date = U8(v.substr(b + 1));
    paired.push_back(t);
  }
}

void Settings::save() {
  std::wstring p = iniPath();
  WritePrivateProfileStringW(L"General", L"Monitor", monitor.c_str(), p.c_str());
  WritePrivateProfileStringW(L"General", L"Wifi", wifi ? L"1" : L"0", p.c_str());
  WritePrivateProfileStringW(L"General", L"Usb", usb ? L"1" : L"0", p.c_str());
  WritePrivateProfileStringW(L"General", L"Language", W(lang).c_str(), p.c_str());
  WritePrivateProfileStringW(L"General", L"FirstCloseShown", firstCloseShown ? L"1" : L"0", p.c_str());
  WritePrivateProfileStringW(L"General", L"Appearance", W(appearance).c_str(), p.c_str());
  WritePrivateProfileStringW(L"General", L"Initialized", L"1", p.c_str());
  WritePrivateProfileStringW(L"General", L"CustomArea", customArea ? L"1" : L"0", p.c_str());
  wchar_t ab[80];
  swprintf(ab, 80, L"%d %d %d %d", area.l, area.t, area.r, area.b);
  WritePrivateProfileStringW(L"General", L"Area", ab, p.c_str());
  WritePrivateProfileStringW(L"General", L"UpdateCheck", updateCheck ? L"1" : L"0", p.c_str());
  WritePrivateProfileStringW(L"Paired", nullptr, nullptr, p.c_str());
  for (auto& t : paired)
    WritePrivateProfileStringW(L"Paired", W(t.id).c_str(), W(t.name + "\t" + t.token + "\t" + t.date).c_str(), p.c_str());
}

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool getStartup() {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
  DWORD type, size = 0;
  bool on = RegQueryValueExW(k, L"Slate", nullptr, &type, nullptr, &size) == ERROR_SUCCESS ||
            RegQueryValueExW(k, L"TabletProject", nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
  RegCloseKey(k);
  return on;
}

void setStartup(bool on) {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
  if (on) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring v = L"\"" + std::wstring(exe) + L"\" --tray";
    RegSetValueExW(k, L"Slate", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
  } else {
    RegDeleteValueW(k, L"Slate");
  }
  RegDeleteValueW(k, L"TabletProject");  // from before the rename
  RegCloseKey(k);
}

// ---------------------------------------------------------------- monitors

static BOOL CALLBACK enumMon(HMONITOR h, HDC, LPRECT, LPARAM lp) {
  auto* v = (std::vector<Monitor>*)lp;
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof mi;
  if (!GetMonitorInfoW(h, &mi)) return TRUE;
  Monitor m;
  m.device = mi.szDevice;
  m.rc = mi.rcMonitor;
  m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
  m.number = (int)v->size() + 1;
  size_t p = m.device.find(L"DISPLAY");
  if (p != std::wstring::npos) {
    int n = _wtoi(m.device.c_str() + p + 7);
    if (n > 0) m.number = n;
  }
  v->push_back(m);
  return TRUE;
}

std::vector<Monitor> listMonitors() {
  std::vector<Monitor> v;
  EnumDisplayMonitors(nullptr, nullptr, enumMon, (LPARAM)&v);
  return v;
}

Monitor pickMonitor(const std::wstring& device) {
  auto v = listMonitors();
  for (auto& m : v) if (!device.empty() && m.device == device) return m;
  for (auto& m : v) if (m.primary) return m;
  if (!v.empty()) return v[0];
  Monitor m{L"", {0, 0, 1920, 1080}, true, 1};
  return m;
}

// ---------------------------------------------------------------- injection

typedef HSYNTHETICPOINTERDEVICE(WINAPI* PFN_Create)(POINTER_INPUT_TYPE, ULONG, POINTER_FEEDBACK_MODE);
typedef BOOL(WINAPI* PFN_Inject)(HSYNTHETICPOINTERDEVICE, const POINTER_TYPE_INFO*, UINT32);
static PFN_Create pCreate;
static PFN_Inject pInject;

bool Injector::init() {
  HMODULE u = GetModuleHandleW(L"user32.dll");
  pCreate = (PFN_Create)GetProcAddress(u, "CreateSyntheticPointerDevice");
  pInject = (PFN_Inject)GetProcAddress(u, "InjectSyntheticPointerInput");
  if (!pCreate || !pInject) return false;
  pen_ = pCreate(PT_PEN, 1, POINTER_FEEDBACK_NONE);
  touch_ = pCreate(PT_TOUCH, 10, POINTER_FEEDBACK_NONE);
  return pen_ != nullptr;
}

void Injector::setMonitor(const RECT& r) {
  std::lock_guard<std::mutex> l(mu_);
  mon_ = r;
}

POINT Injector::map(float x, float y) {
  std::lock_guard<std::mutex> l(mu_);
  int w = mon_.right - mon_.left, h = mon_.bottom - mon_.top;
  POINT p;
  p.x = mon_.left + (LONG)std::lround(x * (w - 1));
  p.y = mon_.top + (LONG)std::lround(y * (h - 1));
  return p;
}

void Injector::injectPen(POINTER_FLAGS flags, POINTER_BUTTON_CHANGE_TYPE change, const tp::PenState& p, POINT pt) {
  POINTER_TYPE_INFO info{};
  info.type = PT_PEN;
  POINTER_PEN_INFO& pi = info.penInfo;
  pi.pointerInfo.pointerType = PT_PEN;
  pi.pointerInfo.pointerId = 0;
  pi.pointerInfo.pointerFlags = flags;
  pi.pointerInfo.ptPixelLocation = pt;
  pi.pointerInfo.ButtonChangeType = change;
  pi.penFlags = PEN_FLAG_NONE;
  if (p.barrel) pi.penFlags |= PEN_FLAG_BARREL;
  if (p.eraser) pi.penFlags |= PEN_FLAG_INVERTED | ((flags & POINTER_FLAG_INCONTACT) ? PEN_FLAG_ERASER : 0);
  pi.penMask = PEN_MASK_PRESSURE;
  pi.pressure = (flags & POINTER_FLAG_INCONTACT) ? (UINT32)std::max(1, std::min(1024, (int)std::lround(p.pressure * 1024))) : 0;
  if (p.tiltX != 127 && p.tiltY != 127) {
    pi.penMask |= PEN_MASK_TILT_X | PEN_MASK_TILT_Y;
    pi.tiltX = std::max(-90, std::min(90, p.tiltX));
    pi.tiltY = std::max(-90, std::min(90, p.tiltY));
  }
  pInject((HSYNTHETICPOINTERDEVICE)pen_, &info, 1);
}

void Injector::pen(const tp::PenState& p) {
  if (!pen_) return;
  POINT pt = map(p.x, p.y);
  const tp::PenState& q = prev_;
  const POINTER_FLAGS INR = POINTER_FLAG_INRANGE, CON = POINTER_FLAG_INCONTACT;
  if (q.contact && !p.contact) {
    injectPen(INR | POINTER_FLAG_UP, POINTER_CHANGE_FIRSTBUTTON_UP, q, prevPt_);
  }
  if (p.contact) {
    if (!q.inRange) injectPen(INR | POINTER_FLAG_UPDATE, POINTER_CHANGE_NONE, p, pt);
    if (!q.contact) injectPen(INR | CON | POINTER_FLAG_DOWN | POINTER_FLAG_FIRSTBUTTON, POINTER_CHANGE_FIRSTBUTTON_DOWN, p, pt);
    else injectPen(INR | CON | POINTER_FLAG_UPDATE | POINTER_FLAG_FIRSTBUTTON, POINTER_CHANGE_NONE, p, pt);
  } else if (p.inRange) {
    injectPen(INR | POINTER_FLAG_UPDATE, POINTER_CHANGE_NONE, p, pt);
  } else if (q.inRange) {
    injectPen(POINTER_FLAG_UPDATE, POINTER_CHANGE_NONE, p, prevPt_);
  }
  prev_ = p;
  prevPt_ = pt;
}

void Injector::touch(const tp::TouchPoint* pts, int n) {
  if (!touch_) return;
  std::vector<POINTER_TYPE_INFO> frame;
  std::set<int> now;
  for (int i = 0; i < n; i++) now.insert(pts[i].id);
  auto make = [&](int id, POINT pt, POINTER_FLAGS f) {
    if (!slots_.count(id)) {
      std::set<int> used;
      for (auto& s : slots_) used.insert(s.second);
      int k = 0;
      while (used.count(k)) k++;
      slots_[id] = k;
    }
    POINTER_TYPE_INFO info{};
    info.type = PT_TOUCH;
    POINTER_TOUCH_INFO& ti = info.touchInfo;
    ti.pointerInfo.pointerType = PT_TOUCH;
    ti.pointerInfo.pointerId = slots_[id];
    ti.pointerInfo.pointerFlags = f;
    ti.pointerInfo.ptPixelLocation = pt;
    ti.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_PRESSURE;
    ti.rcContact = {pt.x - 4, pt.y - 4, pt.x + 4, pt.y + 4};
    ti.pressure = 512;
    frame.push_back(info);
  };
  for (auto it = touches_.begin(); it != touches_.end(); ++it)
    if (!now.count(it->first)) make(it->first, it->second, POINTER_FLAG_UP);
  for (int i = 0; i < n; i++) {
    POINT pt = map(pts[i].x, pts[i].y);
    bool known = touches_.count(pts[i].id) > 0;
    make(pts[i].id, pt, known ? (POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT)
                              : (POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT));
  }
  if (!frame.empty()) pInject((HSYNTHETICPOINTERDEVICE)touch_, frame.data(), (UINT32)frame.size());
  // forget lifted contacts
  for (auto it = touches_.begin(); it != touches_.end();) {
    if (!now.count(it->first)) { slots_.erase(it->first); it = touches_.erase(it); }
    else ++it;
  }
  for (int i = 0; i < n; i++) touches_[pts[i].id] = map(pts[i].x, pts[i].y);
}

void Injector::keyEdge(int mods, int vk, bool down) {
  std::vector<INPUT> in;
  auto add = [&](WORD k, bool up) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = k;
    i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    in.push_back(i);
  };
  if (down) {
    if (mods & 1) add(VK_CONTROL, false);
    if (mods & 2) add(VK_SHIFT, false);
    if (mods & 4) add(VK_MENU, false);
    add((WORD)vk, false);
  } else {
    add((WORD)vk, true);
    if (mods & 4) add(VK_MENU, true);
    if (mods & 2) add(VK_SHIFT, true);
    if (mods & 1) add(VK_CONTROL, true);
  }
  SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

void Injector::key(int mods, int vk) {
  std::vector<INPUT> in;
  auto add = [&](WORD k, bool up) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = k;
    i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    in.push_back(i);
  };
  if (mods & 1) add(VK_CONTROL, false);
  if (mods & 2) add(VK_SHIFT, false);
  if (mods & 4) add(VK_MENU, false);
  add((WORD)vk, false);
  add((WORD)vk, true);
  if (mods & 4) add(VK_MENU, true);
  if (mods & 2) add(VK_SHIFT, true);
  if (mods & 1) add(VK_CONTROL, true);
  SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

