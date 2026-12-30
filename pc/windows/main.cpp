// Slate — Windows PC app. Tray app + small custom-drawn windows (GDI+).
#define NOMINMAX
#include <algorithm>
using std::max;
using std::min;
#include "platform_win.h"

#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <dwmapi.h>

#include <cmath>
#include <cstdio>
#include <memory>

#include "../common/adb.h"
#include "../common/icons_gen.h"
#include "../common/profiles.h"

#include <commdlg.h>
#include <dbghelp.h>
#include <exception>
#include <iphlpapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <commctrl.h>
#include <ws2tcpip.h>
#include <winhttp.h>
#include <atomic>
#include <functional>

using namespace Gdiplus;

#define IDI_APP 1
#define IDI_TRAY 2
#define IDI_TRAY_LIGHT 3
#define IDR_FONT_BASE 101

static const char* kVersion = "1.2.0";

enum : UINT {
  WM_TP_STATE = WM_APP + 1, WM_TP_PAIR, WM_TP_PAIRCLOSE, WM_TP_LOWBATT, WM_TP_TRAY, WM_TP_SHOW, WM_TP_LOG, WM_TP_UPDATE, WM_TP_AREANONE
};

static HINSTANCE gInst;
static Settings gSet;
static std::mutex gSetMu;
static tp::Server* gServer;
static Injector gInj;
static HWND gHidden;  // message-only window for cross-thread events + tray
static tp::ProfileStore gProfiles;
static std::mutex gProfMu;
static std::atomic<int> gActive{0};       // profile in use
static std::atomic<bool> gAreaFull{false};  // a tablet button switched to the whole monitor for now
static std::mutex gUpdMu;
static std::string gUpdate;               // newer version found by the update check ("" = none)
static tp::Adb gAdb;
static std::wstring gExeDir;
static HICON gAppIconBig, gAppIconSmall, gTrayIcon, gTrayIconDark, gTrayIconLight;
static NOTIFYICONDATAW gNid{};
static UINT gTaskbarCreated;
static std::mutex gEvMu;
static std::string gPairDevice, gPairCode, gLowDevice;
static int gLowPct;

// ================================================================ fonts

static PrivateFontCollection* gFonts;
static std::vector<std::unique_ptr<FontFamily>> gFamilies;
static FontFamily* gRegular;
static FontFamily* gMedium;
static std::map<std::pair<int, bool>, std::unique_ptr<Font>> gFontCache;
static std::map<std::pair<int, bool>, std::pair<float, float>> gCapCache;  // capital letter top and baseline per size

static void loadFonts() {
  gFonts = new PrivateFontCollection();
  for (int i = 0; i < 8; i++) {
    HRSRC r = FindResourceW(gInst, MAKEINTRESOURCEW(IDR_FONT_BASE + i), (LPCWSTR)RT_RCDATA);
    if (!r) continue;
    HGLOBAL g = LoadResource(gInst, r);
    gFonts->AddMemoryFont(LockResource(g), SizeofResource(gInst, r));
  }
  int n = gFonts->GetFamilyCount();
  std::vector<FontFamily> fams(n);
  int found = 0;
  gFonts->GetFamilies(n, fams.data(), &found);
  gFamilies.clear();
  for (int i = 0; i < found; i++) gFamilies.emplace_back(fams[i].Clone());
}

static FontFamily* family(const wchar_t* name) {
  for (auto& f : gFamilies) {
    wchar_t nm[LF_FACESIZE];
    f->GetFamilyName(nm);
    if (wcscmp(nm, name) == 0) return f.get();
  }
  return nullptr;
}

static void pickFonts() {
  std::string l = gLang.tag();
  std::wstring base = L"Roboto";
  if (l == "ja") base = L"Noto Sans JP";
  else if (l == "zh-CN") base = L"Noto Sans SC";
  else if (l == "ko") base = L"Noto Sans KR";
  gRegular = family(base.c_str());
  gMedium = family((base + L" Medium").c_str());
  if (!gMedium) gMedium = gRegular;
  gFontCache.clear();
  gCapCache.clear();
}

static Font* font(float px, bool medium) {
  int key = (int)std::lround(px * 4);
  auto k = std::make_pair(key, medium);
  auto it = gFontCache.find(k);
  if (it != gFontCache.end()) return it->second.get();
  FontFamily* fam = medium ? gMedium : gRegular;
  Font* f = fam ? new Font(fam, px, FontStyleRegular, UnitPixel) : new Font(L"Segoe UI", px, medium ? FontStyleBold : FontStyleRegular, UnitPixel);
  gFontCache[k].reset(f);
  return f;
}

// ================================================================ language

static void applyLanguage() {
  std::lock_guard<std::mutex> l(gSetMu);
  gLang.index = systemLocaleIndex();
  for (int i = 0; i < str::kLocaleCount; i++)
    if (gSet.lang == str::kLocales[i]) gLang.index = i;
  pickFonts();
}

// ================================================================ painter

static const ARGB C_BG = 0xFF121215, C_TITLE = 0xFF0E0E10, C_LINE = 0xFF222227, C_TEXT = 0xFFE6E6EA,
                  C_TEXT2 = 0xFFA3A3AC, C_TEXT3 = 0xFF9A9AA3, C_ACCENT = 0xFF4C9BFF, C_GREEN = 0xFF3FCF8E,
                  C_AMBER = 0xFFF2B14C, C_RED = 0xFFF2765C, C_BTN = 0xFF1A1A1F, C_BTN_BORDER = 0xFF34343C;

// Light / dark. Every colour is written in its dark-mode value and translated here when light mode is on.
static bool gLight = false;
static ARGB T(ARGB c) {
  if (!gLight) return c;
  ARGB a = c & 0xFF000000, m;
  switch (c & 0xFFFFFF) {
    case 0xD4D4DB: m = 0x1A1A1E; break;  // About description: near-black so it's easy to read
    case 0x121215: m = 0xF5F5F7; break;  // window
    case 0x0E0E10: m = 0xEBEBEF; break;  // title bar, footer
    case 0x0E0E11: m = 0xFFFFFF; break;  // curve graph
    case 0x131317: m = 0xFFFFFF; break;  // app tile
    case 0x131318: m = 0xD6D6DC; break;  // app tile outline
    case 0x141417: m = 0xFFFFFF; break;
    case 0x16161A: m = 0xF2F2F5; break;
    case 0x16221C: m = 0xE4F4EB; break;
    case 0x17171B: m = 0xE6E6EB; break;  // segmented track, hover
    case 0x17171C: m = 0xFFFFFF; break;  // dialogs
    case 0x18181C: m = 0xF0F0F3; break;
    case 0x1A1A1F: m = 0xFFFFFF; break;  // buttons
    case 0x1B2A3D: m = 0xDCE9FB; break;  // selected tile
    case 0x1F1F24: m = 0xE3E3E8; break;  // dividers
    case 0x1F1F25: m = 0xEFEFF3; break;
    case 0x202026: m = 0xECECF0; break;
    case 0x221D14: m = 0xFBF2E0; break;
    case 0x222227: m = 0xDCDCE2; break;
    case 0x222228: m = 0xEDEDF1; break;
    case 0x22222A: m = 0xE8E8ED; break;
    case 0x234032: m = 0xB9DEC9; break;
    case 0x241716: m = 0xFBE7E3; break;
    case 0x24242A: m = 0xEDEDF1; break;  // button hover
    case 0x26262C: m = 0xDEDEE3; break;
    case 0x2A2A31: m = 0xD6D6DC; break;
    case 0x2C2C33: m = 0xD6D6DC; break;
    case 0x2E2E36: m = 0xFFFFFF; break;  // selected segment
    case 0x34343C: m = 0xC2C2CA; break;  // borders, switch off
    case 0x3A3A42: m = 0xBDBDC5; break;
    case 0x3FCF8E: m = 0x16915A; break;
    case 0x40331F: m = 0xE9D3A8; break;
    case 0x4A2522: m = 0xE8B4AA; break;
    case 0x4A4A52: m = 0xB0B0B8; break;
    case 0x4C9BFF: m = 0x1F6FE0; break;  // accent
    case 0x5E5E66: m = 0x9A9AA3; break;
    case 0x6AAEFF: m = 0x3D86F0; break;
    case 0x6E6E78: m = 0x8E8E98; break;
    case 0x8A8A93: m = 0x6A6A74; break;
    case 0x8CC0FF: m = 0x0B57C2; break;
    case 0x9A9AA3: m = 0x62626C; break;
    case 0xA3A3AC: m = 0x55555F; break;
    case 0xB5C9BE: m = 0x2F6B4C; break;
    case 0xC9C9D1: m = 0x3A3A42; break;
    case 0xE6E6EA: m = 0x18181B; break;  // text
    case 0xE9B4AA: m = 0x9A3A2A; break;
    case 0xF2765C: m = 0xC4402A; break;
    case 0xF2B14C: m = 0x9A5B00; break;
    case 0xFF8A80: m = 0xC62828; break;
    case 0xFFFFFD: m = 0x18181B; break;  // live dot on the curve
    case 0xFFFFFE: m = 0x18181B; break;  // text on selected items
    case 0x0B0B0D: m = 0xFFFFFF; break;  // text on the accent button
    default: return c;
  }
  return a | m;
}
static COLORREF TRGB(ARGB c) {
  ARGB t = T(c);
  return RGB((t >> 16) & 0xFF, (t >> 8) & 0xFF, t & 0xFF);
}

static void roundPath(GraphicsPath& p, RectF r, float rad) {
  rad = min(rad, min(r.Width, r.Height) / 2);
  float d = rad * 2;
  if (d <= 0) { p.AddRectangle(r); return; }
  p.AddArc(r.X, r.Y, d, d, 180, 90);
  p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
  p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
  p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
  p.CloseFigure();
}

struct Painter;
static void appTile(Painter& p, float x, float y, float size);

struct Painter {
  Graphics& g;
  void fill(RectF r, ARGB c, float rad = 0) {
    SolidBrush b{Color(T(c))};
    if (rad <= 0) { g.FillRectangle(&b, r); return; }
    GraphicsPath p;
    roundPath(p, r, rad);
    g.FillPath(&b, &p);
  }
  void stroke(RectF r, ARGB c, float rad, float w = 1) {
    Pen pen{Color(T(c)), w};
    GraphicsPath p;
    roundPath(p, r, rad);
    g.DrawPath(&pen, &p);
  }
  void circle(float cx, float cy, float r, ARGB c) {
    SolidBrush b{Color(T(c))};
    g.FillEllipse(&b, cx - r, cy - r, 2 * r, 2 * r);
  }
  // align: 0 left, 1 center, 2 right
  void text(const std::wstring& s, float px, bool medium, ARGB c, RectF r, int align = 0, bool wrap = false, bool vcenter = true) {
    StringFormat f;
    f.SetAlignment(align == 0 ? StringAlignmentNear : align == 1 ? StringAlignmentCenter : StringAlignmentFar);
    f.SetLineAlignment(vcenter ? StringAlignmentCenter : StringAlignmentNear);
    if (!wrap) f.SetFormatFlags(StringFormatFlagsNoWrap), f.SetTrimming(StringTrimmingEllipsisCharacter);
    SolidBrush b{Color(T(c))};
    float top, bottom;
    if (vcenter && !wrap && capBox(px, medium, top, bottom)) {
      // Windows centers the font's whole line box, which leaves the letters a little high.
      // Instead, put the middle of the capital letters on the middle of the box.
      f.SetLineAlignment(StringAlignmentNear);
      float y = r.Y + r.Height / 2 - (top + bottom) / 2;
      g.DrawString(s.c_str(), -1, font(px, medium), RectF(r.X, y, r.Width, r.Height + (r.Y + r.Height - y)), &f, &b);
      return;
    }
    g.DrawString(s.c_str(), -1, font(px, medium), r, &f, &b);
  }
  // Where a capital letter's top and the baseline fall below the top of a line drawn at y = 0 (cached per size).
  static bool capBox(float px, bool medium, float& top, float& bottom) {
    FontFamily* fam = medium ? gMedium : gRegular;
    auto& cache = gCapCache;  // cleared when the language (and so the font) changes
    auto key = std::make_pair((int)std::lround(px * 4), medium);
    auto it = cache.find(key);
    if (it == cache.end()) {
      std::pair<float, float> v{-1.f, -1.f};
      if (fam) {
        GraphicsPath path;
        StringFormat f;
        path.AddString(L"H", -1, fam, FontStyleRegular, px, PointF(0, 0), &f);
        RectF bb;
        path.GetBounds(&bb);
        if (bb.Height > 0) v = {bb.Y, bb.Y + bb.Height};
      }
      it = cache.emplace(key, v).first;
    }
    if (it->second.first < 0) return false;
    top = it->second.first, bottom = it->second.second;
    return true;
  }
  float measure(const std::wstring& s, float px, bool medium) {
    RectF out;
    StringFormat f(StringFormat::GenericTypographic());
    f.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces);
    g.MeasureString(s.c_str(), -1, font(px, medium), PointF(0, 0), &f, &out);
    return out.Width;
  }
  float textHeight(const std::wstring& s, float px, bool medium, float width) {
    RectF out;
    g.MeasureString(s.c_str(), -1, font(px, medium), RectF(0, 0, width, 10000), nullptr, &out);
    return out.Height;
  }
  void icon(int id, float x, float y, float size, ARGB c, float strokeW = 2) {
    const icons::Icon& ic = icons::kIcons[id];
    float s = size / 24.f;
    GraphicsPath path;
    PointF cur(0, 0), start(0, 0);
    bool open = false;
    for (int i = 0; i < ic.count;) {
      int op = (int)ic.data[i++];
      if (op == 0) {
        if (open) path.StartFigure();
        cur = start = PointF(x + ic.data[i] * s, y + ic.data[i + 1] * s);
        i += 2;
        open = true;
      } else if (op == 1) {
        PointF p(x + ic.data[i] * s, y + ic.data[i + 1] * s);
        path.AddLine(cur, p);
        cur = p;
        i += 2;
      } else if (op == 2) {
        PointF p1(x + ic.data[i] * s, y + ic.data[i + 1] * s), p2(x + ic.data[i + 2] * s, y + ic.data[i + 3] * s),
            p3(x + ic.data[i + 4] * s, y + ic.data[i + 5] * s);
        path.AddBezier(cur, p1, p2, p3);
        cur = p3;
        i += 6;
      } else {
        path.CloseFigure();
        cur = start;
      }
    }
    Pen pen{Color(T(c)), strokeW * s};
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, &path);
  }
};

// ================================================================ base window

// The app icon: a rounded tile with the Tabler "writing" glyph. Dark or light with the app.
static void appTile(Painter& p, float x, float y, float size) {
  float k = size / 128.f;
  RectF r(x + 4 * k, y + 4 * k, 120 * k, 120 * k);
  p.fill(r, 0xFF131317, 28 * k);
  p.stroke(r, 0xFF131318, 28 * k, max(1.f, 2 * k));
  p.icon(icons::I_writing, x + 28 * k, y + 28 * k, 72 * k, 0xFF4C9BFF, 1.8f);
}

struct HitRegion {
  RectF r;
  int id;
};

struct TpWindow {
  HWND hwnd = nullptr;
  float dipW = 400, dipH = 300;
  std::vector<HitRegion> regions;
  int hover = -1, pressed = -1;
  bool tracking = false;
  virtual ~TpWindow() {}
  virtual void paint(Painter& p) = 0;
  virtual void click(int id) = 0;
  virtual bool msg(UINT, WPARAM, LPARAM, LRESULT&) { return false; }
  virtual void closeRequested() { ShowWindow(hwnd, SW_HIDE); }
  float scale() {
    typedef UINT(WINAPI * F)(HWND);
    static F f = (F)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    return (f && hwnd ? f(hwnd) : 96) / 96.f;
  }
  void add(RectF r, int id) { regions.push_back({r, id}); }
  int hit(float x, float y) {
    for (auto it = regions.rbegin(); it != regions.rend(); ++it)
      if (it->r.Contains(x, y)) return it->id;
    return -1;
  }
  void redraw() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }
  void resize(float w, float h) {
    dipW = w;
    dipH = h;
    float s = scale();
    RECT rc;
    GetWindowRect(hwnd, &rc);
    SetWindowPos(hwnd, nullptr, 0, 0, (int)std::lround(w * s), (int)std::lround(h * s), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  void centerOnScreen() {
    float s = scale();
    Monitor m = pickMonitor(L"");
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromPoint({m.rc.left, m.rc.top}, MONITOR_DEFAULTTOPRIMARY), &mi);
    int w = (int)std::lround(dipW * s), h = (int)std::lround(dipH * s);
    RECT wa = mi.rcWork;
    SetWindowPos(hwnd, nullptr, wa.left + (wa.right - wa.left - w) / 2, wa.top + (wa.bottom - wa.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
  }
  void show() {
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    redraw();
  }

  // common title bar: returns its height
  void titleBar(Painter& p, const std::wstring& title, bool minimize) {
    p.fill(RectF(0, 0, dipW, 40), C_TITLE);
    p.fill(RectF(0, 39, dipW, 1), C_LINE);
    appTile(p, 13, 11, 18);
    p.text(title, 13, true, C_TEXT, RectF(40, 0, dipW - 40 - (minimize ? 100 : 54), 40));
    float x = dipW - 46;
    if (hover == 9001) p.fill(RectF(x, 0, 46, 40), 0xFFC42B1C);
    p.icon(icons::I_close, x + 15, 12, 16, C_TEXT, 1.6f);
    add(RectF(x, 0, 46, 40), 9001);
    if (minimize) {
      x -= 46;
      if (hover == 9002) p.fill(RectF(x, 0, 46, 40), 0xFF2A2A31);
      p.icon(icons::I_minimize, x + 15, 12, 16, C_TEXT, 1.6f);
      add(RectF(x, 0, 46, 40), 9002);
    }
  }

  // button helper
  void button(Painter& p, RectF r, const std::wstring& label, int id, bool primary) {
    bool h = hover == id;
    if (primary) p.fill(r, h ? 0xFF6AAEFF : C_ACCENT, 8);
    else {
      p.fill(r, h ? 0xFF24242A : C_BTN, 8);
      p.stroke(r, C_BTN_BORDER, 8);
    }
    p.text(label, 13, true, primary ? 0xFF0B0B0D : C_TEXT, r, 1);
    add(r, id);
  }

  void toggle(Painter& p, float x, float cy, bool on, int id) {
    RectF t(x, cy - 11, 40, 22);
    p.fill(t, on ? C_ACCENT : 0xFF34343C, 11);
    p.circle(on ? x + 29 : x + 11, cy, 8, 0xFFFFFFFF);
    add(RectF(x - 8, cy - 18, 56, 36), id);
  }
};

static LRESULT CALLBACK tpProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  TpWindow* w = (TpWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (m == WM_NCCREATE) {
    w = (TpWindow*)((CREATESTRUCTW*)lp)->lpCreateParams;
    w->hwnd = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)w);
  }
  if (!w) return DefWindowProcW(h, m, wp, lp);
  LRESULT res = 0;
  if (w->msg(m, wp, lp, res)) return res;
  float s = w->scale();
  switch (m) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      RECT rc;
      GetClientRect(h, &rc);
      HDC mem = CreateCompatibleDC(dc);
      HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
      HGDIOBJ old = SelectObject(mem, bmp);
      {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.ScaleTransform(s, s);
        Painter p{g};
        w->regions.clear();
        p.fill(RectF(0, 0, w->dipW + 2, w->dipH + 2), C_BG);
        w->paint(p);
      }
      BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old);
      DeleteObject(bmp);
      DeleteDC(mem);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_NCHITTEST: {
      POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
      ScreenToClient(h, &pt);
      if (pt.y < 40 * s && w->hit(pt.x / s, pt.y / s) < 0) return HTCAPTION;
      return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
      int id = w->hit((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      if (!w->tracking) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        w->tracking = true;
      }
      if (id != w->hover) { w->hover = id; w->redraw(); }
      return 0;
    }
    case WM_MOUSELEAVE:
      w->tracking = false;
      if (w->hover != -1) { w->hover = -1; w->redraw(); }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && w->hover >= 0) {
        SetCursor(LoadCursor(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN:
      w->pressed = w->hit((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      return 0;
    case WM_LBUTTONUP: {
      int id = w->hit((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      if (id >= 0 && id == w->pressed) {
        if (id == 9001) w->closeRequested();
        else if (id == 9002) ShowWindow(h, SW_HIDE);
        else w->click(id);
        w->redraw();
      }
      w->pressed = -1;
      return 0;
    }
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE) { w->closeRequested(); return 0; }
      break;
    case WM_DPICHANGED: {
      RECT* r = (RECT*)lp;
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      w->redraw();
      return 0;
    }
    case WM_CLOSE:
      w->closeRequested();
      return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}

static void createTpWindow(TpWindow* w, const wchar_t* title, bool topmost) {
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = tpProc;
    wc.hInstance = gInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = gAppIconBig;
    wc.hIconSm = gAppIconSmall;
    wc.lpszClassName = L"SlateWindow";
    RegisterClassExW(&wc);
    registered = true;
  }
  CreateWindowExW(topmost ? WS_EX_TOPMOST : 0, L"SlateWindow", title, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                  (int)w->dipW, (int)w->dipH, nullptr, nullptr, gInst, w);
  // Rounded corners + dark frame on Windows 11.
  DWORD corner = 2;  // DWMWCP_ROUND
  DwmSetWindowAttribute(w->hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof corner);
  BOOL dark = !gLight;
  DwmSetWindowAttribute(w->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
  w->centerOnScreen();
}

// ================================================================ helpers shared by windows

// The desktop, in pixels.
static RECT desktopRect() {
  int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
  return RECT{x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

// What the pen maps to right now: the app's own area, the main window's custom area, or the monitor.
struct PenTarget {
  RECT rc;
  bool custom;      // a custom area is in use
  bool hasCustom;   // one applies here (even if a tablet button switched to the whole monitor)
  int number;       // monitor number when not custom
};
static PenTarget penTarget() {
  std::wstring dev;
  bool custom;
  tp::Area a;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    dev = gSet.monitor;
    custom = gSet.customArea;
    a = gSet.area;
  }
  {
    std::lock_guard<std::mutex> l(gProfMu);
    int i = gActive;
    if (i > 0 && i < (int)gProfiles.list.size()) {
      const tp::Profile& p = gProfiles.list[i];
      if (p.areaMode == tp::AREA_MONITOR) custom = false;
      else if (p.areaMode == tp::AREA_CUSTOM) custom = true, a = p.area;
    }
  }
  Monitor m = pickMonitor(dev);
  PenTarget t{m.rc, false, false, m.number};
  if (custom && a.valid()) {
    RECT d = desktopRect();
    RECT r{max<LONG>(a.l, d.left), max<LONG>(a.t, d.top), min<LONG>(a.r, d.right), min<LONG>(a.b, d.bottom)};
    if (r.right - r.left >= 64 && r.bottom - r.top >= 64) {
      t.hasCustom = true;
      if (!gAreaFull) t.rc = r, t.custom = true;
    }
  }
  return t;
}

static void applyMonitor() {
  PenTarget t = penTarget();
  gInj.setMonitor(t.rc);
  // Monitor 0 tells the tablet it is a custom area. Only sent when it changes (this runs on every app switch).
  static std::mutex mu;
  static int lastW = -1, lastH = -1, lastN = -1;
  std::lock_guard<std::mutex> l(mu);
  int w = t.rc.right - t.rc.left, h = t.rc.bottom - t.rc.top, n = t.custom ? 0 : t.number;
  if (gServer && (w != lastW || h != lastH || n != lastN)) {
    gServer->setMonitor(w, h, n);
    lastW = w, lastH = h, lastN = n;
  }
}

static std::string netName(bool usb) { return S8(usb ? str::net_usb : str::net_wifi); }

static void updateTray();
static void showBalloon(const std::wstring& title, const std::wstring& text);
struct MainWindow;
struct PairedWindow;
struct PairWindow;
struct LogWindow;
struct AboutWindow;
struct WebWindow;
static MainWindow* gMain;
static PairedWindow* gPaired;
static PairWindow* gPair;
static void openPenSettings();
static void openLog();
static void openAbout();
static void openPaired();
static void openWeb();

// True when Slate is running as administrator (for example, started from the installer's last page).
static bool runningAsAdmin() {
  HANDLE tok = nullptr;
  TOKEN_ELEVATION e{};
  DWORD n = 0;
  bool admin = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok) && GetTokenInformation(tok, TokenElevation, &e, sizeof e, &n) && e.TokenIsElevated;
  if (tok) CloseHandle(tok);
  return admin;
}

// The user guide: the PDF next to Slate.exe, or the copy on GitHub if it's missing.
static void openHelp() {
  std::wstring pdf = gExeDir + L"\\Slate-User-Guide.pdf";
  auto& log = tp::Log::get();
  if (GetFileAttributesW(pdf.c_str()) != INVALID_FILE_ATTRIBUTES) {
    INT_PTR r;
    if (runningAsAdmin()) {
      // A PDF app started by an administrator program opens hidden (Acrobat does), so let Explorer
      // open the guide as the signed-in user, the same as a double-click.
      wchar_t win[MAX_PATH];
      GetWindowsDirectoryW(win, MAX_PATH);
      std::wstring explorer = std::wstring(win) + L"\\explorer.exe", arg = L"\"" + pdf + L"\"";
      r = (INT_PTR)ShellExecuteW(nullptr, L"open", explorer.c_str(), arg.c_str(), nullptr, SW_SHOWNORMAL);
      log.pc(std::string("Help: opening the user guide through Explorer (Slate is running as administrator)") + (r > 32 ? "" : ", failed: " + std::to_string((long long)r)));
    } else {
      r = (INT_PTR)ShellExecuteW(nullptr, L"open", pdf.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      log.pc(r > 32 ? std::string("Help: opening the user guide") : "Help: couldn't open the user guide (error " + std::to_string((long long)r) + "), opening the online copy");
    }
    if (r > 32) return;
  } else {
    log.pc("Help: the user guide isn't next to Slate.exe, opening the online copy");
  }
  ShellExecuteW(nullptr, L"open", L"https://github.com/BIGDAMNHERO6/slate/blob/main/docs/Slate-User-Guide.pdf", nullptr, nullptr, SW_SHOWNORMAL);
}
static std::vector<std::string> localAddresses();
static void applyTheme();
static void redrawAll();
static void quitApp();

// ================================================================ main window

static void setMainArea(bool custom, bool pickNew);
static void pickArea(const tp::Area& start, std::function<void(tp::Area)> done);
static void switchArea();

// The custom area on a monitor map: a blue box kept inside the monitor tiles it covers, never past their edges.
static void drawAreaOnMap(Painter& p, const RectF& ar, const std::vector<RectF>& tiles) {
  for (const RectF& mr : tiles) {
    RectF inner(mr.X + 2, mr.Y + 2, mr.Width - 4, mr.Height - 4);  // inside the tile's border
    RectF piece;
    if (!RectF::Intersect(piece, inner, ar) || piece.Width < 2 || piece.Height < 2) continue;
    p.fill(piece, 0x474C9BFF);
    p.stroke(RectF(piece.X + 1, piece.Y + 1, piece.Width - 2, piece.Height - 2), C_ACCENT, 0, 2.f);
  }
}

struct MainWindow : TpWindow {
  MainWindow() { dipW = 460; dipH = kBaseH; }
  static constexpr float kBaseH = 824;  // fits a 1080p screen at 125%
  std::wstring addr;
  bool addrCopied = false;

  void closeRequested() override {
    ShowWindow(hwnd, SW_HIDE);
    bool shown;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      shown = gSet.firstCloseShown;
      gSet.firstCloseShown = true;
      gSet.save();
    }
    if (!shown) showBalloon(S(str::win_title), S(str::tray_firstclose));
  }

  void paint(Painter& p) override {
    titleBar(p, S(str::win_title), true);
    float x = 20, wdt = dipW - 40, y = 58;
    tp::Status st = gServer ? gServer->status() : tp::Status();

    // status card
    ARGB bg = 0xFF17171B, border = 0xFF2A2A31, dot = 0xFF6E6E78;
    std::wstring title, detail;
    ARGB detailColor = 0xFFB5C9BE;
    if (st.connected && st.nodata) {
      bg = 0xFF221D14; border = 0xFF40331F; dot = C_AMBER;
      title = S(str::win_status_nodata);
      detailColor = C_TEXT2;
    } else if (st.connected) {
      bg = 0xFF16221C; border = 0xFF234032; dot = C_GREEN;
      title = S(st.background ? str::win_status_background : str::win_status_connected);
      std::string d = S8(st.charging ? str::win_status_connected_detail_charging : str::win_status_connected_detail);
      detail = W(tp::fmt(d, {{"device", st.device}, {"net", netName(st.usb)},
                             {"ms", st.rttMs >= 0 ? std::to_string(max(1, st.rttMs / 2)) : std::string("–")},
                             {"n", st.battery >= 0 ? std::to_string(st.battery) : std::string("–")}}));
    } else if (st.reconnecting) {
      bg = 0xFF221D14; border = 0xFF40331F; dot = C_AMBER;
      title = S(st.nodata ? str::win_status_nodata : str::win_status_reconnecting);
      detailColor = C_TEXT2;
    } else {
      title = S(str::win_status_waiting);
      detail = S(str::win_status_waiting_detail);
      detailColor = C_TEXT2;
      if (!st.error.empty()) {
        bg = 0xFF241716; border = 0xFF4A2522; dot = C_RED;
        detailColor = 0xFFE9B4AA;
        if (st.error == "err.port") detail = W(tp::fmt(S8(str::err_port), {{"port", std::to_string(st.errorPort)}}));
        else if (st.error == "err.adbmissing") detail = S(str::err_adbmissing);
      }
    }
    RectF card(x, y, wdt, 64);
    p.fill(card, bg, 10);
    p.stroke(card, border, 10);
    p.circle(x + 21, y + 32, 5, dot);
    if (detail.empty()) {
      p.text(title, 15, true, C_TEXT, RectF(x + 38, y, wdt - 50, 64));
    } else {
      p.text(title, 15, true, C_TEXT, RectF(x + 38, y + 12, wdt - 50, 20));
      p.text(detail, 12.5f, false, detailColor, RectF(x + 38, y + 33, wdt - 50, 20));
    }
    y += 64 + 8;

    // This PC's address (for "Enter PC address" on the tablet, e.g. on a hotspot)
    {
      auto ips = localAddresses();
      std::string joined;
      for (size_t i = 0; i < ips.size() && i < 3; i++) joined += (i ? "  ·  " : "") + ips[i];
      addr = W(ips.empty() ? std::string() : ips[0]);
      if (!ips.empty()) {
        std::wstring t = W(tp::fmt(S8(str::win_address), {{"ip", joined}}));
        RectF ar(x, y, wdt, 26);
        if (hover == 32) p.fill(ar, 0xFF17171B, 6);
        p.text(addrCopied ? S(str::log_copied) : t, 12.5f, false, hover == 32 ? C_TEXT : C_TEXT2, RectF(x + 4, y, wdt - 8, 26));
        add(ar, 32);
      }
    }
    y += 26 + 12;

    // monitor picker
    p.text(S(str::win_monitor_section), 11, true, C_TEXT3, RectF(x, y, wdt, 16));
    y += 24;
    const float boxH = 110, lineH = 26;  // the line about the choice sits inside the box, at the bottom
    RectF area(x, y, wdt, boxH);
    p.fill(area, C_TITLE, 10);
    p.stroke(area, C_LINE, 10);
    auto mons = listMonitors();
    std::wstring selDev;
    bool custom;
    tp::Area carea;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      selDev = gSet.monitor;
      custom = gSet.customArea && gSet.area.valid();
      carea = gSet.area;
    }
    bool switched = custom && gAreaFull;
    Monitor sel = pickMonitor(selDev);
    if (!mons.empty()) {
      LONG l = mons[0].rc.left, t = mons[0].rc.top, r = mons[0].rc.right, b = mons[0].rc.bottom;
      for (auto& m : mons) { l = min(l, m.rc.left); t = min(t, m.rc.top); r = max(r, m.rc.right); b = max(b, m.rc.bottom); }
      float mapH = boxH - lineH - 12;
      float sc = min((wdt - 28) / (float)(r - l), (mapH - 4) / (float)(b - t));
      float ox = x + (wdt - (r - l) * sc) / 2, oy = y + 12 + (mapH - (b - t) * sc) / 2;
      std::vector<RectF> tiles;
      for (size_t i = 0; i < mons.size(); i++) {
        auto& m = mons[i];
        RectF mr(ox + (m.rc.left - l) * sc + 3, oy + (m.rc.top - t) * sc + 3, (m.rc.right - m.rc.left) * sc - 6, (m.rc.bottom - m.rc.top) * sc - 6);
        tiles.push_back(mr);
        bool on = m.device == sel.device && (!custom || switched);
        bool h = hover == (int)(10 + i);
        p.fill(mr, on ? 0xFF1B2A3D : (h ? 0xFF222228 : C_BTN), 6);
        p.stroke(mr, on ? C_ACCENT : C_BTN_BORDER, 6, on ? 2.f : 1.f);
        float cy = mr.Y + mr.Height / 2;
        bool tag = m.primary && mr.Height >= 44;
        p.text(std::to_wstring(m.number), 17, true, on ? 0xFFFFFFFE : C_TEXT2, RectF(mr.X, cy - (tag ? 16 : 11), mr.Width, 22), 1);
        if (tag) p.text(S(str::win_monitor_main), 11, false, on ? 0xFFFFFFFE : C_TEXT2, RectF(mr.X, cy + 4, mr.Width, 14), 1);
        add(mr, (int)(10 + i));
      }
      // the custom area, where it sits on the desktop: only while it's in use
      if (custom && !switched)
        drawAreaOnMap(p, RectF(ox + (carea.l - l) * sc, oy + (carea.t - t) * sc, carea.w() * sc, carea.h() * sc), tiles);
    }
    {
      std::string line;
      if (custom && !switched) {
        line = tp::fmt(S8(str::area_line), {{"w", std::to_string(carea.w())}, {"h", std::to_string(carea.h())}});
      } else if (switched) {
        line = S8(str::area_switched);
      } else {
        int w = sel.rc.right - sel.rc.left, hgt = sel.rc.bottom - sel.rc.top;
        line = tp::fmt(S8(sel.primary ? str::win_monitor_line_main : str::win_monitor_line),
                       {{"n", std::to_string(sel.number)}, {"w", std::to_string(w)}, {"h", std::to_string(hgt)}});
      }
      p.text(W(line), 12.5f, false, C_TEXT2, RectF(x + 12, y + boxH - lineH - 2, wdt - 24, lineH), 1);
    }
    y += boxH + 10;
    // Whole monitor | Custom area, and Choose area
    {
      str::Id opts[] = {str::area_whole, str::area_custom};
      float cw = p.measure(S(str::area_choose), 13, true) + 32;
      float segW = wdt - cw - 10;
      RectF track(x, y, segW, 38);
      p.fill(track, 0xFF17171B, 8);
      float ow = (segW - 6) / 2;
      for (int i = 0; i < 2; i++) {
        RectF o(x + 3 + i * ow, y + 3, ow, 32);
        bool on = (i == 1) == custom;
        if (on) p.fill(o, 0xFF2E2E36, 6);
        else if (hover == 36 + i) p.fill(o, 0xFF202026, 6);
        p.text(S(opts[i]), 13, true, on ? 0xFFFFFFFE : C_TEXT2, o, 1);
        add(o, 36 + i);
      }
      button(p, RectF(x + wdt - cw, y, cw, 38), S(str::area_choose), 38, false);
    }
    y += 38 + 12;

    // toggles
    bool startup = getStartup();
    bool wifi, usb;
    std::string lang;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      wifi = gSet.wifi;
      usb = gSet.usb;
      lang = gSet.lang;
    }
    struct T { str::Id label; bool on; int id; } rows[] = {
        {str::win_toggle_startup, startup, 20}, {str::win_toggle_wifi, wifi, 21}, {str::win_toggle_usb, usb, 22}};
    for (auto& r : rows) {
      p.text(S(r.label), 14, false, C_TEXT, RectF(x, y, wdt - 60, 46));
      toggle(p, x + wdt - 44, y + 23, r.on, r.id);
      p.fill(RectF(x, y + 45, wdt, 1), 0xFF1F1F24);
      y += 46;
    }
    // appearance row: System / Light / Dark
    {
      std::string ap;
      {
        std::lock_guard<std::mutex> l(gSetMu);
        ap = gSet.appearance;
      }
      p.text(S(str::set_appearance_label), 14, false, C_TEXT, RectF(x, y, wdt / 2, 46));
      str::Id opts[] = {str::set_appearance_system, str::set_appearance_light, str::set_appearance_dark};
      const char* keys[] = {"system", "light", "dark"};
      float widths[3], total = 6;
      for (int i = 0; i < 3; i++) total += (widths[i] = p.measure(S(opts[i]), 13, true) + 24) + (i ? 3 : 0);
      RectF track(x + wdt - total, y + 7, total, 32);
      p.fill(track, 0xFF17171B, 8);
      float ox = track.X + 3;
      for (int i = 0; i < 3; i++) {
        RectF o(ox, y + 10, widths[i], 26);
        bool on = ap == keys[i] || (ap.empty() && i == 0);
        if (on) p.fill(o, 0xFF2E2E36, 6);
        else if (hover == 24 + i) p.fill(o, 0xFF202026, 6);
        p.text(S(opts[i]), 13, true, on ? 0xFFFFFFFE : C_TEXT2, o, 1);
        add(o, 24 + i);
        ox += widths[i] + 3;
      }
      p.fill(RectF(x, y + 45, wdt, 1), 0xFF1F1F24);
      y += 46;
    }
    // language row
    {
      std::wstring val = S(str::win_language_system);
      for (int i = 0; i < str::kLocaleCount; i++)
        if (lang == str::kLocales[i]) val = W(str::kNativeNames[i]);
      RectF rr(x, y, wdt, 46);
      if (hover == 23) p.fill(rr, 0xFF17171B, 6);
      p.text(S(str::win_language_label), 14, false, C_TEXT, RectF(x, y, wdt / 2, 46));
      p.text(val + L"  ›", 14, false, C_TEXT2, RectF(x + wdt / 2, y, wdt / 2 - 4, 46), 2);
      add(rr, 23);
      p.fill(RectF(x, y + 45, wdt, 1), 0xFF1F1F24);
      y += 46;
    }
    y += 16;
    float bw = (wdt - 10) / 2;
    button(p, RectF(x, y, bw, 40), S(str::win_btn_pensettings), 30, false);
    button(p, RectF(x + bw + 10, y, bw, 40), S(str::win_btn_paired), 31, false);
    button(p, RectF(x, y + 50, bw, 40), S(str::win_btn_log), 33, false);
    button(p, RectF(x + bw + 10, y + 50, bw, 40), S(str::win_btn_about), 34, false);
    button(p, RectF(x, y + 100, bw, 40), S(str::web_btn), 35, false);
    button(p, RectF(x + bw + 10, y + 100, bw, 40), S(str::win_btn_help), 40, false);
    // footer
    p.text(W(tp::fmt(S8(str::win_footer_version), {{"version", kVersion}})), 12, false, 0xFF8A8A93, RectF(x, dipH - 34, wdt / 2, 20));
    std::string upd;
    {
      std::lock_guard<std::mutex> l(gUpdMu);
      upd = gUpdate;
    }
    if (upd.empty()) {
      p.text(S(str::win_footer_tray), 12, false, 0xFF8A8A93, RectF(x + wdt / 2, dipH - 34, wdt / 2, 20), 2);
    } else {
      // a newer version: "Slate 1.3.0 is available" with a download icon, opens the itch.io page
      std::wstring t = W(tp::fmt(S8(str::update_notify_title), {{"version", upd}}));
      float tw = min(wdt * 0.5f - 26, p.measure(t, 12.5f, true) + 4);
      RectF lr(x + wdt - tw - 22, dipH - 38, tw + 22, 28);
      if (hover == 39) p.fill(lr, 0xFF1B2A3D, 6);
      p.icon(icons::I_download, lr.X + 2, dipH - 32, 16, hover == 39 ? 0xFF6AAEFF : C_ACCENT);
      p.text(t, 12.5f, true, hover == 39 ? 0xFF6AAEFF : C_ACCENT, RectF(lr.X + 22, dipH - 38, tw, 28), 2);
      add(lr, 39);
    }
  }

  void click(int id) override {
    if (id >= 10 && id < 20) {
      auto mons = listMonitors();
      size_t i = id - 10;
      if (i < mons.size()) {
        std::lock_guard<std::mutex> l(gSetMu);
        gSet.monitor = mons[i].device;
        gSet.customArea = false;
        gSet.save();
      }
      gAreaFull = false;
      applyMonitor();
    } else if (id == 36 || id == 37) {
      setMainArea(id == 37, false);
    } else if (id == 38) {
      setMainArea(true, true);
    } else if (id == 39) {
      ShellExecuteW(hwnd, L"open", W(tp::kItchPage).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == 20) {
      setStartup(!getStartup());
    } else if (id == 21 || id == 22) {
      std::lock_guard<std::mutex> l(gSetMu);
      if (id == 21) gSet.wifi = !gSet.wifi;
      else gSet.usb = !gSet.usb;
      gSet.save();
      gServer->setWifiAllowed(gSet.wifi);
      gServer->setUsbAllowed(gSet.usb);
      gAdb.setEnabled(gSet.usb);
    } else if (id == 23) {
      languageMenu();
    } else if (id >= 24 && id <= 26) {
      const char* keys[] = {"system", "light", "dark"};
      {
        std::lock_guard<std::mutex> l(gSetMu);
        gSet.appearance = keys[id - 24];
        gSet.save();
      }
      applyTheme();
    } else if (id == 30) {
      openPenSettings();
    } else if (id == 31) {
      openPaired();
    } else if (id == 32 && !addr.empty()) {
      if (OpenClipboard(hwnd)) {
        EmptyClipboard();
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (addr.size() + 1) * sizeof(wchar_t));
        if (g) {
          memcpy(GlobalLock(g), addr.c_str(), (addr.size() + 1) * sizeof(wchar_t));
          GlobalUnlock(g);
          SetClipboardData(CF_UNICODETEXT, g);
        }
        CloseClipboard();
        addrCopied = true;
        SetTimer(hwnd, 5, 1500, nullptr);
      }
    } else if (id == 33) {
      openLog();
    } else if (id == 34) {
      openAbout();
    } else if (id == 40) {
      openHelp();
    } else if (id == 35) {
      openWeb();
    }
    redraw();
  }

  void languageMenu() {
    HMENU m = CreatePopupMenu();
    std::string cur;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      cur = gSet.lang;
    }
    AppendMenuW(m, MF_STRING | (cur.empty() ? MF_CHECKED : 0), 100, S(str::win_language_system).c_str());
    for (int i = 0; i < str::kLocaleCount; i++)
      AppendMenuW(m, MF_STRING | (cur == str::kLocales[i] ? MF_CHECKED : 0), 101 + i, W(str::kNativeNames[i]).c_str());
    POINT pt;
    GetCursorPos(&pt);
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(m);
    if (r >= 100) {
      {
        std::lock_guard<std::mutex> l(gSetMu);
        gSet.lang = r == 100 ? "" : str::kLocales[r - 101];
        gSet.save();
      }
      applyLanguage();
      updateTray();
      redrawAll();
    }
  }

  bool msg(UINT m, WPARAM wp, LPARAM, LRESULT& res) override {
    if (m == WM_TIMER && wp == 5) {
      KillTimer(hwnd, 5);
      addrCopied = false;
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_DISPLAYCHANGE) {
      applyMonitor();
      redraw();
      res = 0;
      return true;
    }
    return false;
  }
};

// ================================================================ pairing window

// ================================================================ pen area picker
// A see-through layer over the whole desktop: drag a box (or click a window) to choose where the pen maps.
// The chosen box shows the real screen; everything else is dimmed.
struct AreaPicker {
  HWND hwnd = nullptr;
  RECT desk{};                 // desktop, screen pixels
  int W = 0, H = 0;
  HBITMAP dib = nullptr;
  void* bits = nullptr;
  HDC mem = nullptr;
  RECT sel{};                  // chosen box (screen pixels), empty = none
  RECT hoverWin{};             // window under the mouse (client area), for click-to-pick
  POINT anchor{};
  bool dragging = false, dirty = true;
  float s = 1;                 // panel scale (DPI of the monitor it sits on)
  RECT panelMon{};             // work area the panel sits on
  RectF panel, saveB, cancelB; // panel layout, screen pixels relative to the layer
  int hover = 0;               // 1 save, 2 cancel
  std::function<void(tp::Area)> onSave;

  static bool validBox(const RECT& r) { return r.right - r.left >= 64 && r.bottom - r.top >= 64; }

  void open(const tp::Area& start, std::function<void(tp::Area)> done) {
    onSave = done;
    desk = desktopRect();
    W = desk.right - desk.left;
    H = desk.bottom - desk.top;
    sel = start.valid() ? RECT{start.l, start.t, start.r, start.b} : RECT{};
    hoverWin = RECT{};
    dragging = false;
    // the panel goes on the monitor with the main window
    HMONITOR hm = MonitorFromWindow(gMain && gMain->hwnd ? gMain->hwnd : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(hm, &mi);
    panelMon = mi.rcWork;
    s = gMain ? gMain->scale() : 1.f;
    static bool registered = false;
    if (!registered) {
      WNDCLASSEXW wc{sizeof wc};
      wc.lpfnWndProc = proc;
      wc.hInstance = gInst;
      wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
      wc.lpszClassName = L"SlateAreaPicker";
      RegisterClassExW(&wc);
      registered = true;
    }
    hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"SlateAreaPicker", L"Slate", WS_POPUP, desk.left, desk.top,
                           W, H, nullptr, nullptr, gInst, this);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    HDC sc = GetDC(nullptr);
    dib = CreateDIBSection(sc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    mem = CreateCompatibleDC(sc);
    ReleaseDC(nullptr, sc);
    SelectObject(mem, dib);
    render();
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    SetTimer(hwnd, 1, 15, nullptr);
  }

  void close(bool save) {
    if (!hwnd) return;
    HWND h = hwnd;
    hwnd = nullptr;
    KillTimer(h, 1);
    DestroyWindow(h);
    DeleteDC(mem);
    DeleteObject(dib);
    mem = nullptr;
    dib = nullptr;
    if (save && validBox(sel) && onSave) onSave(tp::Area{(int)sel.left, (int)sel.top, (int)sel.right, (int)sel.bottom});
  }

  // Layer coordinates (0,0 = desktop's top-left).
  RectF local(const RECT& r) { return RectF((REAL)(r.left - desk.left), (REAL)(r.top - desk.top), (REAL)(r.right - r.left), (REAL)(r.bottom - r.top)); }

  void layoutPanel() {
    float pw = 560 * s, ph = 196 * s;
    float px = (panelMon.left + panelMon.right) / 2.f - pw / 2 - desk.left, py = panelMon.top + 28 * s - desk.top;
    RectF p(px, py, pw, ph);
    // keep it off the chosen box
    if (validBox(sel)) {
      RectF b = local(sel);
      if (p.IntersectsWith(b)) p.Y = panelMon.bottom - desk.top - 28 * s - ph;
      if (p.IntersectsWith(b) && b.Y > ph + 60 * s) p.Y = b.Y - ph - 16 * s;
    }
    panel = p;
    saveB = RectF(p.X + pw - (24 + 150) * s, p.Y + ph - (24 + 40) * s, 150 * s, 40 * s);
    cancelB = RectF(saveB.X - 120 * s, saveB.Y, 110 * s, 40 * s);
  }

  void render() {
    dirty = false;
    layoutPanel();
    Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)bits);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(150, 0, 0, 0));
    g.SetCompositingMode(CompositingModeSourceCopy);
    SolidBrush clear(Color(1, 0, 0, 0));  // nearly invisible, but still takes the mouse
    if (validBox(sel)) g.FillRectangle(&clear, local(sel));
    g.SetCompositingMode(CompositingModeSourceOver);
    if (!dragging && hoverWin.right > hoverWin.left && !EqualRect(&hoverWin, &sel)) {
      Pen hp(Color(150, 0x4C, 0x9B, 0xFF), 2 * s);
      hp.SetDashStyle(DashStyleDash);
      RectF r = local(hoverWin);
      g.DrawRectangle(&hp, r.X + 1, r.Y + 1, r.Width - 2, r.Height - 2);
    }
    Painter p{g};
    if (validBox(sel) || dragging) {
      RectF r = local(sel);
      Pen bp(Color(255, 0x4C, 0x9B, 0xFF), 2 * s);
      g.DrawRectangle(&bp, r.X, r.Y, r.Width, r.Height);
      // size, just outside the box's top-left corner (inside if there's no room)
      std::wstring t = std::to_wstring(sel.right - sel.left) + L" × " + std::to_wstring(sel.bottom - sel.top);
      GraphicsState gs = g.Save();
      float lx = r.X, ly = r.Y - 30 * s;
      if (ly < 4) ly = r.Y + 6 * s, lx = r.X + 6 * s;
      g.TranslateTransform(lx, ly);
      g.ScaleTransform(s, s);
      float tw = p.measure(t, 12, true) + 20;
      SolidBrush pill(Color(255, 0x4C, 0x9B, 0xFF));
      g.FillRectangle(&pill, 0.f, 0.f, tw, 24.f);
      p.text(t, 12, true, 0xFF0B0B0D, RectF(0, 0, tw, 24), 1);
      g.Restore(gs);
    }
    // instructions panel
    {
      GraphicsState gs = g.Save();
      g.TranslateTransform(panel.X, panel.Y);
      g.ScaleTransform(s, s);
      RectF box(0, 0, 560, 196);
      p.fill(box, 0xFF17171C, 12);
      p.stroke(box, 0xFF2C2C33, 12);
      p.icon(icons::I_area, 24, 22, 22, C_ACCENT);
      p.text(S(str::area_pick_title), 17, true, C_TEXT, RectF(56, 20, 480, 26));
      float bh = p.textHeight(S(str::area_pick_body), 13, false, 512);
      p.text(S(str::area_pick_body), 13, false, C_TEXT2, RectF(24, 58, 512, bh + 2), 0, true, false);
      p.text(S(str::area_pick_keys), 12, false, 0xFF8A8A93, RectF(24, 196 - 24 - 40, 220, 40));
      bool ok = validBox(sel);
      RectF sb(560 - 24 - 150, 196 - 24 - 40, 150, 40), cb(sb.X - 120, sb.Y, 110, 40);
      p.fill(cb, hover == 2 ? 0xFF24242A : C_BTN, 8);
      p.stroke(cb, C_BTN_BORDER, 8);
      p.text(S(str::sc_btn_cancel), 13, true, C_TEXT, cb, 1);
      p.fill(sb, !ok ? 0xFF26262C : hover == 1 ? 0xFF6AAEFF : C_ACCENT, 8);
      p.text(S(str::area_pick_save), 13, true, ok ? 0xFF0B0B0D : 0xFF6E6E78, sb, 1);
      g.Restore(gs);
    }
    g.Flush();
    POINT src{0, 0}, dst{desk.left, desk.top};
    SIZE sz{W, H};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
  }

  // The window under a screen point (below this layer), as its client area.
  RECT windowAt(POINT pt) {
    struct Ctx { POINT pt; HWND self; RECT out; } c{pt, hwnd, {}};
    EnumWindows(
        [](HWND w, LPARAM lp) -> BOOL {
          Ctx* c = (Ctx*)lp;
          if (w == c->self || !IsWindowVisible(w) || IsIconic(w)) return TRUE;
          BOOL cloaked = FALSE;
          DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
          if (cloaked) return TRUE;
          LONG ex = GetWindowLongW(w, GWL_EXSTYLE);
          if (ex & WS_EX_TRANSPARENT) return TRUE;
          RECT frame;
          if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame))) GetWindowRect(w, &frame);
          if (!PtInRect(&frame, c->pt)) return TRUE;
          wchar_t cls[64] = L"";
          GetClassNameW(w, cls, 64);
          if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
              !wcscmp(cls, L"Shell_SecondaryTrayWnd"))
            return FALSE;  // the desktop or the taskbar: no window here
          RECT cr;
          GetClientRect(w, &cr);
          POINT a{cr.left, cr.top}, b{cr.right, cr.bottom};
          ClientToScreen(w, &a);
          ClientToScreen(w, &b);
          RECT r{max(a.x, frame.left), max(a.y, frame.top), min(b.x, frame.right), min(b.y, frame.bottom)};
          if (validBox(r)) c->out = r;
          return FALSE;
        },
        (LPARAM)&c);
    return c.out;
  }

  RECT clampDesk(RECT r) {
    r.left = max(r.left, desk.left);
    r.top = max(r.top, desk.top);
    r.right = min(r.right, desk.right);
    r.bottom = min(r.bottom, desk.bottom);
    return r;
  }

  int buttonAt(float x, float y) {
    if (saveB.Contains(x, y)) return 1;
    if (cancelB.Contains(x, y)) return 2;
    return 0;
  }

  LRESULT handle(UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
      case WM_TIMER:
        if (dirty) render();
        return 0;
      case WM_SETCURSOR: {
        POINT pt;
        GetCursorPos(&pt);
        bool overPanel = panel.Contains((REAL)(pt.x - desk.left), (REAL)(pt.y - desk.top));
        SetCursor(LoadCursor(nullptr, overPanel && !dragging ? IDC_ARROW : IDC_CROSS));
        return TRUE;
      }
      case WM_MOUSEMOVE: {
        POINT pt;
        GetCursorPos(&pt);
        float lx = (float)(pt.x - desk.left), ly = (float)(pt.y - desk.top);
        if (dragging) {
          RECT r{min(anchor.x, pt.x), min(anchor.y, pt.y), max(anchor.x, pt.x), max(anchor.y, pt.y)};
          sel = clampDesk(r);
          dirty = true;
        } else {
          int h = buttonAt(lx, ly);
          RECT hw = panel.Contains(lx, ly) ? RECT{} : windowAt(pt);
          if (h != hover || !EqualRect(&hw, &hoverWin)) hover = h, hoverWin = hw, dirty = true;
        }
        return 0;
      }
      case WM_LBUTTONDOWN: {
        POINT pt;
        GetCursorPos(&pt);
        float lx = (float)(pt.x - desk.left), ly = (float)(pt.y - desk.top);
        if (panel.Contains(lx, ly)) {
          int b = buttonAt(lx, ly);
          if (b == 1 && validBox(sel)) close(true);
          else if (b == 2) close(false);
          return 0;
        }
        anchor = pt;
        dragging = true;
        SetCapture(hwnd);
        return 0;
      }
      case WM_LBUTTONUP: {
        if (!dragging) return 0;
        dragging = false;
        ReleaseCapture();
        POINT pt;
        GetCursorPos(&pt);
        if (abs(pt.x - anchor.x) < 6 && abs(pt.y - anchor.y) < 6) {
          // a click: use the window under it
          RECT w = windowAt(pt);
          sel = validBox(w) ? clampDesk(w) : RECT{};
        } else if (!validBox(sel)) {
          sel = RECT{};
        }
        dirty = true;
        return 0;
      }
      case WM_RBUTTONUP:
        close(false);
        return 0;
      case WM_KEYDOWN:
        if (wp == VK_ESCAPE) close(false);
        else if (wp == VK_RETURN && validBox(sel)) close(true);
        return 0;
      case WM_ACTIVATE:
        return 0;
    }
    return DefWindowProcW(hwnd, m, wp, lp);
  }

  static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    AreaPicker* self;
    if (m == WM_NCCREATE) {
      self = (AreaPicker*)((CREATESTRUCTW*)lp)->lpCreateParams;
      SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
      self->hwnd = h;
    }
    self = (AreaPicker*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self || !self->hwnd) return DefWindowProcW(h, m, wp, lp);
    return self->handle(m, wp, lp);
  }
};
static AreaPicker gPicker;

// Opens the picker; when saved, `done` gets the box.
static void pickArea(const tp::Area& start, std::function<void(tp::Area)> done) {
  if (gPicker.hwnd) {
    SetForegroundWindow(gPicker.hwnd);
    return;
  }
  gPicker.open(start, done);
}

// Main window and Global profile: use a custom area (picked now if there's none yet).
static void setMainArea(bool custom, bool pickNew) {
  tp::Area a;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    a = gSet.area;
  }
  if (custom && (pickNew || !a.valid())) {
    pickArea(a, [](tp::Area na) {
      {
        std::lock_guard<std::mutex> l(gSetMu);
        gSet.area = na;
        gSet.customArea = true;
        gSet.save();
      }
      gAreaFull = false;
      tp::Log::get().pc("Custom pen area " + std::to_string(na.w()) + " x " + std::to_string(na.h()));
      applyMonitor();
      redrawAll();
    });
    return;
  }
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.customArea = custom;
    gSet.save();
  }
  gAreaFull = false;
  applyMonitor();
  redrawAll();
}

// Tablet button "Switch area": custom area <-> whole monitor.
static void switchArea() {
  PenTarget t = penTarget();
  if (!t.hasCustom) {
    PostMessageW(gHidden, WM_TP_AREANONE, 0, 0);
    return;
  }
  gAreaFull = !gAreaFull;
  tp::Log::get().pc(gAreaFull ? "Switch area: whole monitor" : "Switch area: custom area");
  applyMonitor();
  PostMessageW(gHidden, WM_TP_STATE, 0, 0);
}

struct PairWindow : TpWindow {
  std::wstring device, code;
  PairWindow() { dipW = 400; dipH = 300; }
  void closeRequested() override { answer(false); }
  void answer(bool yes) {
    gServer->answerPairing(yes);
    ShowWindow(hwnd, SW_HIDE);
  }
  void paint(Painter& p) override {
    titleBar(p, W(tp::fmt(S8(str::pcpair_title), {{"device", U8(device)}})), false);
    float x = 24, w = dipW - 48;
    float bh = p.textHeight(S(str::pcpair_body), 14, false, w);
    p.text(S(str::pcpair_body), 14, false, 0xFFC9C9D1, RectF(x, 60, w, bh + 4), 1, true, false);
    std::wstring shown = code.size() == 6 ? code.substr(0, 3) + L" " + code.substr(3) : code;
    p.text(W(tp::fmt(S8(str::pcpair_code), {{"code", U8(shown)}})), 40, true, 0xFFFFFFFE, RectF(x, 80 + bh, w, 70), 1);
    float bw = (w - 10) / 2;
    button(p, RectF(x, dipH - 64, bw, 42), S(str::pcpair_btn_decline), 1, false);
    button(p, RectF(x + bw + 10, dipH - 64, bw, 42), S(str::pcpair_btn_confirm), 2, true);
  }
  void click(int id) override { answer(id == 2); }
};

// ================================================================ paired tablets window

struct PairedWindow : TpWindow {
  PairedWindow() { dipW = 440; dipH = 360; }
  void paint(Painter& p) override {
    titleBar(p, S(str::paired_title), false);
    auto list = gServer->paired();
    float x = 20, w = dipW - 40, y = 56;
    if (list.empty()) {
      p.text(S(str::paired_empty), 14, false, C_TEXT2, RectF(x, y, w, 60), 1);
      return;
    }
    for (size_t i = 0; i < list.size() && i < 6; i++) {
      RectF row(x, y, w, 58);
      p.fill(row, 0xFF141417, 10);
      p.stroke(row, 0xFF24242A, 10);
      p.icon(icons::I_tablet, x + 14, y + 17, 24, C_TEXT2);
      p.text(W(list[i].name), 14, true, C_TEXT, RectF(x + 50, y + 9, w - 160, 20));
      p.text(W(tp::fmt(S8(str::paired_row_detail), {{"date", list[i].date}})), 12, false, C_TEXT3, RectF(x + 50, y + 30, w - 160, 18));
      button(p, RectF(x + w - 100, y + 11, 88, 36), S(str::paired_btn_remove), 100 + (int)i, false);
      y += 66;
    }
  }
  void click(int id) override {
    auto list = gServer->paired();
    size_t i = id - 100;
    if (i < list.size()) gServer->removePaired(list[i].id);
    float h = max(200.f, 56 + 66.f * min<size_t>(6, gServer->paired().size()) + 16);
    resize(dipW, h);
  }
};

// ================================================================ profiles + the app in front

static tp::PenMapper gMapper;
static std::wstring gDataDir;                 // %APPDATA%\Slate
static std::atomic<float> gLastRaw{-1.f};     // newest pen force from the tablet, before the curve
static std::atomic<float> gLastOut{0.f};      // ... and after it

static std::string lowerAscii(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

static std::string profilesPath() { return U8(gDataDir + L"\\profiles.txt"); }

static void saveProfiles() {
  std::lock_guard<std::mutex> l(gProfMu);
  gProfiles.save(profilesPath());
}

// Program path of a window's process ("" if it can't be read).
static std::wstring exePathOf(HWND w) {
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  if (!pid) return L"";
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return L"";
  wchar_t buf[MAX_PATH * 2];
  DWORD n = MAX_PATH * 2;
  std::wstring out;
  if (QueryFullProcessImageNameW(h, 0, buf, &n)) out.assign(buf, n);
  CloseHandle(h);
  return out;
}

static std::string exeNameLower(const std::wstring& path) {
  size_t p = path.find_last_of(L"\\/");
  return lowerAscii(U8(p == std::wstring::npos ? path : path.substr(p + 1)));
}

// A friendly name for a program: its file description, else its file name without ".exe".
static std::string programName(const std::wstring& path) {
  DWORD dummy = 0, sz = GetFileVersionInfoSizeW(path.c_str(), &dummy);
  if (sz) {
    std::vector<BYTE> data(sz);
    if (GetFileVersionInfoW(path.c_str(), 0, sz, data.data())) {
      struct LangCp { WORD lang, cp; }* tr = nullptr;
      UINT len = 0;
      if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", (void**)&tr, &len) && len >= sizeof(LangCp)) {
        for (const wchar_t* key : {L"FileDescription", L"ProductName"}) {
          wchar_t q[128];
          swprintf(q, 128, L"\\StringFileInfo\\%04x%04x\\%ls", tr[0].lang, tr[0].cp, key);
          wchar_t* v = nullptr;
          UINT vl = 0;
          if (VerQueryValueW(data.data(), q, (void**)&v, &vl) && v && vl > 1) {
            std::wstring s(v);
            while (!s.empty() && s.back() == L' ') s.pop_back();
            if (!s.empty() && s.size() < 48) return U8(s);
          }
        }
      }
    }
  }
  size_t p = path.find_last_of(L"\\/");
  std::wstring f = p == std::wstring::npos ? path : path.substr(p + 1);
  if (f.size() > 4 && _wcsicmp(f.c_str() + f.size() - 4, L".exe") == 0) f.resize(f.size() - 4);
  return U8(f);
}

// The program's own icon, read from the program file at runtime (nothing is bundled).
static std::map<std::wstring, std::shared_ptr<Bitmap>> gIconCache;
static Bitmap* programIcon(const std::wstring& path) {
  if (path.empty()) return nullptr;
  auto it = gIconCache.find(path);
  if (it != gIconCache.end()) return it->second.get();
  std::shared_ptr<Bitmap> out;
  IShellItemImageFactory* f = nullptr;
  if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f)))) {
    HBITMAP hb = nullptr;
    if (SUCCEEDED(f->GetImage(SIZE{96, 96}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hb)) && hb) {
      BITMAP bm{};
      GetObject(hb, sizeof bm, &bm);
      if (bm.bmWidth > 0 && bm.bmHeight > 0) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = bm.bmWidth;
        bi.bmiHeader.biHeight = -bm.bmHeight;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        std::vector<BYTE> px((size_t)bm.bmWidth * bm.bmHeight * 4);
        HDC dc = GetDC(nullptr);
        GetDIBits(dc, hb, 0, bm.bmHeight, px.data(), &bi, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        bool anyAlpha = false;
        for (size_t i = 3; i < px.size(); i += 4) if (px[i]) { anyAlpha = true; break; }
        if (!anyAlpha) for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
        // Copy the pixels into a bitmap that owns its memory. (A GDI+ "Clone" keeps pointing at the
        // temporary buffer, which is freed right after; that showed wrong icons and could crash.)
        out.reset(new Bitmap(bm.bmWidth, bm.bmHeight, PixelFormat32bppPARGB));
        BitmapData bd;
        Gdiplus::Rect all(0, 0, bm.bmWidth, bm.bmHeight);
        if (out->GetLastStatus() == Ok && out->LockBits(&all, ImageLockModeWrite, PixelFormat32bppPARGB, &bd) == Ok) {
          for (int row = 0; row < bm.bmHeight; row++)
            memcpy((BYTE*)bd.Scan0 + (size_t)row * bd.Stride, px.data() + (size_t)row * bm.bmWidth * 4, (size_t)bm.bmWidth * 4);
          out->UnlockBits(&bd);
        } else {
          out.reset();
        }
      }
      DeleteObject(hb);
    }
    f->Release();
  }
  gIconCache[path] = out;
  return out.get();
}

static std::vector<tp::ButtonInfo> buttonsOf(const tp::Profile& p) {
  std::vector<tp::ButtonInfo> b;
  for (auto& s : p.slots) b.push_back({s.enabled && !s.empty(), s.icon, s.name});
  return b;
}

struct PenSettingsWindow;
static PenSettingsWindow* gPenSet;
static void penSettingsActiveChanged();

static void useProfile(int idx) {
  tp::Profile p;
  std::string name;
  {
    std::lock_guard<std::mutex> l(gProfMu);
    if (idx < 0 || idx >= (int)gProfiles.list.size()) idx = 0;
    p = gProfiles.list[idx];
  }
  bool changed = idx != gActive;
  gActive = idx;
  gMapper.setProfile(p);
  applyMonitor();  // the app may have its own pen area
  if (gServer) gServer->setButtons(buttonsOf(p));
  if (changed) {
    tp::Log::get().pc("Using " + (idx == 0 ? std::string("Global defaults") : p.name));
    penSettingsActiveChanged();
  }
}

// Called every 250 ms: switch to the profile of the app in front.
static int penSettingsSelected();
static bool penSettingsInFront();
static void followForeground() {
  HWND fg = GetForegroundWindow();
  if (!fg) return;
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  int idx;
  if (pid == GetCurrentProcessId()) {
    // Our own window: Pen settings previews the profile being edited.
    if (!penSettingsInFront()) return;
    idx = penSettingsSelected();
  } else {
    std::string exe = exeNameLower(exePathOf(fg));
    if (exe.empty()) return;
    std::lock_guard<std::mutex> l(gProfMu);
    idx = gProfiles.match(exe);
  }
  if (idx != gActive) useProfile(idx);
}

// Programs in the Start menu (yours and all users'), resolved to their real program file, for "Add app".
struct AppEntry {
  std::wstring path;
  std::string exe, name, key;  // key = lower-case name, for search
};

static void scanStartMenu(const std::wstring& dir, IShellLinkW* sl, IPersistFile* pf, std::vector<AppEntry>& out, int depth) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    std::wstring n = fd.cFileName;
    if (n == L"." || n == L"..") continue;
    std::wstring full = dir + L"\\" + n;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      if (depth < 4) scanStartMenu(full, sl, pf, out, depth + 1);
      continue;
    }
    if (n.size() < 5 || _wcsicmp(n.c_str() + n.size() - 4, L".lnk") != 0) continue;
    if (FAILED(pf->Load(full.c_str(), STGM_READ))) continue;
    wchar_t raw[MAX_PATH * 2] = {0}, target[MAX_PATH * 2] = {0};
    if (sl->GetPath(raw, MAX_PATH * 2, nullptr, SLGP_RAWPATH) != S_OK) continue;
    ExpandEnvironmentStringsW(raw, target, MAX_PATH * 2);
    std::wstring t = target;
    if (t.size() < 5 || _wcsicmp(t.c_str() + t.size() - 4, L".exe") != 0) continue;
    if (GetFileAttributesW(t.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
    std::string exe = exeNameLower(t);
    std::string name = U8(n.substr(0, n.size() - 4));
    std::string key = lowerAscii(name);
    static const char* skip[] = {"explorer.exe", "msiexec.exe", "rundll32.exe", "cmd.exe", "powershell.exe", "control.exe",
                                 "hh.exe", "notepad.exe", "mmc.exe", "regedit.exe", "taskmgr.exe", "slate.exe", "tabletproject.exe"};
    bool bad = exe.compare(0, 5, "unins") == 0 || exe.find("uninstall") != std::string::npos ||
               key.find("uninstall") != std::string::npos;
    for (auto sk : skip) if (exe == sk) bad = true;
    for (auto& e : out) if (e.exe == exe) bad = true;
    if (!bad) out.push_back({t, exe, name, key});
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

static std::vector<AppEntry> installedApps() {
  std::vector<AppEntry> out;
  IShellLinkW* sl = nullptr;
  IPersistFile* pf = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl))) &&
      SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) {
    for (REFKNOWNFOLDERID id : {FOLDERID_Programs, FOLDERID_CommonPrograms}) {
      PWSTR p = nullptr;
      if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) scanStartMenu(p, sl, pf, out, 0);
      CoTaskMemFree(p);
    }
  }
  if (pf) pf->Release();
  if (sl) sl->Release();
  std::sort(out.begin(), out.end(), [](const AppEntry& a, const AppEntry& b) { return a.key < b.key; });
  return out;
}

// ================================================================ shortcut keys

static std::string vkLabel(int vk) {
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, (char)vk);
  if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
  switch (vk) {
    case VK_SPACE: return "Space";
    case VK_TAB: return "Tab";
    case VK_RETURN: return "Enter";
    case VK_ESCAPE: return "Esc";
    case VK_DELETE: return "Delete";
    case VK_BACK: return "Backspace";
    case VK_INSERT: return "Insert";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "Page Up";
    case VK_NEXT: return "Page Down";
    case VK_LEFT: return "Left";
    case VK_RIGHT: return "Right";
    case VK_UP: return "Up";
    case VK_DOWN: return "Down";
  }
  UINT ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0xFFFF;
  if (ch > 32 && ch < 0x10000) return U8(std::wstring(1, (wchar_t)towupper((wchar_t)ch)));
  return "Key " + std::to_string(vk);
}

static std::wstring keysText(int mods, const std::string& label) {
  return W(tp::keyLabel(mods, label, S8(str::key_ctrl).c_str(), S8(str::key_shift).c_str(), S8(str::key_alt).c_str()));
}

static int iconIdByName(const std::string& n) {
  static const std::pair<const char*, int> map[] = {
      {"undo", icons::I_undo}, {"redo", icons::I_redo}, {"brush", icons::I_brush}, {"pencil", icons::I_pencil},
      {"eraser", icons::I_eraser}, {"eyedropper", icons::I_eyedropper}, {"bucket", icons::I_bucket}, {"hand", icons::I_hand},
      {"zoomin", icons::I_zoomin}, {"zoomout", icons::I_zoomout}, {"rotate", icons::I_rotate}, {"flip", icons::I_flip},
      {"layers", icons::I_layers}, {"select", icons::I_select}, {"lasso", icons::I_lasso}, {"move", icons::I_move},
      {"transform", icons::I_transform}, {"save", icons::I_save}, {"sizeup", icons::I_sizeup}, {"sizedown", icons::I_sizedown},
      {"swap", icons::I_swap}, {"play", icons::I_play}, {"star", icons::I_star}, {"area", icons::I_area}};
  for (auto& m : map) if (n == m.first) return m.second;
  return -1;
}
static const char* kGrid[] = {"undo", "redo", "brush", "pencil", "eraser", "eyedropper", "bucket", "hand", "zoomin",
                              "zoomout", "rotate", "flip", "layers", "select", "lasso", "move", "transform", "save",
                              "sizeup", "sizedown", "swap", "play", "star", "area"};

static std::wstring iconLabel(const std::string& id) {
  static const std::pair<const char*, str::Id> map[] = {
      {"undo", str::icon_undo}, {"redo", str::icon_redo}, {"brush", str::icon_brush}, {"pencil", str::icon_pencil},
      {"eraser", str::icon_eraser}, {"eyedropper", str::icon_eyedropper}, {"bucket", str::icon_bucket}, {"hand", str::icon_hand},
      {"zoomin", str::icon_zoomin}, {"zoomout", str::icon_zoomout}, {"rotate", str::icon_rotate}, {"flip", str::icon_flip},
      {"layers", str::icon_layers}, {"select", str::icon_select}, {"lasso", str::icon_lasso}, {"move", str::icon_move},
      {"transform", str::icon_transform}, {"save", str::icon_save}, {"sizeup", str::icon_sizeup}, {"sizedown", str::icon_sizedown},
      {"swap", str::icon_swap}, {"play", str::icon_play}, {"star", str::icon_star}};
  for (auto& m : map) if (id == m.first) return S(m.second);
  if (id == "area") return S(str::area_switch);
  return W(id);
}

static std::wstring slotTitle(const tp::Slot& s) {
  if (s.empty()) return S(str::set_slot_empty);
  if (!s.name.empty()) return W(s.name);
  if (s.icon == "undo" && s.vk == 'Z' && s.mods == 1) return S(str::set_slot_undo);
  if (s.icon == "redo") return S(str::set_slot_redo);
  return iconLabel(s.icon);
}

// ================================================================ pen settings window

struct PrevPt {
  float x, y, p;
};

struct PenSettingsWindow : TpWindow {
  int sel = 0;            // profile tab being edited
  int page = 0;           // 0 pressure, 1 buttons
  int drag = -1;          // curve point being dragged, 100 = the Soft-Heavy slider
  int selPt = -1;         // selected curve point (drawn filled)
  bool removing = false;  // the dragged point is off the graph: it goes when released
  // layout (dip)
  RectF strip, curveBox, slider, canvas, clearBtn;
  // preview drawing
  std::unique_ptr<Bitmap> layer;
  float layerScale = 0;
  std::vector<PrevPt> cur;
  bool drawing = false;
  float lastOutShown = -1, lastInShown = -1;
  // live readouts
  int hoverState = 0, tiltX = 0, tiltY = 0;
  bool tiltKnown = false, barrel = false;
  int64_t lastPointer = 0;
  int ticks = 0;
  // dialogs drawn over the window
  enum { NONE, ADD, REMOVE, SLOT, PENKEY } dlg = NONE;
  std::vector<AppEntry> apps, shown;  // installed apps, and the ones matching the search
  int addScroll = 0;
  HWND searchEdit = nullptr;
  int editSlot = -1;
  tp::Slot draft;
  bool capturing = false;
  HWND nameEdit = nullptr;
  HFONT editFont = nullptr;

  PenSettingsWindow() { dipW = 1040; dipH = 700; }

  tp::Profile prof() {
    std::lock_guard<std::mutex> l(gProfMu);
    if (sel >= (int)gProfiles.list.size()) sel = 0;
    return gProfiles.list[sel];
  }
  void edit(const std::function<void(tp::Profile&)>& fn, bool save = true) {
    {
      std::lock_guard<std::mutex> l(gProfMu);
      if (sel >= (int)gProfiles.list.size()) sel = 0;
      fn(gProfiles.list[sel]);
      gProfiles.list[sel].curve.clampPoints();
    }
    if (save) saveProfiles();
    if (gActive == sel) useProfile(sel);
    redraw();
  }

  void closeRequested() override {
    closeDialog();
    ShowWindow(hwnd, SW_HIDE);
  }

  // ---------------------------------------------------------------- drawing

  void paint(Painter& p) override {
    titleBar(p, S(str::pset_title), false);
    tp::Profile pr = prof();
    std::vector<tp::Profile> all;
    {
      std::lock_guard<std::mutex> l(gProfMu);
      all = gProfiles.list;
    }

    // app strip
    strip = RectF(0, 40, dipW, 74);
    p.fill(strip, C_TITLE);
    p.fill(RectF(0, 113, dipW, 1), 0xFF1F1F24);
    float x = 28;
    for (size_t i = 0; i < all.size() && x < dipW - 120; i++) {
      bool on = (int)i == sel;
      RectF tile(x, 52, 48, 48);
      if (i == 0) {
        p.fill(tile, on ? 0xFF1B2A3D : C_BTN, 12);
        p.icon(icons::I_settings, x + 12, 64, 24, on ? C_ACCENT : C_TEXT2);
      } else {
        Bitmap* ic = programIcon(W(all[i].path));
        if (hover == 300 + (int)i && !on) p.fill(tile, 0xFF1A1A1F, 12);
        if (ic) p.g.DrawImage(ic, RectF(x + 4, 56, 40, 40));
        else {
          p.fill(RectF(x + 4, 56, 40, 40), 0xFF26262C, 10);
          std::wstring ini = W(all[i].name).substr(0, 1);
          p.text(ini, 18, true, C_TEXT, RectF(x + 4, 56, 40, 40), 1);
        }
      }
      if (on) p.fill(RectF(x - 4, 110, 56, 3), C_ACCENT, 1.5f);
      add(RectF(x - 4, 46, 56, 68), 300 + (int)i);
      x += 62;
    }
    RectF addB(dipW - 28 - 48, 52, 48, 48);
    p.fill(addB, hover == 2 ? 0xFF1A1A1F : C_TITLE, 12);
    p.stroke(addB, 0xFF3A3A42, 12);
    p.icon(icons::I_plus, addB.X + (addB.Width - 24) / 2, addB.Y + (addB.Height - 24) / 2, 24, 0xFFC9C9D1);
    add(addB, 2);

    // heading
    std::wstring title = sel == 0 ? S(str::pset_global_title) : W(pr.name);
    std::wstring sub = sel == 0 ? S(str::pset_global_sub) : W(tp::fmt(S8(str::pset_app_sub), {{"app", pr.name}}));
    std::transform(sub.begin(), sub.end(), sub.begin(), [](wchar_t c) { return (wchar_t)towupper(c); });
    p.text(title, 26, true, C_TEXT, RectF(28, 128, dipW - 200, 34));
    p.text(sub, 12, true, 0xFF8A8A93, RectF(28, 164, dipW - 200, 16));
    RectF reset(dipW - 28 - 96, 140, 96, 34);
    if (hover == 3) p.fill(reset, 0xFF1A1A1F, 8);
    p.icon(icons::I_undo, reset.X + 12, reset.Y + 9, 16, C_TEXT2);
    p.text(S(str::pset_reset), 13, false, C_TEXT2, RectF(reset.X + 34, reset.Y, 60, 34));
    add(reset, 3);

    // tabs
    float tx = 28;
    for (int i = 0; i < 3; i++) {
      std::wstring l = S(i == 0 ? str::pset_tab_pressure : i == 1 ? str::pset_tab_buttons : str::pset_tab_area);
      float w = p.measure(l, 14, true) + 4;
      bool on = page == i;
      p.text(l, 14, true, on ? C_TEXT : 0xFF8A8A93, RectF(tx, 194, w + 4, 40));
      if (on) p.fill(RectF(tx, 232, w, 2), C_ACCENT);
      add(RectF(tx - 4, 194, w + 8, 40), 10 + i);
      tx += w + 32;
    }
    p.fill(RectF(0, 234, dipW, 1), 0xFF1F1F24);

    if (page == 0) paintPressure(p, pr);
    else if (page == 1) paintButtons(p, pr);
    else paintArea(p, pr);
    paintReadouts(p, all);

    if (dlg != NONE) paintDialog(p, pr);
  }

  float cx(float v) { return curveBox.X + v * curveBox.Width; }
  float cy(float v) { return curveBox.Y + curveBox.Height - v * curveBox.Height; }

  void paintPressure(Painter& p, const tp::Profile& pr) {
    const tp::Curve& c = pr.curve;
    float top = 253;
    // axis labels (vertical)
    for (int i = 0; i < 3; i++) {
      str::Id id = i == 0 ? str::pset_axis_high : i == 1 ? str::pset_axis_output : str::pset_axis_low;
      float yy = top + 15 + (i == 0 ? 30 : i == 1 ? 130 : 230);
      GraphicsState gs = p.g.Save();
      p.g.TranslateTransform(36, yy);
      p.g.RotateTransform(-90);
      p.text(S(id), 11, false, 0xFF8A8A93, RectF(-50, -8, 100, 16), 1);
      p.g.Restore(gs);
    }
    curveBox = RectF(65, top + 15, 260, 260);
    p.fill(curveBox, 0xFF0E0E11);
    Pen grid{Color(T(0xFF1F1F25)), 1};
    for (int i = 1; i < 4; i++) {
      p.g.DrawLine(&grid, curveBox.X + i * 65.f, curveBox.Y, curveBox.X + i * 65.f, curveBox.Y + 260);
      p.g.DrawLine(&grid, curveBox.X, curveBox.Y + i * 65.f, curveBox.X + 260, curveBox.Y + i * 65.f);
    }
    Pen frame{Color(T(0xFF2A2A31)), 1};
    p.g.DrawRectangle(&frame, curveBox);
    // "no change" reference line, like Photoshop
    Pen diag{Color(T(0xFF34343C)), 1};
    p.g.DrawLine(&diag, cx(0), cy(0), cx(1), cy(1));
    // One smooth curve through every point (the point being dragged off is left out).
    tp::Curve shown = c;
    if (removing && drag >= 0 && drag < (int)shown.pts.size()) shown.pts.erase(shown.pts.begin() + drag);
    std::vector<PointF> line;
    for (int k = 0; k <= 160; k++) {
      float xx = k / 160.f;
      line.push_back(PointF(cx(xx), cy(shown.eval(xx))));
    }
    Pen cp{Color(T(C_ACCENT)), 2.5f};
    cp.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    cp.SetLineJoin(LineJoinRound);
    p.g.SetClip(curveBox);
    p.g.DrawLines(&cp, line.data(), (INT)line.size());
    p.g.ResetClip();
    float raw = gLastRaw.load();
    bool live = raw >= 0 && hoverState == 2 && gActive == sel;
    if (live) p.circle(cx(raw), cy(shown.eval(raw)), 4.5f, 0xFFFFFFFD);
    for (int i = 0; i < (int)c.pts.size(); i++) {
      bool gone = removing && drag == i;
      float hx = cx(c.pts[i].first), hy = cy(c.pts[i].second);
      RectF sq(hx - 5, hy - 5, 10, 10);
      ARGB alpha = gone ? 0x59000000 : 0xFF000000;
      p.fill(sq, (selPt == i && !gone ? C_ACCENT : C_BG) & 0x00FFFFFF | alpha);
      Pen hp{Color(T((C_ACCENT & 0x00FFFFFF) | alpha)), 2};
      p.g.DrawRectangle(&hp, sq);
    }
    // the whole graph (plus a margin) takes clicks: add points, grab points
    add(RectF(curveBox.X - 14, curveBox.Y - 14, curveBox.Width + 28, curveBox.Height + 28), 20);
    p.text(S(str::pset_min), 11, false, 0xFF8A8A93, RectF(max(36.f, cx(c.pts.front().first) - 8), curveBox.Y + 262, 60, 16));
    p.text(S(str::pset_max), 11, false, 0xFF8A8A93, RectF(min(dipW, cx(c.pts.back().first) + 10) - 60, curveBox.Y - 17, 60, 16), 2);

    // Soft / Pressure / Heavy slider
    slider = RectF(72, top + 306, 270, 30);
    float f = c.feel();
    float sx = slider.X + (f + 1) / 2 * slider.Width, sy = slider.Y + 15;
    p.fill(RectF(slider.X, sy - 2, slider.Width, 4), 0xFF34343C, 2);
    p.fill(RectF(slider.X, sy - 2, sx - slider.X, 4), C_ACCENT, 2);
    for (int i = 0; i < 5; i++) p.fill(RectF(slider.X + i * slider.Width / 4 - 1, sy + 6, 2, 5), 0xFF4A4A52);
    p.circle(sx, sy, drag == 100 || hover == 23 ? 9.f : 8.f, C_ACCENT);
    add(RectF(slider.X - 10, slider.Y, slider.Width + 20, slider.Height), 23);
    p.text(S(str::pset_feel_soft), 12, false, C_TEXT2, RectF(slider.X, slider.Y + 30, 100, 16));
    p.text(S(str::pset_feel_pressure), 12, false, C_TEXT2, RectF(slider.X + 85, slider.Y + 30, 100, 16), 1);
    p.text(S(str::pset_feel_heavy), 12, false, C_TEXT2, RectF(slider.X + slider.Width - 100, slider.Y + 30, 100, 16), 2);
    {
      float hh = p.textHeight(S(str::pset_curve_hint), 12, false, 284);
      p.text(S(str::pset_curve_hint), 12, false, 0xFF8A8A93, RectF(slider.X - 7, slider.Y + 56, 284, hh + 2), 0, true, false);
    }

    // Preview
    float rx = 368, rw = dipW - 28 - rx;
    p.text(S(str::pset_preview), 13, true, C_TEXT2, RectF(rx, top, 200, 34));
    float out = gLastOut.load();
    std::wstring pct = W(tp::fmt(S8(str::pset_pressure), {{"n", std::to_string((int)std::lround((hoverState == 2 ? out : 0) * 100))}}));
    clearBtn = RectF(rx + rw - 34, top, 34, 34);
    p.text(pct, 13, false, C_TEXT2, RectF(rx, top, rw - 46, 34), 2);
    p.fill(clearBtn, hover == 4 ? 0xFF24242A : C_BTN, 8);
    p.stroke(clearBtn, C_BTN_BORDER, 8);
    p.icon(icons::I_eraser, clearBtn.X + 8, clearBtn.Y + 8, 18, 0xFFC9C9D1);
    add(clearBtn, 4);
    canvas = RectF(rx, top + 46, rw, 268);
    ensureLayer();
    GraphicsPath clip;
    roundPath(clip, canvas, 10);
    p.g.SetClip(&clip);
    p.g.DrawImage(layer.get(), canvas);
    p.g.ResetClip();

    // feel label + tapered stroke below the drawing area
    float f2 = c.feel();
    str::Id fl = f2 < -0.33f ? str::pset_feel_label_soft : f2 > 0.33f ? str::pset_feel_label_heavy : str::pset_feel_label_medium;
    float by = canvas.Y + canvas.Height + 12;
    p.text(S(fl), 15, true, C_TEXT, RectF(rx, by, rw, 20), 1);
    float tw = 360, tx0 = rx + (rw - tw) / 2, tyc = by + 50;
    GraphicsPath taper;
    std::vector<PointF> up, lo;
    for (int k = 0; k <= 60; k++) {
      float t = k / 60.f, px = tx0 + 6 + t * (tw - 12), w = 1.5f + 34 * c.eval(t);
      up.push_back(PointF(px, tyc - w / 2));
      lo.push_back(PointF(px, tyc + w / 2));
    }
    std::reverse(lo.begin(), lo.end());
    up.insert(up.end(), lo.begin(), lo.end());
    taper.AddPolygon(up.data(), (INT)up.size());
    LinearGradientBrush lg(PointF(tx0, 0), PointF(tx0 + tw, 0), Color(T(0xFF3A3A42)), Color(T(0xFFE6E6EA)));
    p.g.FillPath(&lg, &taper);
    if (live) {
      Pen dash{Color(T(C_ACCENT)), 1.5f};
      dash.SetDashStyle(DashStyleDash);
      float mx = tx0 + 6 + raw * (tw - 12);
      p.g.DrawLine(&dash, mx, tyc - 20, mx, tyc + 20);
    }
  }

  void paintButtons(Painter& p, const tp::Profile& pr) {
    float top = 253, colW = (dipW - 56 - 32) / 2, lx = 28, rx = 28 + colW + 32;
    // pen button
    p.text(S(str::pset_penbtn_section), 11, true, C_TEXT3, RectF(lx, top, colW, 16));
    RectF seg(lx, top + 26, colW, 46);
    p.fill(seg, 0xFF17171B, 10);
    str::Id opts[] = {str::pset_penbtn_right, str::pset_penbtn_eraser, str::pset_penbtn_shortcut, str::pset_penbtn_off};
    float ow = (colW - 8) / 4;
    for (int i = 0; i < 4; i++) {
      RectF o(lx + 4 + i * ow, top + 30, ow - (i < 3 ? 4 : 0), 38);
      bool on = pr.penMode == i;
      if (on) p.fill(o, 0xFF2E2E36, 7);
      else if (hover == 40 + i) p.fill(o, 0xFF202026, 7);
      p.text(S(opts[i]), 13, on, on ? 0xFFFFFFFE : C_TEXT2, o, 1);
      add(o, 40 + i);
    }
    float y = top + 84;
    if (pr.penMode == tp::PEN_SHORTCUT) {
      std::wstring hold = W(tp::fmt(S8(str::pset_penbtn_hold), {{"keys", U8(keysText(pr.penMods, pr.penKeyLabel))}}));
      p.text(hold, 13, false, C_TEXT2, RectF(lx, y, colW - 150, 36));
      button(p, RectF(lx + colW - 140, y, 140, 36), S(str::pset_penbtn_set), 45, false);
      y += 48;
    }
    float th = p.textHeight(S(str::set_penbtn_samsung_tip), 12, false, colW);
    p.text(S(str::set_penbtn_samsung_tip), 12, false, 0xFF8A8A93, RectF(lx, y, colW, th + 2), 0, true, false);

    // tablet buttons
    p.text(S(str::pset_buttons_section), 11, true, C_TEXT3, RectF(rx, top, colW, 16));
    float lw = p.measure(S(str::pset_buttons_section), 11, true);
    p.text(S(str::pset_buttons_note), 12, false, 0xFF8A8A93, RectF(rx + lw + 14, top, colW - lw - 14, 16));
    float ry = top + 26;
    for (int i = 0; i < 5; i++) {
      const tp::Slot& s = pr.slots[i];
      bool on = s.enabled && !s.empty();
      RectF row(rx, ry, colW, 46);
      p.fill(row, hover == 50 + i ? 0xFF18181C : 0xFF141417, 10);
      p.stroke(row, 0xFF24242A, 10);
      add(row, 50 + i);
      p.text(std::to_wstring(i + 1), 12, true, C_TEXT3, RectF(rx + 12, ry, 16, 46));
      float nx = rx + 34;
      int ic = iconIdByName(s.icon);
      if (!s.empty() && ic >= 0) {
        p.icon(ic, nx, ry + 13, 20, on ? C_TEXT : 0xFF6E6E78);
        nx += 32;
      }
      std::wstring chip = s.empty() ? S(str::set_slot_setshortcut) : s.vk == tp::kVkSwitchArea ? S(str::area_switch) : keysText(s.mods, s.keyLabel);
      float cw = p.measure(chip, 12, false) + 16;
      p.text(slotTitle(s), 14, true, on ? C_TEXT : 0xFF9A9AA3, RectF(nx, ry, colW - (nx - rx) - cw - 80, 46));
      RectF cr(rx + colW - 62 - cw, ry + 12, cw, 22);
      p.fill(cr, 0xFF1F1F25, 6);
      p.stroke(cr, 0xFF2C2C33, 6);
      p.text(chip, 12, false, 0xFFC9C9D1, cr, 1);
      toggle(p, rx + colW - 50, ry + 23, on, 60 + i);
      ry += 54;
    }
  }

  // ---------------------------------------------------------------- pen area tab
  void paintArea(Painter& p, const tp::Profile& pr) {
    float top = 253, x = 28, w = dipW - 56;
    bool global = sel == 0;
    bool mainCustom;
    tp::Area mainArea;
    std::wstring dev;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      mainCustom = gSet.customArea && gSet.area.valid();
      mainArea = gSet.area;
      dev = gSet.monitor;
    }
    // what this profile maps to
    int opt;  // index of the selected option
    bool custom;
    tp::Area area;
    if (global) {
      opt = mainCustom ? 1 : 0;
      custom = mainCustom, area = mainArea;
    } else {
      opt = pr.areaMode;
      custom = pr.areaMode == tp::AREA_CUSTOM ? pr.area.valid() : pr.areaMode == tp::AREA_MAIN ? mainCustom : false;
      area = pr.areaMode == tp::AREA_CUSTOM ? pr.area : mainArea;
    }
    p.text(S(str::win_monitor_section), 11, true, C_TEXT3, RectF(x, top, w, 16));
    float y = top + 26;
    std::vector<str::Id> opts;
    if (global) opts = {str::area_whole, str::area_custom};
    else opts = {str::pset_area_main, str::area_whole, str::area_custom};
    float cw = p.measure(S(str::area_choose), 13, true) + 32;
    float segW = min(w - cw - 12, 150.f * opts.size());
    RectF seg(x, y, segW, 46);
    p.fill(seg, 0xFF17171B, 10);
    float ow = (segW - 8) / opts.size();
    for (size_t i = 0; i < opts.size(); i++) {
      RectF o(x + 4 + i * ow, y + 4, ow - (i + 1 < opts.size() ? 4 : 0), 38);
      bool on = (int)i == opt;
      if (on) p.fill(o, 0xFF2E2E36, 7);
      else if (hover == 70 + (int)i) p.fill(o, 0xFF202026, 7);
      p.text(S(opts[i]), 13, on, on ? 0xFFFFFFFE : C_TEXT2, o, 1);
      add(o, 70 + (int)i);
    }
    button(p, RectF(x + segW + 12, y + 3, cw, 40), S(str::area_choose), 75, false);
    y += 46 + 18;
    // the desktop, with the area this profile uses
    float mh = 190;
    RectF map(x, y, w, mh);
    p.fill(map, C_TITLE, 10);
    p.stroke(map, C_LINE, 10);
    auto mons = listMonitors();
    Monitor selMon = pickMonitor(dev);
    if (!mons.empty()) {
      LONG l = mons[0].rc.left, t = mons[0].rc.top, r = mons[0].rc.right, b = mons[0].rc.bottom;
      for (auto& m : mons) { l = min(l, m.rc.left); t = min(t, m.rc.top); r = max(r, m.rc.right); b = max(b, m.rc.bottom); }
      float sc = min((w - 40) / (float)(r - l), (mh - 40) / (float)(b - t));
      float ox = x + (w - (r - l) * sc) / 2, oy = y + (mh - (b - t) * sc) / 2;
      std::vector<RectF> tiles;
      for (auto& m : mons) {
        RectF mr(ox + (m.rc.left - l) * sc + 3, oy + (m.rc.top - t) * sc + 3, (m.rc.right - m.rc.left) * sc - 6, (m.rc.bottom - m.rc.top) * sc - 6);
        tiles.push_back(mr);
        bool on = !custom && m.device == selMon.device;
        p.fill(mr, on ? 0xFF1B2A3D : C_BTN, 6);
        p.stroke(mr, on ? C_ACCENT : C_BTN_BORDER, 6, on ? 2.f : 1.f);
        p.text(std::to_wstring(m.number), 18, true, on ? 0xFFFFFFFE : C_TEXT2, mr, 1);
      }
      if (custom) drawAreaOnMap(p, RectF(ox + (area.l - l) * sc, oy + (area.t - t) * sc, area.w() * sc, area.h() * sc), tiles);
    }
    y += mh + 10;
    std::string line = custom ? tp::fmt(S8(str::area_line), {{"w", std::to_string(area.w())}, {"h", std::to_string(area.h())}})
                              : tp::fmt(S8(selMon.primary ? str::win_monitor_line_main : str::win_monitor_line),
                                        {{"n", std::to_string(selMon.number)}, {"w", std::to_string(selMon.rc.right - selMon.rc.left)},
                                         {"h", std::to_string(selMon.rc.bottom - selMon.rc.top)}});
    p.text(W(line), 13, false, C_TEXT2, RectF(x, y, w, 18));
    y += 18 + 16;
    std::wstring note = global ? S(str::pset_area_global) : W(tp::fmt(S8(str::pset_area_app), {{"app", pr.name}}));
    float nh = p.textHeight(note, 13, false, w);
    p.text(note, 13, false, C_TEXT, RectF(x, y, w, nh + 2), 0, true, false);
    y += nh + 8;
    float th = p.textHeight(S(str::pset_area_tip), 12, false, w);
    p.text(S(str::pset_area_tip), 12, false, 0xFF8A8A93, RectF(x, y, w, th + 2), 0, true, false);
  }

  void areaOption(int i) {
    if (sel == 0) {
      setMainArea(i == 1, false);
      return;
    }
    tp::Profile pr = prof();
    int mode = i;  // AREA_MAIN, AREA_MONITOR, AREA_CUSTOM
    if (mode == tp::AREA_CUSTOM && !pr.area.valid()) {
      chooseAppArea();
      return;
    }
    gAreaFull = false;
    edit([mode](tp::Profile& p) { p.areaMode = mode; });
  }

  void chooseAppArea() {
    if (sel == 0) {
      setMainArea(true, true);
      return;
    }
    tp::Profile pr = prof();
    tp::Area start = pr.area;
    if (!start.valid()) {
      std::lock_guard<std::mutex> l(gSetMu);
      start = gSet.area;
    }
    int idx = sel;
    std::string exe = pr.exe;
    pickArea(start, [this, idx, exe](tp::Area a) {
      {
        std::lock_guard<std::mutex> l(gProfMu);
        if (idx >= (int)gProfiles.list.size() || gProfiles.list[idx].exe != exe) return;
        gProfiles.list[idx].areaMode = tp::AREA_CUSTOM;
        gProfiles.list[idx].area = a;
      }
      saveProfiles();
      gAreaFull = false;
      if (gActive == idx) useProfile(idx);
      tp::Log::get().pc("Pen area for " + exe + ": " + std::to_string(a.w()) + " x " + std::to_string(a.h()));
      redraw();
      if (hwnd) SetForegroundWindow(hwnd);
    });
  }

  void paintReadouts(Painter& p, const std::vector<tp::Profile>& all) {
    float y = dipH - 34;
    p.fill(RectF(0, y, dipW, 34), C_TITLE);
    p.fill(RectF(0, y, dipW, 1), 0xFF1F1F24);
    float x = 28;
    auto item = [&](str::Id label, const std::wstring& val, ARGB c) {
      std::wstring l = S(label) + L" ";
      float lw = p.measure(l, 12, false);
      float vw = p.measure(val, 12, true);
      p.text(l, 12, false, 0xFF8A8A93, RectF(x, y, lw + 4, 34));
      p.text(val, 12, true, c, RectF(x + lw, y, vw + 6, 34));
      x += lw + vw + 26;
    };
    str::Id hs = hoverState == 2 ? str::test_hover_touching : hoverState == 1 ? str::test_hover_in : str::test_hover_out;
    item(str::test_hover, S(hs), hoverState ? C_GREEN : 0xFFC9C9D1);
    wchar_t buf[64];
    if (tiltKnown) swprintf(buf, 64, L"%d°, %d°", tiltX, tiltY);
    item(str::test_tilt, tiltKnown ? std::wstring(buf) : S(str::test_tilt_none), 0xFFC9C9D1);
    item(str::test_button, S(barrel ? str::test_button_pressed : str::test_button_notpressed), barrel ? C_ACCENT : 0xFFC9C9D1);
    tp::Status st = gServer->status();
    std::wstring g;
    if (st.touchActive) g = W(tp::plural(S8(str::test_touch_active), st.touchCount, gLang.tag()));
    else if (st.penNear) g = S(str::test_touch_blocked);
    else g = S(str::test_touch_none);
    item(str::test_touch, g, 0xFFC9C9D1);
    std::wstring d = L"–";
    if (st.connected && st.rttMs >= 0)
      d = W(tp::fmt(S8(str::test_delay_value), {{"ms", std::to_string(max(1, st.rttMs / 2))}, {"net", netName(st.usb)}}));
    item(str::test_delay, d, 0xFFC9C9D1);
    int a = gActive.load();
    if (a >= (int)all.size()) a = 0;
    std::string name = a == 0 ? S8(str::pset_global_title) : all[a].name;
    std::wstring using_ = W(tp::fmt(S8(str::pset_using), {{"profile", name}}));
    p.text(using_, 12, false, C_TEXT, RectF(x, y, dipW - 28 - x, 34), 2);
  }

  // ---------------------------------------------------------------- dialogs

  RectF dlgBox;
  void paintDialog(Painter& p, const tp::Profile& pr) {
    p.fill(RectF(0, 0, dipW, dipH), gLight ? 0x5214141C : 0xB8050507);
    add(RectF(0, 0, dipW, dipH), 999);  // swallow clicks outside the box
    if (dlg == ADD) {
      // Sizes are measured from the content: header, search, list, buttons, with fixed gaps between.
      const float pad = 24, rowH = 48, gap = 6;
      const int visRows = 6;
      const float listH = visRows * (rowH + gap) - gap;
      float h = pad + 24 + 6 + 18 + 16 + 40 + 12 + listH + 20 + 40 + pad;
      dlgBox = RectF((dipW - 480) / 2, (dipH - h) / 2, 480, h);
      box(p);
      float x = dlgBox.X + pad, w = dlgBox.Width - 2 * pad, y = dlgBox.Y + pad;
      p.text(S(str::pset_add), 17, true, C_TEXT, RectF(x, y, w, 24));
      y += 24 + 6;
      p.text(S(str::pset_add_body), 13, false, C_TEXT2, RectF(x, y, w, 18));
      y += 18 + 16;
      RectF sf(x, y, w, 40);
      p.fill(sf, 0xFF1A1A1F, 8);
      p.stroke(sf, 0xFF34343C, 8);
      p.icon(icons::I_search, x + 12, y + (40 - 18) / 2, 18, 0xFF8A8A93);
      placeEdit(searchEdit, RectF(x + 40, y + (40 - 20) / 2, w - 52, 20), L"", S(str::pset_add_search), 60);
      y += 40 + 12;
      RectF list(x, y, w, listH);
      int maxScroll = max(0, (int)shown.size() - visRows);
      addScroll = max(0, min(addScroll, maxScroll));
      bool scrolls = maxScroll > 0;
      float rw = scrolls ? w - 12 : w;
      if (shown.empty()) {
        float th = p.textHeight(S(str::pset_add_nomatch), 13, false, w - 40);
        p.text(S(str::pset_add_nomatch), 13, false, C_TEXT2, RectF(x + 20, y + (listH - th) / 2, w - 40, th + 2), 1, true, false);
      }
      for (int i = addScroll; i < (int)shown.size() && i < addScroll + visRows; i++) {
        float ry = y + (i - addScroll) * (rowH + gap);
        RectF r(x, ry, rw, rowH);
        p.fill(r, hover == 700 + i ? 0xFF22222A : C_BTN, 9);
        p.stroke(r, 0xFF2C2C33, 9);
        Bitmap* ic = programIcon(shown[i].path);
        if (ic) p.g.DrawImage(ic, RectF(x + 12, ry + (rowH - 28) / 2, 28, 28));
        bool has;
        {
          std::lock_guard<std::mutex> l(gProfMu);
          has = gProfiles.match(shown[i].exe) != 0;
        }
        float hw = has ? p.measure(S(str::pset_add_has), 12, false) + 12 : 0;
        p.text(W(shown[i].name), 14, false, C_TEXT, RectF(x + 52, ry, rw - 64 - hw, rowH));
        if (has) p.text(S(str::pset_add_has), 12, false, 0xFF8A8A93, RectF(x + rw - 12 - hw, ry, hw, rowH), 2);
        add(r, 700 + i);
      }
      if (scrolls) {
        float th = max(28.f, listH * visRows / (float)shown.size());
        float ty = y + (listH - th) * addScroll / (float)maxScroll;
        p.fill(RectF(x + w - 4, y, 4, listH), 0xFF1F1F25, 2);
        p.fill(RectF(x + w - 4, ty, 4, th), 0xFF4A4A52, 2);
      }
      y += listH + 20;
      button(p, RectF(x, y, 130, 40), S(str::pset_add_browse), 791, false);
      button(p, RectF(x + w - 110, y, 110, 40), S(str::pset_add_cancel), 790, false);
    } else if (dlg == REMOVE) {
      dlgBox = RectF((dipW - 420) / 2, (dipH - 170) / 2, 420, 170);
      box(p);
      std::wstring q = W(tp::fmt(S8(str::pset_remove_confirm), {{"app", pr.name}}));
      p.text(q, 15, false, C_TEXT, RectF(dlgBox.X + 22, dlgBox.Y + 22, dlgBox.Width - 44, 70), 0, true, false);
      float bx = dlgBox.X + dlgBox.Width - 22;
      button(p, RectF(bx - 110, dlgBox.Y + 112, 110, 40), S(str::pset_remove_yes), 801, true);
      button(p, RectF(bx - 230, dlgBox.Y + 112, 110, 40), S(str::pset_remove_no), 800, false);
    } else if (dlg == SLOT || dlg == PENKEY) {
      bool full = dlg == SLOT;
      float h = full ? 574 : 230;
      dlgBox = RectF((dipW - 520) / 2, (dipH - h) / 2, 520, h);
      box(p);
      float x = dlgBox.X + 24, w = dlgBox.Width - 48, y = dlgBox.Y + 22;
      p.text(S(full ? str::sc_title : str::pset_penbtn_set), 18, true, C_TEXT, RectF(x, y, w, 24));
      y += 40;
      if (full) {
        p.text(S(str::sc_icon_label), 13, true, C_TEXT2, RectF(x, y, w / 2, 18));
        p.text(S(str::sc_icon_help), 12, false, 0xFF8A8A93, RectF(x + w / 2, y, w / 2, 18), 2);
        y += 26;
        const int gridN = (int)(sizeof kGrid / sizeof kGrid[0]);
        for (int i = 0; i < gridN; i++) {
          float gx = x + (w - (9 * 52 - 8)) / 2 + (i % 9) * 52, gy = y + (i / 9) * 48;
          RectF t(gx, gy, 44, 40);
          bool on = draft.icon == kGrid[i];
          p.fill(t, on ? 0xFF1B2A3D : (hover == 900 + i ? 0xFF24242A : C_BTN), 8);
          p.stroke(t, on ? C_ACCENT : 0xFF2C2C33, 8, on ? 2.f : 1.f);
          p.icon(iconIdByName(kGrid[i]), gx + 11, gy + 9, 22, on ? C_ACCENT : C_TEXT);
          add(t, 900 + i);
        }
        y += 3 * 48 + 12;
        p.text(S(str::sc_name_label), 13, true, C_TEXT2, RectF(x, y, w, 18));
        y += 24;
        RectF nf(x, y, w, 38);
        p.fill(nf, 0xFF1A1A1F, 8);
        p.stroke(nf, 0xFF34343C, 8);
        placeEdit(nameEdit, RectF(x + 12, y + (38 - 20) / 2, w - 24, 20), W(draft.name), S(str::sc_name_hint), 40);
        y += 44;
        p.text(S(str::sc_name_help), 12, false, 0xFF8A8A93, RectF(x, y, w, 16));
        y += 28;
      }
      bool sw = full && draft.vk == tp::kVkSwitchArea;
      if (full) {
        p.text(S(str::area_switch_toggle), 13, true, C_TEXT2, RectF(x, y, w - 60, 40));
        toggle(p, x + w - 44, y + 20, sw, 965);
        y += 40 + 8;
      }
      p.text(S(str::sc_keys_label), 13, true, sw ? 0xFF5E5E66 : C_TEXT2, RectF(x, y, w, 18));
      y += 24;
      RectF kb(x, y, w, 40);
      p.fill(kb, sw ? 0xFF141417 : 0xFF1A1A1F, 8);
      p.stroke(kb, capturing ? C_ACCENT : sw ? 0xFF24242A : 0xFF34343C, 8, capturing ? 2.f : 1.f);
      std::wstring kt = sw ? S(str::area_switch_help)
                           : capturing ? S(str::sc_keys_press) : draft.vk ? keysText(draft.mods, draft.keyLabel) : S(str::sc_keys_key_hint);
      bool strong = !sw && !capturing && draft.vk;
      p.text(kt, sw ? 12.5f : 14, strong, strong ? C_TEXT : 0xFF8A8A93, RectF(x + 12, y, w - 24, 40));
      if (!sw) add(kb, 960);
      float by = dlgBox.Y + dlgBox.Height - 62;
      float bx = dlgBox.X + dlgBox.Width - 24;
      button(p, RectF(bx - 110, by, 110, 40), S(str::sc_btn_save), 971, true);
      button(p, RectF(bx - 230, by, 110, 40), S(str::sc_btn_cancel), 970, false);
      if (full) button(p, RectF(x, by, 130, 40), S(str::sc_btn_clear), 972, false);
    }
  }

  void box(Painter& p) {
    p.fill(dlgBox, 0xFF17171C, 14);
    p.stroke(dlgBox, 0xFF2C2C33, 14);
    add(dlgBox, 998);
  }

  // A native text box placed inside a field we draw ourselves (so it lines up with the rest of the design).
  void placeEdit(HWND& e, RectF r, const std::wstring& init, const std::wstring& cue, int limit) {
    float s = scale();
    if (!e) {
      e = CreateWindowExW(0, L"EDIT", init.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, nullptr, gInst, nullptr);
      SendMessageW(e, EM_SETLIMITTEXT, limit, 0);
      SendMessageW(e, EM_SETCUEBANNER, TRUE, (LPARAM)cue.c_str());
      SetWindowSubclass(e, editKeys, 1, (DWORD_PTR)this);
      SendMessageW(e, WM_SETFONT, (WPARAM)editFontFor(s), FALSE);
      SetFocus(e);
    }
    if (editFontScale != s) SendMessageW(e, WM_SETFONT, (WPARAM)editFontFor(s), TRUE);
    SetWindowPos(e, nullptr, (int)std::lround(r.X * s), (int)std::lround(r.Y * s), (int)std::lround(r.Width * s),
                 (int)std::lround(r.Height * s), SWP_NOZORDER | SWP_NOACTIVATE);
  }
  HFONT editFontFor(float s) {
    if (!editFont || editFontScale != s) {
      if (editFont) DeleteObject(editFont);
      editFont = CreateFontW(-(int)std::lround(14 * s), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
      editFontScale = s;
      if (nameEdit) SendMessageW(nameEdit, WM_SETFONT, (WPARAM)editFont, TRUE);
      if (searchEdit) SendMessageW(searchEdit, WM_SETFONT, (WPARAM)editFont, TRUE);
    }
    return editFont;
  }
  // Esc / Enter typed in a text box act on the dialog.
  static LRESULT CALLBACK editKeys(HWND e, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    auto* self = (PenSettingsWindow*)ref;
    if (m == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_RETURN)) {
      if (wp == VK_ESCAPE) self->closeDialog();
      else if (self->dlg == SLOT) self->dialogClick(971);
      else if (self->dlg == ADD && self->shown.size() == 1) self->dialogClick(700);
      return 0;
    }
    if (m == WM_CHAR && (wp == VK_ESCAPE || wp == VK_RETURN)) return 0;  // no beep
    if (m == WM_NCDESTROY) RemoveWindowSubclass(e, editKeys, 1);
    return DefSubclassProc(e, m, wp, lp);
  }
  void filterApps() {
    std::string q;
    if (searchEdit) {
      wchar_t b[64];
      GetWindowTextW(searchEdit, b, 64);
      q = lowerAscii(U8(b));
    }
    shown.clear();
    for (auto& a : apps) if (q.empty() || a.key.find(q) != std::string::npos || a.exe.find(q) != std::string::npos) shown.push_back(a);
    addScroll = 0;
  }
  void addApp(const std::wstring& path, std::string name) {
    std::string exe = exeNameLower(path);
    int existing;
    {
      std::lock_guard<std::mutex> l(gProfMu);
      existing = gProfiles.match(exe);
      if (existing == 0) {
        tp::Profile np = gProfiles.list[0];
        np.name = name;
        np.exe = exe;
        np.path = U8(path);
        if (exe.find("clipstudio") != std::string::npos && np.slots[1].icon == "redo") {
          np.slots[1].mods = 1;
          np.slots[1].vk = 'Y';
          np.slots[1].keyLabel = "Y";
        }
        gProfiles.list.push_back(np);
        sel = (int)gProfiles.list.size() - 1;
      } else {
        sel = existing;  // already has settings: just open them
      }
    }
    if (existing == 0) {
      tp::Log::get().pc("Added pen settings for " + name);
      saveProfiles();
    }
    clearLayer();
    closeDialog();
  }
  float editFontScale = 0;

  void closeDialog() {
    dlg = NONE;
    capturing = false;
    if (nameEdit) DestroyWindow(nameEdit), nameEdit = nullptr;
    if (searchEdit) DestroyWindow(searchEdit), searchEdit = nullptr;
    SetFocus(hwnd);
    redraw();
  }

  void openSlot(int i) {
    tp::Profile pr = prof();
    editSlot = i;
    draft = pr.slots[i];
    if (draft.icon.empty()) draft.icon = "brush";
    dlg = SLOT;
    capturing = draft.vk == 0;
    redraw();
  }

  void openPenKey() {
    tp::Profile pr = prof();
    draft = tp::Slot();
    draft.mods = pr.penMods;
    draft.vk = pr.penVk;
    draft.keyLabel = pr.penKeyLabel;
    dlg = PENKEY;
    capturing = true;
    redraw();
  }

  // ---------------------------------------------------------------- input

  void click(int id) override {
    if (dlg != NONE) { dialogClick(id); return; }
    if (id == 2) {
      apps = installedApps();  // fresh each time, so newly installed apps show up
      shown = apps;
      addScroll = 0;
      dlg = ADD;
    } else if (id == 3) {
      selPt = -1;
      edit([](tp::Profile& p) { p.curve = tp::Curve(); });
    } else if (id == 4) {
      clearLayer();
    } else if (id >= 10 && id <= 12) {
      page = id - 10;
    } else if (id >= 70 && id <= 72) {
      areaOption(id - 70);
    } else if (id == 75) {
      chooseAppArea();
    } else if (id >= 300 && id < 400) {
      sel = id - 300;
      selPt = -1;
      clearLayer();
    } else if (id >= 40 && id < 44) {
      int m = id - 40;
      edit([m](tp::Profile& p) { p.penMode = m; });
    } else if (id == 45) {
      openPenKey();
    } else if (id >= 50 && id < 55) {
      openSlot(id - 50);
    } else if (id >= 60 && id < 65) {
      int i = id - 60;
      tp::Profile pr = prof();
      if (pr.slots[i].empty()) openSlot(i);
      else edit([i](tp::Profile& p) { p.slots[i].enabled = !p.slots[i].enabled; });
    }
    redraw();
  }

  void dialogClick(int id) {
    if (dlg == ADD) {
      if (id >= 700 && id < 700 + (int)shown.size()) {
        AppEntry a = shown[id - 700];
        addApp(a.path, a.name);
      } else if (id == 791) {
        wchar_t file[MAX_PATH] = L"";
        std::wstring filter = S(str::pset_add_filetype) + std::wstring(L" (*.exe)") + L'\0' + L"*.exe" + L'\0' + L'\0';
        wchar_t* pf = nullptr;
        SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &pf);
        OPENFILENAMEW of{sizeof of};
        of.hwndOwner = hwnd;
        of.lpstrFilter = filter.c_str();
        of.lpstrFile = file;
        of.nMaxFile = MAX_PATH;
        of.lpstrInitialDir = pf;
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_DONTADDTORECENT;
        BOOL ok = GetOpenFileNameW(&of);
        CoTaskMemFree(pf);
        if (ok) addApp(file, programName(file));
      } else if (id == 790 || id == 999) {
        closeDialog();
      }
    } else if (dlg == REMOVE) {
      if (id == 801 && sel > 0) {
        {
          std::lock_guard<std::mutex> l(gProfMu);
          gProfiles.list.erase(gProfiles.list.begin() + sel);
        }
        sel = 0;
        saveProfiles();
        useProfile(0);
        closeDialog();
      } else if (id == 800 || id == 999) {
        closeDialog();
      }
    } else {
      if (id >= 900 && id < 900 + (int)(sizeof kGrid / sizeof kGrid[0])) draft.icon = kGrid[id - 900];
      else if (id == 960) { capturing = true; SetFocus(hwnd); }
      else if (id == 965) {
        if (draft.vk == tp::kVkSwitchArea) {
          draft.vk = 0, draft.mods = 0, draft.keyLabel.clear();
          capturing = true;
          SetFocus(hwnd);
        } else {
          draft.vk = tp::kVkSwitchArea, draft.mods = 0, draft.keyLabel = "Switch area";
          capturing = false;
          if (draft.icon.empty() || draft.icon == "brush") draft.icon = "area";
        }
      }
      else if (id == 970 || id == 999) closeDialog();
      else if (id == 972) {
        int i = editSlot;
        edit([i](tp::Profile& p) { p.slots[i] = tp::Slot(); });
        closeDialog();
      } else if (id == 971) {
        if (!draft.vk) { capturing = true; SetFocus(hwnd); redraw(); return; }
        if (dlg == SLOT) {
          if (nameEdit) {
            wchar_t b[64];
            GetWindowTextW(nameEdit, b, 64);
            draft.name = U8(b);
          }
          draft.enabled = true;
          int i = editSlot;
          tp::Slot d = draft;
          edit([i, d](tp::Profile& p) { p.slots[i] = d; });
        } else {
          tp::Slot d = draft;
          edit([d](tp::Profile& p) { p.penMods = d.mods; p.penVk = d.vk; p.penKeyLabel = d.keyLabel; });
        }
        closeDialog();
      }
    }
    redraw();
  }

  // curve points / slider dragging (mouse, or the pen acting as a mouse)
  void dragTo(float mx, float my) {
    int d = drag;
    if (d == 100) {
      float v = (mx - slider.X) / slider.Width * 2 - 1;
      v = max(-1.f, min(1.f, v));
      edit([v](tp::Profile& p) { p.curve.setFeel(v); }, false);
      return;
    }
    tp::Profile pr = prof();
    int n = (int)pr.curve.pts.size();
    if (d < 0 || d >= n) return;
    // Dragging an inner point well off the graph removes it (it shows faded until you let go).
    bool inner = d > 0 && d < n - 1;
    bool off = inner && (mx < curveBox.X - 22 || mx > curveBox.X + curveBox.Width + 22 || my < curveBox.Y - 22 ||
                         my > curveBox.Y + curveBox.Height + 22);
    if (off != removing) { removing = off; redraw(); }
    if (off) return;
    float vx = (mx - curveBox.X) / curveBox.Width, vy = (curveBox.Y + curveBox.Height - my) / curveBox.Height;
    auto cl = [](float v, float a, float b) { return max(a, min(b, v)); };
    edit([&](tp::Profile& p) {
      auto& q = p.curve.pts;
      float lo = d == 0 ? 0.f : q[d - 1].first + 0.03f, hi = d == n - 1 ? 1.f : q[d + 1].first - 0.03f;
      q[d] = {cl(vx, lo, hi), cl(vy, 0, 1)};
    }, false);
  }

  // Click on the graph: grab the nearest point, or add one where you click (up to 8).
  void curveDown(float mx, float my) {
    tp::Profile pr = prof();
    auto& q = pr.curve.pts;
    int hitPt = -1;
    float best = 12;
    for (int i = 0; i < (int)q.size(); i++) {
      float dd = std::hypot(cx(q[i].first) - mx, cy(q[i].second) - my);
      if (dd < best) best = dd, hitPt = i;
    }
    if (hitPt < 0) {
      float vx = (mx - curveBox.X) / curveBox.Width, vy = (curveBox.Y + curveBox.Height - my) / curveBox.Height;
      if (!curveBox.Contains(mx, my) || (int)q.size() >= tp::Curve::kMaxPoints) return;
      if (vx <= q.front().first + 0.03f || vx >= q.back().first - 0.03f) return;
      int at = 1;
      while (at < (int)q.size() && q[at].first < vx) at++;
      if (std::fabs(q[at - 1].first - vx) < 0.03f || std::fabs(q[at].first - vx) < 0.03f) return;
      float vyc = max(0.f, min(1.f, vy));
      edit([&](tp::Profile& p) { p.curve.pts.insert(p.curve.pts.begin() + at, {vx, vyc}); }, false);
      hitPt = at;
    }
    drag = hitPt;
    selPt = hitPt;
    removing = false;
    SetCapture(hwnd);
    redraw();
  }

  void ensureLayer() {
    float s = scale();
    int w = (int)std::lround(canvas.Width * s), h = (int)std::lround(canvas.Height * s);
    if (w <= 0 || h <= 0) return;
    if (layer && layerScale == s && (int)layer->GetWidth() == w && (int)layer->GetHeight() == h) return;
    layer.reset(new Bitmap(w, h, PixelFormat32bppPARGB));
    layerScale = s;
    clearLayer();
  }
  void clearLayer() {
    cur.clear();
    drawing = false;
    if (!layer) return;
    Graphics g(layer.get());
    g.Clear(Color(0xFFF4F4F1));
    redraw();
  }
  static float inkWidth(float p) { return 0.6f + 10.f * p; }
  void drawSegment() {
    size_t n = cur.size();
    if (!layer || n == 0) return;
    Graphics g(layer.get());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    float s = layerScale;
    auto X = [&](const PrevPt& q) { return (q.x - canvas.X) * s; };
    auto Y = [&](const PrevPt& q) { return (q.y - canvas.Y) * s; };
    SolidBrush ink{Color(0xFF1A1A1E)};
    if (n == 1) {
      if (cur[0].p <= 0.002f) return;
      float r = inkWidth(cur[0].p) * s / 2;
      g.FillEllipse(&ink, X(cur[0]) - r, Y(cur[0]) - r, 2 * r, 2 * r);
      return;
    }
    const PrevPt& a = cur[n - 2];
    const PrevPt& b = cur[n - 1];
    float pw = (a.p + b.p) / 2;
    if (pw <= 0.002f) return;  // below Min: no ink, like in a drawing app
    PointF from, ctrl, to;
    if (n == 2) {
      from = PointF(X(a), Y(a));
      ctrl = from;
      to = PointF((X(a) + X(b)) / 2, (Y(a) + Y(b)) / 2);
    } else {
      const PrevPt& z = cur[n - 3];
      from = PointF((X(z) + X(a)) / 2, (Y(z) + Y(a)) / 2);
      ctrl = PointF(X(a), Y(a));
      to = PointF((X(a) + X(b)) / 2, (Y(a) + Y(b)) / 2);
    }
    Pen pen{Color(0xFF1A1A1E), inkWidth(pw) * s};
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    PointF c1(from.X + 2.f / 3 * (ctrl.X - from.X), from.Y + 2.f / 3 * (ctrl.Y - from.Y));
    PointF c2(to.X + 2.f / 3 * (ctrl.X - to.X), to.Y + 2.f / 3 * (ctrl.Y - to.Y));
    g.DrawBezier(&pen, from, c1, c2, to);
  }

  bool msg(UINT m, WPARAM wp, LPARAM lp, LRESULT& res) override {
    float s = scale();
    if (m == WM_POINTERDOWN || m == WM_POINTERUPDATE || m == WM_POINTERUP || m == WM_POINTERLEAVE) {
      UINT32 id = GET_POINTERID_WPARAM(wp);
      POINTER_INPUT_TYPE type = PT_POINTER;
      GetPointerType(id, &type);
      if (type != PT_PEN) return false;
      UINT32 count = 64;
      POINTER_PEN_INFO hist[64];
      if (!GetPointerPenInfoHistory(id, &count, hist) || count == 0) {
        count = 1;
        if (!GetPointerPenInfo(id, &hist[0])) return false;
      }
      POINTER_PEN_INFO& pi = hist[0];  // newest
      lastPointer = tp::nowMs();
      bool contact = (pi.pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
      bool inRange = (pi.pointerInfo.pointerFlags & POINTER_FLAG_INRANGE) != 0 && m != WM_POINTERLEAVE;
      hoverState = contact ? 2 : (inRange ? 1 : 0);
      tiltKnown = (pi.penMask & PEN_MASK_TILT_X) != 0;
      tiltX = pi.tiltX;
      tiltY = pi.tiltY;
      barrel = (pi.penFlags & PEN_FLAG_BARREL) != 0;
      if (gLastRaw.load() < 0) gLastOut = contact ? pi.pressure / 1024.f : 0.f;  // a pen that isn't the tablet
      auto toDip = [&](POINT sp, float& x, float& y) {
        ScreenToClient(hwnd, &sp);
        x = sp.x / s;
        y = sp.y / s;
      };
      float x, y;
      toDip(pi.pointerInfo.ptPixelLocation, x, y);
      // Only the drawing area takes pen strokes; everywhere else the pen acts as a mouse.
      bool overCanvas = page == 0 && dlg == NONE && canvas.Contains(x, y);
      if (!drawing && !(m == WM_POINTERDOWN && overCanvas)) {
        redraw();
        return false;
      }
      if (m == WM_POINTERDOWN) {
        cur.clear();
        drawing = true;
      }
      for (int i = (int)count - 1; i >= 0 && drawing; i--) {
        POINTER_PEN_INFO& h = hist[i];
        if (!(h.pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT)) continue;
        float hx, hy;
        toDip(h.pointerInfo.ptPixelLocation, hx, hy);
        if (!canvas.Contains(hx, hy)) {  // strokes stop at the edge of the drawing area
          drawing = false;
          cur.clear();
          break;
        }
        if (!cur.empty() && std::fabs(cur.back().x - hx) < 0.3f && std::fabs(cur.back().y - hy) < 0.3f) continue;
        cur.push_back({hx, hy, h.pressure / 1024.f});
        drawSegment();
      }
      if (m == WM_POINTERUP || !contact) {
        cur.clear();
        drawing = false;
      }
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_LBUTTONDOWN && dlg == NONE) {
      int id = hit((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      if (page == 0 && id == 20) {
        curveDown((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
        res = 0;
        return true;
      }
      if (page == 0 && id == 23) {
        drag = 100;
        SetCapture(hwnd);
        dragTo((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
        res = 0;
        return true;
      }
    }
    if (m == WM_MOUSEMOVE && drag >= 0) {
      dragTo((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      res = 0;
      return true;
    }
    if ((m == WM_LBUTTONUP || m == WM_CAPTURECHANGED) && drag >= 0) {
      if (removing && drag < 100) {
        int d = drag;
        edit([d](tp::Profile& p) { if (d > 0 && d < (int)p.curve.pts.size() - 1) p.curve.pts.erase(p.curve.pts.begin() + d); }, false);
        selPt = -1;
      }
      removing = false;
      drag = -1;
      if (m == WM_LBUTTONUP) ReleaseCapture();
      saveProfiles();
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_RBUTTONUP && dlg == NONE) {
      int id = hit((short)LOWORD(lp) / s, (short)HIWORD(lp) / s);
      if (id > 300 && id < 400) {
        sel = id - 300;
        HMENU mn = CreatePopupMenu();
        AppendMenuW(mn, MF_STRING, 1, S(str::pset_remove).c_str());
        POINT pt;
        GetCursorPos(&pt);
        int r = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(mn);
        if (r == 1) dlg = REMOVE;
        redraw();
      }
      res = 0;
      return true;
    }
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && dlg != NONE) {
      int vk = (int)wp;
      if (capturing && vk != VK_CONTROL && vk != VK_SHIFT && vk != VK_MENU && vk != VK_LWIN && vk != VK_RWIN) {
        if (vk == VK_ESCAPE && draft.vk) { capturing = false; redraw(); res = 0; return true; }
        int mods = (GetKeyState(VK_CONTROL) < 0 ? 1 : 0) | (GetKeyState(VK_SHIFT) < 0 ? 2 : 0) | (GetKeyState(VK_MENU) < 0 ? 4 : 0);
        draft.mods = mods;
        draft.vk = vk;
        draft.keyLabel = vkLabel(vk);
        capturing = false;
        redraw();
        res = 0;
        return true;
      }
      if (vk == VK_ESCAPE) { closeDialog(); res = 0; return true; }
      if (vk == VK_RETURN) { dialogClick(971); res = 0; return true; }
    }
    if (m == WM_TIMER) {
      // Only repaint when something shown changed (keeps the app light while this window is open).
      bool dirty = false;
      if (tp::nowMs() - lastPointer > 400 && hoverState != 0) hoverState = 0, dirty = true;
      if (++ticks % 8 == 0) dirty = true;  // readouts (delay, gesture) about once a second
      if (dirty && IsWindowVisible(hwnd)) redraw();
      res = 0;
      return true;
    }
    if (m == WM_MOUSEWHEEL && dlg == ADD) {
      addScroll -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 2;
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_COMMAND && HIWORD(wp) == EN_CHANGE && (HWND)lp == searchEdit && searchEdit) {
      filterApps();
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_CTLCOLOREDIT) {
      HDC dc = (HDC)wp;
      SetTextColor(dc, TRGB(0xFFE6E6EA));
      SetBkColor(dc, TRGB(0xFF1A1A1F));
      static HBRUSH brDark = CreateSolidBrush(RGB(0x1A, 0x1A, 0x1F)), brLight = CreateSolidBrush(RGB(0xFF, 0xFF, 0xFF));
      res = (LRESULT)(gLight ? brLight : brDark);
      return true;
    }
    if (m == WM_DPICHANGED) layer.reset();
    return false;
  }
};

static int penSettingsSelected() { return gPenSet ? gPenSet->sel : 0; }
static bool penSettingsInFront() { return gPenSet && GetForegroundWindow() == gPenSet->hwnd; }
static void penSettingsActiveChanged() {
  if (gPenSet && IsWindowVisible(gPenSet->hwnd)) gPenSet->redraw();
}

static void openPenSettings() {
  if (!gPenSet) {
    gPenSet = new PenSettingsWindow();
    createTpWindow(gPenSet, S(str::pset_title).c_str(), false);
    SetTimer(gPenSet->hwnd, 1, 120, nullptr);
  }
  gPenSet->sel = gActive;
  gPenSet->show();
}

// ================================================================ log window

struct LogWindow : TpWindow {
  int scrollFromEnd = 0;  // lines scrolled up from the newest
  bool copied = false;
  LogWindow() { dipW = 760; dipH = 520; }
  void paint(Painter& p) override {
    titleBar(p, S(str::log_title), false);
    auto lines = tp::Log::get().snapshot();
    RectF box(16, 54, dipW - 32, dipH - 54 - 70);
    p.fill(box, 0xFF0E0E10, 8);
    p.stroke(box, C_LINE, 8);
    float lh = 18;
    int vis = (int)((box.Height - 16) / lh);
    int maxScroll = max(0, (int)lines.size() - vis);
    scrollFromEnd = min(scrollFromEnd, maxScroll);
    int first = max(0, (int)lines.size() - vis - scrollFromEnd);
    if (lines.empty()) p.text(S(str::log_empty), 13, false, C_TEXT3, box, 1);
    p.g.SetClip(box);
    float y = box.Y + 8;
    for (int i = first; i < (int)lines.size() && i < first + vis; i++) {
      auto& l = lines[i];
      if (l.source.empty()) {  // session header (with date)
        p.text(W(l.text), 12, true, 0xFF6E6E78, RectF(box.X + 12, y, box.Width - 24, lh));
        y += lh;
        continue;
      }
      bool tab = l.source == "Tablet";
      bool crash = l.text.compare(0, 7, "Crashed") == 0;
      p.text(W(l.time), 12, false, 0xFF8A8A93, RectF(box.X + 12, y, 70, lh));
      p.text(S(tab ? str::log_source_tablet : str::log_source_pc), 12, true, tab ? 0xFF8CC0FF : 0xFFC9C9D1, RectF(box.X + 82, y, 70, lh));
      p.text(W(l.text), 12, crash, crash ? 0xFFFF8A80 : C_TEXT, RectF(box.X + 154, y, box.Width - 166, lh));
      y += lh;
    }
    p.g.ResetClip();
    float by = dipH - 56;
    button(p, RectF(16, by, 110, 40), S(copied ? str::log_copied : str::log_copy), 1, false);
    button(p, RectF(136, by, 110, 40), S(str::log_save), 2, false);
    button(p, RectF(dipW - 16 - 110, by, 110, 40), S(str::log_clear), 3, false);
  }
  void click(int id) override {
    std::wstring text = W(tp::Log::get().asText());
    if (id == 1) {
      if (OpenClipboard(hwnd)) {
        EmptyClipboard();
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
        if (g) {
          memcpy(GlobalLock(g), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
          GlobalUnlock(g);
          SetClipboardData(CF_UNICODETEXT, g);
        }
        CloseClipboard();
        copied = true;
        SetTimer(hwnd, 2, 1500, nullptr);
      }
    } else if (id == 2) {
      wchar_t file[MAX_PATH] = L"Slate-log.txt";
      OPENFILENAMEW of{sizeof of};
      of.hwndOwner = hwnd;
      of.lpstrFilter = L"Text\0*.txt\0\0";
      of.lpstrFile = file;
      of.nMaxFile = MAX_PATH;
      of.lpstrDefExt = L"txt";
      of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
      if (GetSaveFileNameW(&of)) {
        FILE* f = _wfopen(file, L"wb");
        if (f) {
          std::string u = U8(text);
          fwrite("\xEF\xBB\xBF", 1, 3, f);
          fwrite(u.data(), 1, u.size(), f);
          fclose(f);
        }
      }
    } else if (id == 3) {
      tp::Log::get().clear();
      scrollFromEnd = 0;
    }
    redraw();
  }
  bool msg(UINT m, WPARAM wp, LPARAM, LRESULT& res) override {
    if (m == WM_MOUSEWHEEL) {
      scrollFromEnd = max(0, scrollFromEnd + GET_WHEEL_DELTA_WPARAM(wp) / 40);
      redraw();
      res = 0;
      return true;
    }
    if (m == WM_TIMER && wp == 2) {
      KillTimer(hwnd, 2);
      copied = false;
      redraw();
      res = 0;
      return true;
    }
    return false;
  }
};
static LogWindow* gLogWin;
static void openLog() {
  if (!gLogWin) {
    gLogWin = new LogWindow();
    createTpWindow(gLogWin, S(str::log_title).c_str(), false);
  }
  gLogWin->scrollFromEnd = 0;
  gLogWin->show();
}

// ================================================================ about window

// Draws paragraphs with justified lines (the last line of each paragraph stays left-aligned).
// Words are split at spaces; Chinese, Japanese and Korean text can break between any two characters.
static float drawJustified(Painter& p, const std::wstring& text, float px, ARGB color, float x, float y, float w, float lineH,
                           float paraGap, bool draw) {
  StringFormat tf(StringFormat::GenericTypographic());
  tf.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
  Font* f = font(px, false);
  SolidBrush br{Color(T(color))};
  auto width = [&](const std::wstring& t) {
    RectF out;
    p.g.MeasureString(t.c_str(), -1, f, PointF(0, 0), &tf, &out);
    return out.Width;
  };
  float space = width(L" ");
  auto cjk = [](wchar_t c) { return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF); };
  float yy = y;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find(L"\n\n", start);
    std::wstring para = text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
    // tokens: words, or single CJK characters; "gapBefore" = a space separates it from the previous token
    struct Tok { std::wstring t; bool gapBefore; float w; };
    std::vector<Tok> toks;
    bool gap = false;
    std::wstring cur;
    auto flush = [&]() { if (!cur.empty()) { toks.push_back({cur, gap, 0}); gap = false; cur.clear(); } };
    for (wchar_t ch : para) {
      if (ch == L' ' || ch == L'\n') { flush(); gap = !toks.empty(); continue; }
      if (cjk(ch)) { flush(); toks.push_back({std::wstring(1, ch), gap, 0}); gap = false; continue; }
      cur += ch;
    }
    flush();
    for (auto& t : toks) t.w = width(t.t);
    size_t i = 0;
    while (i < toks.size()) {
      size_t j = i;
      float lw = 0;
      int gaps = 0, joints = 0;
      while (j < toks.size()) {
        float add = toks[j].w + (j > i && toks[j].gapBefore ? space : 0);
        if (j > i && lw + add > w) break;
        lw += add;
        if (j > i) { if (toks[j].gapBefore) gaps++; else joints++; }
        j++;
      }
      bool last = j >= toks.size();
      float extra = last ? 0 : (w - lw);
      // spread the extra room over the spaces; lines of CJK text spread it between characters
      float perGap = gaps ? extra / gaps : 0, perJoint = (!gaps && joints) ? extra / joints : 0;
      if (draw) {
        float xx = x;
        for (size_t k = i; k < j; k++) {
          if (k > i) xx += toks[k].gapBefore ? space + perGap : perJoint;
          p.g.DrawString(toks[k].t.c_str(), -1, f, PointF(xx, yy), &tf, &br);
          xx += toks[k].w;
        }
      }
      yy += lineH;
      i = j;
    }
    if (end == std::wstring::npos) break;
    yy += paraGap;
    start = end + 2;
  }
  return yy - y;
}

// ================================================================ update check
// Reads the itch.io devlog and the VERSION file on GitHub; never downloads or installs anything.
enum UpdState { UPD_IDLE, UPD_CHECKING, UPD_LATEST, UPD_FOUND, UPD_FAILED };
static std::atomic<int> gUpdState{UPD_IDLE};
static std::string gUpdNotified;  // version we already showed a notification for

static std::string httpGet(const std::wstring& url) {
  std::string out;
  URL_COMPONENTS u{sizeof u};
  wchar_t host[256], path[1024];
  u.lpszHostName = host;
  u.dwHostNameLength = 256;
  u.lpszUrlPath = path;
  u.dwUrlPathLength = 1024;
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return out;
  std::wstring ua = L"Slate/" + W(kVersion) + L" (Windows; update check)";
  HINTERNET ses = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) ses = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) return out;
  WinHttpSetTimeouts(ses, 8000, 8000, 8000, 10000);
  HINTERNET con = WinHttpConnect(ses, host, u.nPort, 0);
  HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                      : nullptr;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      char buf[8192];
      DWORD got = 0;
      while (out.size() < (4u << 20) && WinHttpReadData(req, buf, sizeof buf, &got) && got) out.append(buf, got);
    }
  }
  if (req) WinHttpCloseHandle(req);
  if (con) WinHttpCloseHandle(con);
  WinHttpCloseHandle(ses);
  return out;
}

// manual: from the About button (no notification, just the result there).
static void checkUpdates(bool manual) {
  int expected = gUpdState;
  if (expected == UPD_CHECKING) return;
  gUpdState = UPD_CHECKING;
  std::thread([manual] {
    std::string page = httpGet(W(tp::kDevlogUrl)), file = httpGet(W(tp::kVersionUrl));
    std::string v = tp::pickUpdate(kVersion, page, file);
    bool failed = tp::highestSlateVersion(page).empty() && tp::versionFileValue(file).empty();
    {
      std::lock_guard<std::mutex> l(gUpdMu);
      gUpdate = v;
    }
    gUpdState = !v.empty() ? UPD_FOUND : failed ? UPD_FAILED : UPD_LATEST;
    tp::Log::get().pc(!v.empty() ? "Update check: Slate " + v + " is available" : failed ? "Update check: couldn't reach itch.io or GitHub" : "Update check: up to date");
    PostMessageW(gHidden, WM_TP_UPDATE, manual ? 1 : 0, 0);
  }).detach();
}

struct AboutWindow : TpWindow {
  AboutWindow() { dipW = 560; dipH = 826; }
  void paint(Painter& p) override {
    titleBar(p, S(str::about_title), false);
    float x = 24, w = dipW - 48, y = 64;
    appTile(p, x, y, 56);
    p.text(L"Slate", 22, true, C_TEXT, RectF(x + 72, y, w - 72, 26));
    p.text(S(str::about_tagline), 14, false, C_TEXT2, RectF(x + 72, y + 26, w - 72, 18));
    p.text(W(tp::fmt(S8(str::about_version), {{"version", kVersion}})) + L" · made by Sam", 12, false, 0xFF8A8A93,
           RectF(x + 72, y + 44, w - 72, 16));
    y += 56 + 18;
    {
      std::wstring link = L"bigdamnhero6.itch.io/slate-tablet";
      float lw = p.measure(link, 13, false) + 4;
      RectF lr(x, y - 4, lw, 22);
      p.text(link, 13, false, hover == 2 ? 0xFF6AAEFF : C_ACCENT, RectF(x, y - 4, lw, 22));
      add(lr, 2);
      y += 26;
    }
    y += drawJustified(p, S(str::about_description), 14, 0xFFD4D4DB, x, y, w, 21.5f, 10, true) + 6;
    p.text(S(str::about_license), 13, false, C_TEXT2, RectF(x, y, w, 18));
    y += 18 + 14;
    // update check
    {
      float uw = p.measure(S(str::about_update_check), 13, true) + 32;
      int st = gUpdState;
      button(p, RectF(x, y, uw, 38), S(st == UPD_CHECKING ? str::about_update_checking : str::about_update_check), 3, false);
      std::string v;
      {
        std::lock_guard<std::mutex> l(gUpdMu);
        v = gUpdate;
      }
      float rx = x + uw + 12;
      if (st == UPD_FOUND && !v.empty()) {
        float dw = p.measure(S(str::about_update_download), 13, true) + 28;
        p.text(W(tp::fmt(S8(str::about_update_available), {{"version", v}})), 13, true, C_TEXT, RectF(rx, y, w - uw - 12 - dw - 10, 38));
        button(p, RectF(x + w - dw, y, dw, 38), S(str::about_update_download), 6, true);
      } else if (st == UPD_LATEST || st == UPD_FAILED) {
        p.text(S(st == UPD_LATEST ? str::about_update_latest : str::about_update_failed), 13, false, C_TEXT2, RectF(rx, y, w - uw - 12, 38));
      }
      y += 38 + 8;
      bool autoOn;
      {
        std::lock_guard<std::mutex> l(gSetMu);
        autoOn = gSet.updateCheck;
      }
      p.text(S(str::about_update_startup), 14, false, C_TEXT, RectF(x, y, w - 60, 40));
      toggle(p, x + w - 44, y + 20, autoOn, 4);
      y += 40;
      float wh = p.textHeight(S(str::about_update_where), 12, false, w);
      p.text(S(str::about_update_where), 12, false, 0xFF8A8A93, RectF(x, y, w, wh + 2), 0, true, false);
      y += wh + 14;
      // Support Slate
      float sw = p.measure(S(str::about_support), 13, true) + 32;
      button(p, RectF(x, y, sw, 38), S(str::about_support), 5, false);
      float nh = p.textHeight(S(str::about_support_note), 12.5f, false, w - sw - 14);
      p.text(S(str::about_support_note), 12.5f, false, C_TEXT2, RectF(x + sw + 14, y + max(0.f, (38 - nh) / 2), w - sw - 14, nh + 2), 0, true, false);
    }
    y += 38 + 16;
    p.fill(RectF(x, y, w, 1), 0xFF1F1F24);
    y += 16;
    p.text(S(str::about_credits), 11, true, C_TEXT3, RectF(x, y, w, 16));
    y += 24;
    for (str::Id id : {str::about_credit_fonts, str::about_credit_icons, str::about_credit_adb, str::about_credit_appicons}) {
      float h = p.textHeight(S(id), 13, false, w);
      p.text(S(id), 13, false, C_TEXT2, RectF(x, y, w, h + 2), 0, true, false);
      y += h + 4;
    }
    float bw = p.measure(S(str::about_licenses), 13, true) + 32;
    float need = y + 16 + 40 + 24;
    if (std::fabs(need - dipH) > 1) {
      wantH = need;
      PostMessageW(hwnd, WM_APP + 50, 0, 0);
    }
    button(p, RectF(x, dipH - 64, bw, 40), S(str::about_licenses), 1, false);
  }
  float wantH = 0;
  bool msg(UINT m, WPARAM, LPARAM, LRESULT& res) override {
    if (m != WM_APP + 50 || wantH <= 0) return false;
    resize(dipW, wantH);
    wantH = 0;
    res = 0;
    return true;
  }
  void click(int id) override {
    if (id == 1) {
      std::wstring f = gExeDir + L"\\THIRD-PARTY-NOTICES.txt";
      if (GetFileAttributesW(f.c_str()) == INVALID_FILE_ATTRIBUTES) f = gExeDir;
      ShellExecuteW(hwnd, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == 2 || id == 5 || id == 6) {
      ShellExecuteW(hwnd, L"open", W(tp::kItchPage).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == 3) {
      checkUpdates(true);
    } else if (id == 4) {
      std::lock_guard<std::mutex> l(gSetMu);
      gSet.updateCheck = !gSet.updateCheck;
      gSet.save();
    }
    redraw();
  }
};
static AboutWindow* gAbout;

// iPad (beta): the iPad opens a page served by this app, at this PC's address.
struct WebWindow : TpWindow {
  WebWindow() { dipW = 480; dipH = 430; }
  void paint(Painter& p) override {
    titleBar(p, S(str::web_title), false);
    float x = 24, w = dipW - 48, y = 64;
    bool wifi;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      wifi = gSet.wifi;
    }
    auto ips = localAddresses();
    auto para = [&](const std::wstring& t, float px, bool medium, ARGB c) {
      float h = p.textHeight(t, px, medium, w);
      p.text(t, px, medium, c, RectF(x, y, w, h + 2), 0, true, false);
      y += h + 12;
    };
    para(L"1.  " + S(str::web_step1), 14, false, C_TEXT);
    if (!wifi || ips.empty()) {
      para(S(!wifi ? str::web_wifioff : str::web_noaddress), 14, true, 0xFFF2765C);
    } else {
      para(L"2.  " + S(str::web_step2), 14, false, C_TEXT);
      url = L"http://" + W(ips[0]) + L":" + std::to_wstring(tp::kTcpPort) + L"/";
      RectF box(x, y, w, 64);
      p.fill(box, hover == 1 ? 0xFF1C1C21 : 0xFF17171B, 8);
      p.stroke(box, 0xFF2A2A31, 8);
      p.text(url, 24, true, C_TEXT, box, 1);
      add(box, 1);  // click: copy the address
      y += 64 + 16;
      para(L"3.  " + S(str::web_step3), 14, false, C_TEXT);
    }
    y += 4;
    para(S(str::web_note), 12.5f, false, 0xFF8A8A93);
  }
  std::wstring url;
  void click(int id) override {
    if (id != 1 || url.empty() || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (url.size() + 1) * sizeof(wchar_t));
    if (g) {
      memcpy(GlobalLock(g), url.c_str(), (url.size() + 1) * sizeof(wchar_t));
      GlobalUnlock(g);
      SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
  }
};
static WebWindow* gWeb;
static void openWeb() {
  if (!gWeb) {
    gWeb = new WebWindow();
    createTpWindow(gWeb, S(str::web_title).c_str(), false);
  }
  gWeb->show();
  gWeb->redraw();
}

static void openAbout() {
  if (!gAbout) {
    gAbout = new AboutWindow();
    createTpWindow(gAbout, S(str::about_title).c_str(), false);
  }
  gAbout->show();
}

// ================================================================ this PC's address

static std::vector<std::string> localAddresses() {
  std::vector<std::string> out;
  ULONG sz = 16 * 1024;
  std::vector<BYTE> buf(sz);
  if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                           (IP_ADAPTER_ADDRESSES*)buf.data(), &sz) == ERROR_BUFFER_OVERFLOW) {
    buf.resize(sz);
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                             (IP_ADAPTER_ADDRESSES*)buf.data(), &sz) != NO_ERROR)
      return out;
  }
  for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    // Skip virtual adapters (VMs, VPN tunnels) unless it's the Windows hotspot.
    std::wstring desc = a->Description ? a->Description : L"";
    for (auto& c : desc) c = towlower(c);
    bool hotspot = desc.find(L"wi-fi direct") != std::wstring::npos;
    if (!hotspot && (desc.find(L"virtual") != std::wstring::npos || desc.find(L"hyper-v") != std::wstring::npos ||
                     desc.find(L"vpn") != std::wstring::npos || desc.find(L"tap-") != std::wstring::npos))
      continue;
    for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
      auto* sin = (sockaddr_in*)u->Address.lpSockaddr;
      char ip[32];
      inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip);
      if (strncmp(ip, "169.254.", 8) == 0) continue;
      out.push_back(ip);
    }
  }
  return out;
}

// ================================================================ crash recorder
// If the app ever crashes, write why to the log (and a small crash report next to it) before Windows closes it.

static std::wstring gCrashDump;
static LONG WINAPI onCrash(EXCEPTION_POINTERS* ep) {
  static volatile LONG once = 0;
  if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
  char line[256];
  DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
  void* addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr;
  HMODULE mod = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)addr, &mod);
  wchar_t mname[MAX_PATH] = L"?";
  if (mod) {
    GetModuleFileNameW(mod, mname, MAX_PATH);
    wchar_t* slash = wcsrchr(mname, L'\\');
    if (slash) memmove(mname, slash + 1, (wcslen(slash + 1) + 1) * sizeof(wchar_t));
  }
  char mn[MAX_PATH];
  WideCharToMultiByte(CP_UTF8, 0, mname, -1, mn, sizeof mn, nullptr, nullptr);
  snprintf(line, sizeof line, "Crashed: error 0x%08lX in %s+0x%llX (Slate %s). A crash report was saved as crash.dmp.",
           (unsigned long)code, mn, (unsigned long long)((uintptr_t)addr - (uintptr_t)mod), kVersion);
  tp::Log::get().crash(line);
  HANDLE f = CreateFileW(gCrashDump.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f != INVALID_HANDLE_VALUE) {
    MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), ep, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, MiniDumpNormal, ep ? &mei : nullptr, nullptr, nullptr);
    CloseHandle(f);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

static void installCrashRecorder() {
  gCrashDump = gDataDir + L"\\crash.dmp";
  SetUnhandledExceptionFilter(onCrash);
  std::set_terminate([] {
    tp::Log::get().crash("Crashed: unexpected program error (std::terminate)");
    onCrash(nullptr);
    abort();
  });
}

static void redrawAll() {
  for (TpWindow* w : std::initializer_list<TpWindow*>{(TpWindow*)gMain, (TpWindow*)gPenSet, (TpWindow*)gLogWin, (TpWindow*)gAbout,
                                                      (TpWindow*)gPaired, (TpWindow*)gPair, (TpWindow*)gWeb})
    if (w) w->redraw();
}

static void openPaired() {
  if (!gPaired) {
    gPaired = new PairedWindow();
    createTpWindow(gPaired, S(str::paired_title).c_str(), false);
  }
  float h = max(200.f, 56 + 66.f * min<size_t>(6, gServer->paired().size()) + 16);
  gPaired->resize(gPaired->dipW, h);
  gPaired->centerOnScreen();
  gPaired->show();
}

// ================================================================ tray

static std::wstring trayTip() {
  tp::Status st = gServer ? gServer->status() : tp::Status();
  std::string t;
  if (st.connected) t = tp::fmt(S8(str::tray_tip_connected), {{"net", netName(st.usb)}});
  else if (st.reconnecting) t = S8(str::tray_tip_reconnecting);
  else t = S8(str::tray_tip_waiting);
  return W(t);
}

static void updateTray() {
  std::wstring tip = trayTip();
  wcsncpy(gNid.szTip, tip.c_str(), 127);
  gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  Shell_NotifyIconW(NIM_MODIFY, &gNid);
}

static void addTray(HWND h) {
  gNid = {};
  gNid.cbSize = sizeof gNid;
  gNid.hWnd = h;
  gNid.uID = 1;
  gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  gNid.uCallbackMessage = WM_TP_TRAY;
  gNid.hIcon = gTrayIcon;
  wcsncpy(gNid.szTip, trayTip().c_str(), 127);
  Shell_NotifyIconW(NIM_ADD, &gNid);
  gNid.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &gNid);
}

static void showBalloon(const std::wstring& title, const std::wstring& text) {
  NOTIFYICONDATAW n = gNid;
  n.uFlags = NIF_INFO;
  wcsncpy(n.szInfoTitle, title.c_str(), 63);
  wcsncpy(n.szInfo, text.c_str(), 255);
  n.dwInfoFlags = NIIF_INFO;
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

static void trayMenu(HWND h) {
  HMENU m = CreatePopupMenu();
  HMENU sub = CreatePopupMenu();
  auto mons = listMonitors();
  std::wstring sel;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    sel = gSet.monitor;
  }
  Monitor cur = pickMonitor(sel);
  for (size_t i = 0; i < mons.size(); i++) {
    auto& mo = mons[i];
    std::string t = S8(mo.primary ? str::tray_menu_monitor_item_main : str::tray_menu_monitor_item);
    t = tp::fmt(t, {{"n", std::to_string(mo.number)}, {"w", std::to_string(mo.rc.right - mo.rc.left)}, {"h", std::to_string(mo.rc.bottom - mo.rc.top)}});
    AppendMenuW(sub, MF_STRING | (mo.device == cur.device && !penTarget().custom ? MF_CHECKED : 0), 200 + i, W(t).c_str());
  }
  AppendMenuW(m, MF_STRING, 1, S(str::tray_menu_open).c_str());
  AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, S(str::tray_menu_monitor).c_str());
  if (penTarget().hasCustom) AppendMenuW(m, MF_STRING | (gAreaFull ? 0 : MF_CHECKED), 6, S(str::area_custom).c_str());
  AppendMenuW(m, MF_STRING, 2, S(str::tray_menu_pensettings).c_str());
  AppendMenuW(m, MF_STRING, 5, S(str::web_btn).c_str());
  AppendMenuW(m, MF_STRING, 7, S(str::win_btn_help).c_str());
  AppendMenuW(m, MF_STRING | (getStartup() ? MF_CHECKED : 0), 3, S(str::tray_menu_startup).c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, 4, S(str::tray_menu_quit).c_str());
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(h);
  int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
  DestroyMenu(m);
  if (r == 1) gMain->show();
  else if (r == 2) openPenSettings();
  else if (r == 3) setStartup(!getStartup());
  else if (r == 4) quitApp();
  else if (r == 5) openWeb();
  else if (r == 7) openHelp();
  else if (r == 6) switchArea();
  else if (r >= 200 && r < 200 + (int)mons.size()) {
    {
      std::lock_guard<std::mutex> l(gSetMu);
      gSet.monitor = mons[r - 200].device;
      gSet.customArea = false;
      gSet.save();
    }
    gAreaFull = false;
    applyMonitor();
  }
  gMain->redraw();
}

// ================================================================ platform bridge


struct WinPlatform : tp::Platform {
  void onPen(const tp::PenState& p) override {
    tp::PenState out = gMapper.map(p);
    if (p.contact) {
      gLastRaw = p.pressure;
      gLastOut = out.pressure;
    }
    gInj.pen(out);
  }
  void onButton(int index) override {
    tp::Slot s;
    {
      std::lock_guard<std::mutex> l(gProfMu);
      int a = gActive;
      if (a >= (int)gProfiles.list.size()) a = 0;
      if (index < 0 || index >= 5) return;
      s = gProfiles.list[a].slots[index];
    }
    if (s.vk == tp::kVkSwitchArea) switchArea();
    else if (s.vk) gInj.key(s.mods, s.vk);
  }
  void onTouch(const tp::TouchPoint* pts, int n) override { gInj.touch(pts, n); }
  void onKey(int mods, int vk) override { gInj.key(mods, vk); }
  void onStateChanged() override { PostMessageW(gHidden, WM_TP_STATE, 0, 0); }
  void onPairingRequest(const std::string& d, const std::string& c) override {
    {
      std::lock_guard<std::mutex> l(gEvMu);
      gPairDevice = d;
      gPairCode = c;
    }
    PostMessageW(gHidden, WM_TP_PAIR, 0, 0);
  }
  void onPairingClosed() override { PostMessageW(gHidden, WM_TP_PAIRCLOSE, 0, 0); }
  void onLowBattery(int pct, const std::string& d) override {
    {
      std::lock_guard<std::mutex> l(gEvMu);
      gLowPct = pct;
      gLowDevice = d;
    }
    PostMessageW(gHidden, WM_TP_LOWBATT, 0, 0);
  }
  void savePaired(const std::vector<tp::PairedTablet>& list) override {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.paired = list;
    gSet.save();
  }
  std::string today() override {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[16];
    snprintf(b, sizeof b, "%04d-%02d-%02d", t.wYear, t.wMonth, t.wDay);
    return b;
  }
};
static WinPlatform gPlatform;

static void quitApp() {
  // Disappear at once; the rest finishes in the background in a fraction of a second.
  Shell_NotifyIconW(NIM_DELETE, &gNid);
  for (TpWindow* w : std::initializer_list<TpWindow*>{(TpWindow*)gMain, (TpWindow*)gPenSet, (TpWindow*)gLogWin, (TpWindow*)gAbout,
                                                      (TpWindow*)gPaired, (TpWindow*)gPair, (TpWindow*)gWeb})
    if (w && w->hwnd) ShowWindow(w->hwnd, SW_HIDE);
  tp::Log::get().pc("Quit");
  gMapper.release();
  if (gServer) gServer->stop();
  gAdb.stop();
  PostQuitMessage(0);
}

static LRESULT CALLBACK hiddenProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == gTaskbarCreated && gTaskbarCreated) {
    addTray(h);
    return 0;
  }
  switch (m) {
    case WM_TP_STATE:
      updateTray();
      if (gMain) gMain->redraw();
      if (gPenSet && IsWindowVisible(gPenSet->hwnd)) gPenSet->redraw();
      return 0;
    case WM_TP_PAIR: {
      std::lock_guard<std::mutex> l(gEvMu);
      if (!gPair) {
        gPair = new PairWindow();
        createTpWindow(gPair, L"", true);
      }
      gPair->device = W(gPairDevice);
      gPair->code = W(gPairCode);
      gPair->centerOnScreen();
      gPair->show();
      FLASHWINFO fi{sizeof fi, gPair->hwnd, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0};
      FlashWindowEx(&fi);
      return 0;
    }
    case WM_TP_PAIRCLOSE:
      if (gPair) ShowWindow(gPair->hwnd, SW_HIDE);
      if (gPaired) gPaired->redraw();
      return 0;
    case WM_TP_LOWBATT: {
      std::lock_guard<std::mutex> l(gEvMu);
      showBalloon(W(tp::fmt(S8(str::notif_battery_title), {{"n", std::to_string(gLowPct)}})),
                  W(tp::fmt(S8(str::notif_battery_body), {{"device", gLowDevice}})));
      return 0;
    }
    case WM_TP_TRAY:
      switch (LOWORD(lp)) {
        case WM_LBUTTONUP:
        case NIN_SELECT:
        case NIN_KEYSELECT:
          gMain->show();
          break;
        case WM_CONTEXTMENU:
        case WM_RBUTTONUP:
          trayMenu(h);
          break;
      }
      return 0;
    case WM_TP_SHOW:
      gMain->show();
      return 0;
    case WM_DISPLAYCHANGE:
      applyMonitor();
      if (gMain) gMain->redraw();
      return 0;
    case WM_TIMER:
      if (wp == 7) followForeground();
      return 0;
    case WM_SETTINGCHANGE:
      // Windows light/dark (app mode or taskbar) changed.
      if (lp && lstrcmpiW((LPCWSTR)lp, L"ImmersiveColorSet") == 0) applyTheme();
      break;
    case WM_TP_LOG:
      if (gLogWin && IsWindowVisible(gLogWin->hwnd)) gLogWin->redraw();
      return 0;
    case WM_TP_UPDATE: {
      std::string v;
      {
        std::lock_guard<std::mutex> l(gUpdMu);
        v = gUpdate;
      }
      if (!v.empty() && wp == 0 && v != gUpdNotified) {
        gUpdNotified = v;
        showBalloon(W(tp::fmt(S8(str::update_notify_title), {{"version", v}})), S(str::update_notify_body));
      }
      redrawAll();
      return 0;
    }
    case WM_TP_AREANONE:
      showBalloon(S(str::area_switch), S(str::area_switch_none));
      return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}

// ================================================================ light / dark

static bool themeRegLight(const wchar_t* value, bool def) {
  DWORD v = 0, sz = sizeof v;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", value, RRF_RT_REG_DWORD,
                   nullptr, &v, &sz) == ERROR_SUCCESS)
    return v != 0;
  return def;
}

// Appearance: "system" follows Windows' app mode; the tray icon always follows the taskbar.
static void computeTheme() {
  std::string a;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    a = gSet.appearance;
  }
  gLight = a == "light" || (a != "dark" && themeRegLight(L"AppsUseLightTheme", false));
  gTrayIcon = themeRegLight(L"SystemUsesLightTheme", false) && gTrayIconLight ? gTrayIconLight : gTrayIconDark;
}

static void applyTheme() {
  computeTheme();
  for (TpWindow* w : std::initializer_list<TpWindow*>{(TpWindow*)gMain, (TpWindow*)gPenSet, (TpWindow*)gLogWin, (TpWindow*)gAbout,
                                                      (TpWindow*)gPaired, (TpWindow*)gPair, (TpWindow*)gWeb}) {
    if (!w || !w->hwnd) continue;
    BOOL dark = !gLight;
    DwmSetWindowAttribute(w->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    if (w->hwnd) InvalidateRect(w->hwnd, nullptr, FALSE);
    EnumChildWindows(w->hwnd, [](HWND c, LPARAM) -> BOOL { InvalidateRect(c, nullptr, TRUE); return TRUE; }, 0);
  }
  if (gNid.hWnd) {
    gNid.hIcon = gTrayIcon;
    gNid.uFlags = NIF_ICON;
    Shell_NotifyIconW(NIM_MODIFY, &gNid);
    gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  }
}

// ================================================================ entry

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmd, int) {
  gInst = inst;
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Slate.SingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND other = FindWindowW(L"SlateHidden", nullptr);
    if (other) PostMessageW(other, WM_TP_SHOW, 0, 0);
    return 0;
  }
  typedef BOOL(WINAPI * SetCtx)(HANDLE);
  SetCtx setCtx = (SetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
  if (setCtx) setCtx((HANDLE)-4 /* PER_MONITOR_AWARE_V2 */);

  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  gExeDir = exe;
  gExeDir = gExeDir.substr(0, gExeDir.find_last_of(L'\\'));

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  {
    gDataDir = dataDir();  // %APPDATA%\\Slate, or the Data folder of a portable copy
  }
  tp::Log::get().setFile(U8(gDataDir + L"\\log.txt"), std::string("Slate ") + kVersion);
  installCrashRecorder();
  tp::Log::get().pc(std::string("Slate ") + kVersion + " started");
  {
    std::lock_guard<std::mutex> l(gProfMu);
    gProfiles.load(profilesPath());
  }
  gMapper.sendKey = [](int mods, int vk, bool down) { gInj.keyEdge(mods, vk, down); };

  GdiplusStartupInput gsi;
  ULONG_PTR gtoken;
  GdiplusStartup(&gtoken, &gsi, nullptr);
  loadFonts();

  gSet.load();
  bool firstRun = !gSet.initialized;
  if (firstRun) {
    setStartup(true);
    gSet.save();
  }
  applyLanguage();

  gAppIconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 48, 48, 0);
  gAppIconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 16, 16, 0);
  gTrayIconDark = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
  gTrayIconLight = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY_LIGHT), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
  if (getStartup()) setStartup(true);  // refresh the start-with-Windows entry (path and name)
  computeTheme();

  WNDCLASSEXW hc{sizeof hc};
  hc.lpfnWndProc = hiddenProc;
  hc.hInstance = inst;
  hc.lpszClassName = L"SlateHidden";
  RegisterClassExW(&hc);
  gHidden = CreateWindowExW(0, L"SlateHidden", L"", 0, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
  gTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

  bool penOk = gInj.init();

  gServer = new tp::Server(&gPlatform);
  gServer->setPaired(gSet.paired);
  gServer->setWifiAllowed(gSet.wifi);
  gServer->setUsbAllowed(gSet.usb);
  applyMonitor();
  useProfile(0);
  tp::Log::get().onChange = [] { if (gHidden) PostMessageW(gHidden, WM_TP_LOG, 0, 0); };
  SetTimer(gHidden, 7, 250, nullptr);

  gMain = new MainWindow();
  createTpWindow(gMain, L"Slate", false);
  addTray(gHidden);
  {
    bool check;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      check = gSet.updateCheck;
    }
    if (check) checkUpdates(false);
  }

  wchar_t host[256];
  DWORD hl = 256;
  if (!GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &hl)) wcscpy(host, L"PC");
  gServer->start(U8(host), "windows");

  gAdb.setEnabled(gSet.usb);
  gAdb.start(U8(gExeDir + L"\\adb\\adb.exe"));
  if (gAdb.missing()) gServer->setError("err.adbmissing");

  if (!penOk) MessageBoxW(nullptr, S(str::err_oldwindows).c_str(), L"Slate", MB_ICONWARNING);

  bool trayOnly = cmd && wcsstr(cmd, L"--tray");
  if (!trayOnly) gMain->show();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  // Free every drawing object before shutting down GDI+ (freeing them afterwards crashed on exit).
  if (gPenSet) gPenSet->layer.reset();
  gIconCache.clear();
  gFontCache.clear();
  delete gFonts;
  gFonts = nullptr;
  GdiplusShutdown(gtoken);
  ReleaseMutex(mutex);
  return 0;
}
