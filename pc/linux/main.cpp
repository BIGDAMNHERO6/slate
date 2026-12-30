// Slate — Linux PC app (beta). GTK 3 window + tray icon; pen, touch and keys through uinput.
#include <gtk/gtk.h>
#include <libayatana-appindicator/app-indicator.h>
#include <ifaddrs.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <signal.h>

#include <atomic>
#include <functional>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "../common/adb.h"
#include "../common/core.h"
#include "../common/profiles.h"
#include "../common/strings_gen.h"
#include "uinput.h"
#include "x11.h"

static const char* kVersion = "1.2.0";

// ================================================================ text

static int gLang = 0;
static std::string S(str::Id id) { return str::kTable[gLang][id]; }
static int systemLang() {
  const char* l = getenv("LC_ALL");
  if (!l || !*l) l = getenv("LC_MESSAGES");
  if (!l || !*l) l = getenv("LANG");
  std::string s = l ? l : "en";
  for (auto& c : s) if (c == '_') c = '-';
  if (s.compare(0, 5, "pt-BR") == 0) return 2;
  if (s.compare(0, 2, "zh") == 0) return 5;
  for (int i = 0; i < str::kLocaleCount; i++)
    if (s.compare(0, 2, std::string(str::kLocales[i]).substr(0, 2)) == 0) return i;
  return 0;
}

// ================================================================ settings

static std::string configDir() {
  const char* x = getenv("XDG_CONFIG_HOME");
  std::string base = x && *x ? x : std::string(getenv("HOME") ? getenv("HOME") : ".") + "/.config";
  return base + "/slate";
}

static void mkdirs(const std::string& path) {
  for (size_t i = 1; i <= path.size(); i++)
    if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0700);
}

struct Settings {
  int monitor = 0;
  bool wifi = true, usb = true;
  std::string lang;
  std::string appearance = "system";
  bool customArea = false;  // pen maps to `area` instead of the whole monitor
  tp::Area area;            // desktop pixels
  bool updateCheck = true;
  std::vector<tp::PairedTablet> paired;
  void load() {
    std::ifstream f(configDir() + "/settings.ini");
    std::string line;
    while (std::getline(f, line)) {
      size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      std::string k = line.substr(0, eq), v = line.substr(eq + 1);
      if (k == "monitor") monitor = atoi(v.c_str());
      else if (k == "wifi") wifi = v == "1";
      else if (k == "usb") usb = v == "1";
      else if (k == "lang") lang = v;
      else if (k == "appearance") appearance = v;
      else if (k == "customarea") customArea = v == "1";
      else if (k == "area") sscanf(v.c_str(), "%d %d %d %d", &area.l, &area.t, &area.r, &area.b);
      else if (k == "updatecheck") updateCheck = v == "1";
      else if (k == "paired") {
        std::stringstream ss(v);
        tp::PairedTablet t;
        std::getline(ss, t.id, '\t');
        std::getline(ss, t.name, '\t');
        std::getline(ss, t.token, '\t');
        std::getline(ss, t.date, '\t');
        if (!t.id.empty()) paired.push_back(t);
      }
    }
  }
  void save() {
    mkdirs(configDir());
    std::ofstream f(configDir() + "/settings.ini", std::ios::trunc);
    f << "monitor=" << monitor << "\nwifi=" << (wifi ? 1 : 0) << "\nusb=" << (usb ? 1 : 0) << "\nlang=" << lang << "\nappearance=" << appearance << "\n";
    f << "customarea=" << (customArea ? 1 : 0) << "\narea=" << area.l << " " << area.t << " " << area.r << " " << area.b
      << "\nupdatecheck=" << (updateCheck ? 1 : 0) << "\n";
    for (auto& t : paired) f << "paired=" << t.id << '\t' << t.name << '\t' << t.token << '\t' << t.date << "\n";
    chmod((configDir() + "/settings.ini").c_str(), 0600);
  }
};

static std::string exePath() {
  char b[PATH_MAX];
  ssize_t n = readlink("/proc/self/exe", b, sizeof b - 1);
  if (n <= 0) return "slate";
  b[n] = 0;
  return b;
}
static std::string exeDir() {
  std::string p = exePath();
  return p.substr(0, p.find_last_of('/'));
}
static std::string autostartFile() {
  const char* x = getenv("XDG_CONFIG_HOME");
  std::string base = x && *x ? x : std::string(getenv("HOME") ? getenv("HOME") : ".") + "/.config";
  return base + "/autostart/slate.desktop";
}
static bool getStartup() { return access(autostartFile().c_str(), F_OK) == 0; }
static void setStartup(bool on) {
  if (!on) {
    unlink(autostartFile().c_str());
    return;
  }
  std::string dir = autostartFile().substr(0, autostartFile().find_last_of('/'));
  mkdirs(dir);
  std::ofstream f(autostartFile(), std::ios::trunc);
  f << "[Desktop Entry]\nType=Application\nName=Slate\nExec=\"" << exePath() << "\" --tray\nIcon="
    << exeDir() << "/slate.png\nX-GNOME-Autostart-enabled=true\n";
}

// ================================================================ state

static Settings gSet;
static std::mutex gSetMu;
static tp::Server* gServer;
static tp::Uinput gIn;
static bool gUinputOk = false;
static tp::Adb gAdb;
static tp::ProfileStore gProfiles;
static std::mutex gProfMu;
static tp::PenMapper gMapper;
static GtkApplication* gApp;
static GtkWidget* gWin;
static bool gLightNow = false;  // light mode is on
static GtkWidget *gStatusTitle, *gStatusDetail, *gStatusBox, *gAddress, *gMonitorCombo, *gMonitorLine;
static GtkWidget* gLogView;
static AppIndicator* gIndicator;
static std::string gPairDevice, gPairCode;
static GtkWidget* gPairDialog;

struct Mon {
  tp::Rect r;
  bool primary;
  std::string model;
};
static std::vector<Mon> monitors() {
  std::vector<Mon> out;
  GdkDisplay* d = gdk_display_get_default();
  int n = d ? gdk_display_get_n_monitors(d) : 0;
  for (int i = 0; i < n; i++) {
    GdkMonitor* m = gdk_display_get_monitor(d, i);
    GdkRectangle g;
    gdk_monitor_get_geometry(m, &g);
    int sc = gdk_monitor_get_scale_factor(m);
    Mon mo;
    mo.r = {g.x * sc, g.y * sc, g.width * sc, g.height * sc};
    mo.primary = gdk_monitor_is_primary(m);
    const char* model = gdk_monitor_get_model(m);
    mo.model = model ? model : "";
    out.push_back(mo);
  }
  if (out.empty()) out.push_back({{0, 0, 1920, 1080}, true, ""});
  return out;
}

static std::atomic<bool> gAreaFull{false};  // "Switch area" picked the whole monitor for now

static tp::Rect desktopRect(const std::vector<Mon>& ms) {
  tp::Rect desk = ms[0].r;
  int x1 = desk.x + desk.w, y1 = desk.y + desk.h;
  for (auto& m : ms) {
    desk.x = std::min(desk.x, m.r.x);
    desk.y = std::min(desk.y, m.r.y);
    x1 = std::max(x1, m.r.x + m.r.w);
    y1 = std::max(y1, m.r.y + m.r.h);
  }
  desk.w = x1 - desk.x;
  desk.h = y1 - desk.y;
  return desk;
}

// The custom area in use, clamped to the desktop (w = 0 if none applies).
static tp::Rect customRect(bool ignoreSwitch) {
  auto ms = monitors();
  tp::Rect d = desktopRect(ms);
  std::lock_guard<std::mutex> l(gSetMu);
  if (!gSet.customArea || !gSet.area.valid() || (!ignoreSwitch && gAreaFull)) return {0, 0, 0, 0};
  int x0 = std::max(gSet.area.l, d.x), y0 = std::max(gSet.area.t, d.y);
  int x1 = std::min(gSet.area.r, d.x + d.w), y1 = std::min(gSet.area.b, d.y + d.h);
  if (x1 - x0 < 64 || y1 - y0 < 64) return {0, 0, 0, 0};
  return {x0, y0, x1 - x0, y1 - y0};
}

static void applyMonitor() {
  auto ms = monitors();
  int sel;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    sel = gSet.monitor;
  }
  if (sel < 0 || sel >= (int)ms.size()) sel = 0;
  tp::Rect desk = desktopRect(ms), c = customRect(false);
  if (c.w > 0) {
    gIn.setArea(desk, c);
    if (gServer) gServer->setMonitor(c.w, c.h, 0);  // 0 = custom area
  } else {
    gIn.setArea(desk, ms[sel].r);
    if (gServer) gServer->setMonitor(ms[sel].r.w, ms[sel].r.h, sel + 1);
  }
}

static std::vector<std::string> localAddresses() {
  std::vector<std::string> out;
  ifaddrs* ifa = nullptr;
  if (getifaddrs(&ifa) != 0) return out;
  for (ifaddrs* a = ifa; a; a = a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
    if ((a->ifa_flags & IFF_LOOPBACK) || !(a->ifa_flags & IFF_UP)) continue;
    std::string name = a->ifa_name;
    if (name.compare(0, 6, "docker") == 0 || name.compare(0, 3, "br-") == 0 || name.compare(0, 4, "veth") == 0 || name.compare(0, 5, "virbr") == 0)
      continue;
    char ip[32];
    inet_ntop(AF_INET, &((sockaddr_in*)a->ifa_addr)->sin_addr, ip, sizeof ip);
    out.push_back(ip);
  }
  freeifaddrs(ifa);
  return out;
}

// ================================================================ pen area picker
// A layer over the whole desktop: drag a box (or click a window) to choose where the pen maps.
// On X11 it shows a dimmed picture of the screen with the chosen box bright.
static void refreshMonitorLine();

struct AreaPicker {
  GtkWidget* win = nullptr;
  GdkPixbuf* shot = nullptr;
  int sc = 1;                     // GDK scale: desktop pixels per window unit
  tp::Rect desk;                  // desktop, in window units
  GdkRectangle sel{0, 0, 0, 0};   // chosen box, window units
  GdkRectangle hov{0, 0, 0, 0};   // window under the mouse
  GdkRectangle panel{0, 0, 0, 0}, saveB{0, 0, 0, 0}, cancelB{0, 0, 0, 0};
  double ax = 0, ay = 0;
  bool dragging = false;
  int hoverBtn = 0;
  std::function<void(tp::Area)> done;
};
static AreaPicker gPick;

static bool boxOk(const GdkRectangle& r) { return r.width * gPick.sc >= 64 && r.height * gPick.sc >= 64; }

// Top-most normal window under a point (window units), as its client area (X11 only).
static GdkRectangle windowAt(double px, double py) {
  int r[4];
  int x = (int)((px + gPick.desk.x) * gPick.sc), y = (int)((py + gPick.desk.y) * gPick.sc);
  if (!x11WindowAt(gPick.win ? gtk_widget_get_window(gPick.win) : nullptr, x, y, r)) return GdkRectangle{0, 0, 0, 0};
  return GdkRectangle{r[0] / gPick.sc - gPick.desk.x, r[1] / gPick.sc - gPick.desk.y, r[2] / gPick.sc, r[3] / gPick.sc};
}

static void pickerClose(bool save) {
  if (!gPick.win) return;
  GdkSeat* seat = gdk_display_get_default_seat(gdk_display_get_default());
  gdk_seat_ungrab(seat);
  GtkWidget* w = gPick.win;
  gPick.win = nullptr;
  gtk_widget_destroy(w);
  if (gPick.shot) g_object_unref(gPick.shot), gPick.shot = nullptr;
  if (!save || !boxOk(gPick.sel)) refreshMonitorLine();  // undo the "Custom area" choice in the list
  if (save && boxOk(gPick.sel) && gPick.done) {
    const GdkRectangle& r = gPick.sel;
    int s = gPick.sc;
    gPick.done(tp::Area{(r.x + gPick.desk.x) * s, (r.y + gPick.desk.y) * s, (r.x + r.width + gPick.desk.x) * s, (r.y + r.height + gPick.desk.y) * s});
  }
}

static void pangoText(cairo_t* cr, const std::string& t, const char* font, double x, double y, int width, double r, double g, double b,
                      bool center = false, double boxH = 0) {
  PangoLayout* l = pango_cairo_create_layout(cr);
  PangoFontDescription* fd = pango_font_description_from_string(font);
  pango_layout_set_font_description(l, fd);
  pango_font_description_free(fd);
  pango_layout_set_text(l, t.c_str(), -1);
  pango_layout_set_width(l, width * PANGO_SCALE);
  pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
  if (center) pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
  int tw, th;
  pango_layout_get_pixel_size(l, &tw, &th);
  cairo_set_source_rgb(cr, r, g, b);
  cairo_move_to(cr, x, boxH > 0 ? y + (boxH - th) / 2 : y);
  pango_cairo_show_layout(cr, l);
  g_object_unref(l);
}

static gboolean pickerDraw(GtkWidget*, cairo_t* cr, gpointer) {
  AreaPicker& P = gPick;
  bool light = gLightNow;
  // the screen, dimmed
  if (P.shot) {
    gdk_cairo_set_source_pixbuf(cr, P.shot, 0, 0);
    cairo_paint(cr);
  } else {
    cairo_set_source_rgb(cr, 0.07, 0.07, 0.08);
    cairo_paint(cr);
    for (auto& m : monitors()) {
      cairo_rectangle(cr, m.r.x / P.sc - P.desk.x + 0.5, m.r.y / P.sc - P.desk.y + 0.5, m.r.w / P.sc - 1, m.r.h / P.sc - 1);
      cairo_set_source_rgb(cr, 0.2, 0.2, 0.23);
      cairo_set_line_width(cr, 1);
      cairo_stroke(cr);
    }
  }
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
  cairo_rectangle(cr, 0, 0, P.desk.w, P.desk.h);
  if (boxOk(P.sel) || P.dragging) cairo_rectangle(cr, P.sel.x, P.sel.y, P.sel.width, P.sel.height);
  cairo_set_source_rgba(cr, 0, 0, 0, P.shot ? 0.58 : 0.0);
  cairo_fill(cr);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
  const double ar = 0x4C / 255.0, ag = 0x9B / 255.0, ab = 1.0;
  if (!P.dragging && P.hov.width > 0 && (P.hov.x != P.sel.x || P.hov.y != P.sel.y || P.hov.width != P.sel.width)) {
    double dash[] = {6, 4};
    cairo_set_dash(cr, dash, 2, 0);
    cairo_set_source_rgba(cr, ar, ag, ab, 0.6);
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, P.hov.x + 1, P.hov.y + 1, P.hov.width - 2, P.hov.height - 2);
    cairo_stroke(cr);
    cairo_set_dash(cr, nullptr, 0, 0);
  }
  if (boxOk(P.sel) || P.dragging) {
    cairo_set_source_rgb(cr, ar, ag, ab);
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, P.sel.x, P.sel.y, P.sel.width, P.sel.height);
    cairo_stroke(cr);
    std::string t = std::to_string(P.sel.width * P.sc) + " × " + std::to_string(P.sel.height * P.sc);
    double lx = P.sel.x, ly = P.sel.y - 30;
    if (ly < 4) lx += 6, ly = P.sel.y + 6;
    cairo_rectangle(cr, lx, ly, 120, 24);
    cairo_fill(cr);
    pangoText(cr, t, "Sans Bold 9", lx, ly, 120, 0.04, 0.04, 0.05, true, 24);
  }
  // instructions
  const GdkRectangle& b = P.panel;
  cairo_rectangle(cr, b.x, b.y, b.width, b.height);
  if (light) cairo_set_source_rgb(cr, 1, 1, 1);
  else cairo_set_source_rgb(cr, 0x17 / 255.0, 0x17 / 255.0, 0x1C / 255.0);
  cairo_fill_preserve(cr);
  cairo_set_source_rgb(cr, light ? 0.82 : 0.17, light ? 0.82 : 0.17, light ? 0.85 : 0.2);
  cairo_set_line_width(cr, 1);
  cairo_stroke(cr);
  double tr = light ? 0.09 : 0.9, sr = light ? 0.33 : 0.64;
  pangoText(cr, S(str::area_pick_title), "Sans Bold 13", b.x + 24, b.y + 20, b.width - 48, tr, tr, tr + 0.01);
  pangoText(cr, S(str::area_pick_body), "Sans 10", b.x + 24, b.y + 54, b.width - 48, sr, sr, sr + 0.03);
  pangoText(cr, S(str::area_pick_keys), "Sans 9", b.x + 24, P.saveB.y, 220, 0.54, 0.54, 0.58, false, P.saveB.height);
  bool ok = boxOk(P.sel);
  cairo_rectangle(cr, P.cancelB.x, P.cancelB.y, P.cancelB.width, P.cancelB.height);
  double cb = light ? (P.hoverBtn == 2 ? 0.93 : 0.97) : (P.hoverBtn == 2 ? 0.14 : 0.11);
  cairo_set_source_rgb(cr, cb, cb, cb + 0.01);
  cairo_fill_preserve(cr);
  cairo_set_source_rgb(cr, light ? 0.76 : 0.2, light ? 0.76 : 0.2, light ? 0.79 : 0.23);
  cairo_stroke(cr);
  pangoText(cr, S(str::sc_btn_cancel), "Sans Bold 10", P.cancelB.x, P.cancelB.y, P.cancelB.width, tr, tr, tr, true, P.cancelB.height);
  cairo_rectangle(cr, P.saveB.x, P.saveB.y, P.saveB.width, P.saveB.height);
  if (!ok) cairo_set_source_rgb(cr, light ? 0.9 : 0.15, light ? 0.9 : 0.15, light ? 0.92 : 0.17);
  else if (P.hoverBtn == 1) cairo_set_source_rgb(cr, 0x6A / 255.0, 0xAE / 255.0, 1);
  else cairo_set_source_rgb(cr, ar, ag, ab);
  cairo_fill(cr);
  double st = ok ? 0.04 : 0.43;
  pangoText(cr, S(str::area_pick_save), "Sans Bold 10", P.saveB.x, P.saveB.y, P.saveB.width, st, st, st, true, P.saveB.height);
  return TRUE;
}

static void pickerLayout() {
  AreaPicker& P = gPick;
  // on the main monitor, at the top (bottom if the chosen box is there)
  GdkMonitor* pm = gdk_display_get_primary_monitor(gdk_display_get_default());
  if (!pm) pm = gdk_display_get_monitor(gdk_display_get_default(), 0);
  GdkRectangle wa;
  gdk_monitor_get_workarea(pm, &wa);
  int pw = 560, ph = 196;
  GdkRectangle p{wa.x - P.desk.x + (wa.width - pw) / 2, wa.y - P.desk.y + 28, pw, ph};
  GdkRectangle dummy;
  if (boxOk(P.sel) && gdk_rectangle_intersect(&p, &P.sel, &dummy)) p.y = wa.y - P.desk.y + wa.height - 28 - ph;
  P.panel = p;
  P.saveB = GdkRectangle{p.x + pw - 24 - 150, p.y + ph - 24 - 40, 150, 40};
  P.cancelB = GdkRectangle{P.saveB.x - 120, P.saveB.y, 110, 40};
}

static bool inRect(const GdkRectangle& r, double x, double y) { return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height; }

static gboolean pickerPress(GtkWidget* w, GdkEventButton* e, gpointer) {
  AreaPicker& P = gPick;
  if (e->button == 3) {
    pickerClose(false);
    return TRUE;
  }
  if (e->button != 1) return TRUE;
  if (inRect(P.panel, e->x, e->y)) {
    if (inRect(P.saveB, e->x, e->y) && boxOk(P.sel)) pickerClose(true);
    else if (inRect(P.cancelB, e->x, e->y)) pickerClose(false);
    return TRUE;
  }
  P.dragging = true;
  P.ax = e->x;
  P.ay = e->y;
  P.sel = GdkRectangle{(int)e->x, (int)e->y, 0, 0};
  gtk_widget_queue_draw(w);
  return TRUE;
}

static gboolean pickerMotion(GtkWidget* w, GdkEventMotion* e, gpointer) {
  AreaPicker& P = gPick;
  if (P.dragging) {
    int x0 = (int)std::max(0.0, std::min(P.ax, e->x));
    int y0 = (int)std::max(0.0, std::min(P.ay, e->y));
    int x1 = (int)std::min((double)P.desk.w, std::max(P.ax, e->x));
    int y1 = (int)std::min((double)P.desk.h, std::max(P.ay, e->y));
    P.sel = GdkRectangle{x0, y0, x1 - x0, y1 - y0};
  } else {
    P.hoverBtn = inRect(P.saveB, e->x, e->y) ? 1 : inRect(P.cancelB, e->x, e->y) ? 2 : 0;
    P.hov = inRect(P.panel, e->x, e->y) ? GdkRectangle{0, 0, 0, 0} : windowAt(e->x, e->y);
  }
  gtk_widget_queue_draw(w);
  return TRUE;
}

static gboolean pickerRelease(GtkWidget* w, GdkEventButton* e, gpointer) {
  AreaPicker& P = gPick;
  if (e->button != 1 || !P.dragging) return TRUE;
  P.dragging = false;
  if (std::abs(e->x - P.ax) < 6 && std::abs(e->y - P.ay) < 6) P.sel = windowAt(e->x, e->y);  // a click: that window
  if (!boxOk(P.sel)) P.sel = GdkRectangle{0, 0, 0, 0};
  pickerLayout();
  gtk_widget_queue_draw(w);
  return TRUE;
}

static gboolean pickerKey(GtkWidget*, GdkEventKey* e, gpointer) {
  if (e->keyval == GDK_KEY_Escape) pickerClose(false);
  else if ((e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) && boxOk(gPick.sel)) pickerClose(true);
  return TRUE;
}

static void pickArea(const tp::Area& start, std::function<void(tp::Area)> done) {
  if (gPick.win) return;
  AreaPicker& P = gPick;
  P.done = done;
  auto ms = monitors();
  GdkMonitor* m0 = gdk_display_get_monitor(gdk_display_get_default(), 0);
  P.sc = m0 ? std::max(1, gdk_monitor_get_scale_factor(m0)) : 1;
  tp::Rect d = desktopRect(ms);
  P.desk = {d.x / P.sc, d.y / P.sc, d.w / P.sc, d.h / P.sc};
  P.sel = start.valid() ? GdkRectangle{start.l / P.sc - P.desk.x, start.t / P.sc - P.desk.y, start.w() / P.sc, start.h() / P.sc}
                        : GdkRectangle{0, 0, 0, 0};
  P.hov = GdkRectangle{0, 0, 0, 0};
  P.dragging = false;
  // a picture of the screen (X11); on Wayland there isn't one, so the layer is plain
  P.shot = gdk_pixbuf_get_from_window(gdk_get_default_root_window(), P.desk.x, P.desk.y, P.desk.w, P.desk.h);
  P.win = gtk_window_new(GTK_WINDOW_POPUP);
  gtk_window_move(GTK_WINDOW(P.win), P.desk.x, P.desk.y);
  gtk_window_resize(GTK_WINDOW(P.win), P.desk.w, P.desk.h);
  gtk_widget_set_app_paintable(P.win, TRUE);
  gtk_widget_add_events(P.win, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_KEY_PRESS_MASK);
  g_signal_connect(P.win, "draw", G_CALLBACK(pickerDraw), nullptr);
  g_signal_connect(P.win, "button-press-event", G_CALLBACK(pickerPress), nullptr);
  g_signal_connect(P.win, "motion-notify-event", G_CALLBACK(pickerMotion), nullptr);
  g_signal_connect(P.win, "button-release-event", G_CALLBACK(pickerRelease), nullptr);
  g_signal_connect(P.win, "key-press-event", G_CALLBACK(pickerKey), nullptr);
  pickerLayout();
  gtk_widget_show_all(P.win);
  GdkWindow* gw = gtk_widget_get_window(P.win);
  GdkCursor* cross = gdk_cursor_new_from_name(gdk_display_get_default(), "crosshair");
  gdk_window_set_cursor(gw, cross);
  gdk_seat_grab(gdk_display_get_default_seat(gdk_display_get_default()), gw, GDK_SEAT_CAPABILITY_ALL, TRUE, cross, nullptr, nullptr, nullptr);
  if (cross) g_object_unref(cross);
}

// Main window: whole monitor or the custom area (picked now if there's none yet).
static void setCustomArea(bool custom, bool pickNew) {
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
      refreshMonitorLine();
    });
    refreshMonitorLine();
    return;
  }
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.customArea = custom;
    gSet.save();
  }
  gAreaFull = false;
  applyMonitor();
  refreshMonitorLine();
}

// "Switch area" (tray menu or a tablet button): custom area <-> whole monitor.
static void switchArea() {
  if (customRect(true).w == 0) {
    GNotification* n = g_notification_new(S(str::area_switch).c_str());
    g_notification_set_body(n, S(str::area_switch_none).c_str());
    g_application_send_notification(G_APPLICATION(gApp), "area", n);
    g_object_unref(n);
    return;
  }
  gAreaFull = !gAreaFull;
  tp::Log::get().pc(gAreaFull ? "Switch area: whole monitor" : "Switch area: custom area");
  applyMonitor();
  refreshMonitorLine();
}

// ================================================================ update check
// Reads the itch.io devlog and the VERSION file on GitHub (with curl or wget); never downloads anything else.
enum { UPD_IDLE, UPD_CHECKING, UPD_LATEST, UPD_FOUND, UPD_FAILED };
static std::atomic<int> gUpdState{UPD_IDLE};
static std::mutex gUpdMu;
static std::string gUpdate, gUpdNotified;
static GtkWidget *gUpdBox, *gUpdLabel;
static std::function<void()> gUpdAboutRefresh;

static std::string fetch(const std::string& url) {
  std::string ua = std::string("Slate/") + kVersion + " (Linux; update check)";
  const char* curl[] = {"curl", "-fsSL", "--max-time", "12", "-A", ua.c_str(), url.c_str(), nullptr};
  const char* wget[] = {"wget", "-qO-", "--timeout=12", "-U", ua.c_str(), url.c_str(), nullptr};
  for (const char** argv : {curl, wget}) {
    gchar* out = nullptr;
    gint status = 0;
    if (g_spawn_sync(nullptr, (gchar**)argv, nullptr, (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL), nullptr, nullptr, &out,
                     nullptr, &status, nullptr)) {
      std::string r = out ? out : "";
      g_free(out);
      if (g_spawn_check_exit_status(status, nullptr)) return r;
      return "";
    }
  }
  return "";
}

static void updateBanner() {
  std::string v;
  {
    std::lock_guard<std::mutex> l(gUpdMu);
    v = gUpdate;
  }
  if (!gUpdBox) return;
  if (v.empty()) {
    gtk_widget_hide(gUpdBox);
    return;
  }
  gtk_label_set_text(GTK_LABEL(gUpdLabel), tp::fmt(S(str::update_notify_title), {{"version", v}}).c_str());
  gtk_widget_set_no_show_all(gUpdBox, FALSE);
  gtk_widget_show_all(gUpdBox);
  gtk_widget_set_no_show_all(gUpdBox, TRUE);
}

static void checkUpdates(bool manual) {
  int exp = gUpdState;
  if (exp == UPD_CHECKING) return;
  gUpdState = UPD_CHECKING;
  if (gUpdAboutRefresh) gUpdAboutRefresh();
  std::thread([manual] {
    std::string page = fetch(tp::kDevlogUrl), file = fetch(tp::kVersionUrl);
    std::string v = tp::pickUpdate(kVersion, page, file);
    bool failed = tp::highestSlateVersion(page).empty() && tp::versionFileValue(file).empty();
    {
      std::lock_guard<std::mutex> l(gUpdMu);
      gUpdate = v;
    }
    gUpdState = !v.empty() ? UPD_FOUND : failed ? UPD_FAILED : UPD_LATEST;
    tp::Log::get().pc(!v.empty() ? "Update check: Slate " + v + " is available" : failed ? "Update check: couldn't reach itch.io or GitHub" : "Update check: up to date");
    g_idle_add(manual ? (GSourceFunc) + [](gpointer) -> gboolean {
      updateBanner();
      if (gUpdAboutRefresh) gUpdAboutRefresh();
      return G_SOURCE_REMOVE;
    } : (GSourceFunc) + [](gpointer) -> gboolean {
      updateBanner();
      if (gUpdAboutRefresh) gUpdAboutRefresh();
      std::string v;
      {
        std::lock_guard<std::mutex> l(gUpdMu);
        v = gUpdate;
      }
      if (!v.empty() && v != gUpdNotified) {
        gUpdNotified = v;
        GNotification* n = g_notification_new(tp::fmt(S(str::update_notify_title), {{"version", v}}).c_str());
        g_notification_set_body(n, S(str::update_notify_body).c_str());
        g_application_send_notification(G_APPLICATION(gApp), "update", n);
        g_object_unref(n);
      }
      return G_SOURCE_REMOVE;
    }, nullptr);
  }).detach();
}

// The user guide: the PDF next to the app, or the copy on GitHub if it's missing.
static void openHelp() {
  std::string pdf = exeDir() + "/Slate-User-Guide.pdf";
  if (g_file_test(pdf.c_str(), G_FILE_TEST_EXISTS)) {
    gchar* uri = g_filename_to_uri(pdf.c_str(), nullptr, nullptr);
    bool ok = uri && gtk_show_uri_on_window(gWin ? GTK_WINDOW(gWin) : nullptr, uri, GDK_CURRENT_TIME, nullptr);
    g_free(uri);
    if (ok) return;
  }
  gtk_show_uri_on_window(gWin ? GTK_WINDOW(gWin) : nullptr, "https://github.com/BIGDAMNHERO6/slate/blob/main/docs/Slate-User-Guide.pdf",
                         GDK_CURRENT_TIME, nullptr);
}

static void openItch() { gtk_show_uri_on_window(gWin ? GTK_WINDOW(gWin) : nullptr, tp::kItchPage, GDK_CURRENT_TIME, nullptr); }

// ================================================================ main window

static void refresh() {
  if (!gWin) return;
  tp::Status st = gServer ? gServer->status() : tp::Status();
  std::string title, detail, cls = "waiting";
  std::string net = S(st.usb ? str::net_usb : str::net_wifi);
  if (!gUinputOk) {
    title = S(str::win_status_waiting);
    detail = S(str::linux_err_uinput);
    cls = "error";
  } else if (st.connected && st.nodata) {
    title = S(str::win_status_nodata);
    cls = "amber";
  } else if (st.connected) {
    title = S(st.background ? str::win_status_background : str::win_status_connected);
    detail = tp::fmt(S(st.charging ? str::win_status_connected_detail_charging : str::win_status_connected_detail),
                     {{"device", st.device}, {"net", net}, {"ms", st.rttMs >= 0 ? std::to_string(std::max(1, st.rttMs / 2)) : "–"},
                      {"n", st.battery >= 0 ? std::to_string(st.battery) : "–"}});
    cls = "ok";
  } else if (st.reconnecting) {
    title = S(st.nodata ? str::win_status_nodata : str::win_status_reconnecting);
    cls = "amber";
  } else {
    title = S(str::win_status_waiting);
    detail = S(str::win_status_waiting_detail);
    if (st.error == "err.port") detail = tp::fmt(S(str::err_port), {{"port", std::to_string(st.errorPort)}}), cls = "error";
    else if (st.error == "err.adbmissing") detail = S(str::err_adbmissing), cls = "error";
  }
  gtk_label_set_text(GTK_LABEL(gStatusTitle), title.c_str());
  gtk_label_set_text(GTK_LABEL(gStatusDetail), detail.c_str());
  gtk_widget_set_visible(gStatusDetail, !detail.empty());
  GtkStyleContext* sc = gtk_widget_get_style_context(gStatusBox);
  for (const char* c : {"ok", "amber", "error", "waiting"}) gtk_style_context_remove_class(sc, c);
  gtk_style_context_add_class(sc, cls.c_str());
  auto ips = localAddresses();
  std::string joined;
  for (size_t i = 0; i < ips.size() && i < 3; i++) joined += (i ? "  ·  " : "") + ips[i];
  gtk_label_set_text(GTK_LABEL(gAddress), ips.empty() ? "" : tp::fmt(S(str::win_address), {{"ip", joined}}).c_str());
  if (gIndicator) {
    std::string tip = st.connected ? tp::fmt(S(str::tray_tip_connected), {{"net", net}}) : st.reconnecting ? S(str::tray_tip_reconnecting) : S(str::tray_tip_waiting);
    app_indicator_set_title(gIndicator, tip.c_str());
  }
}

static gboolean refreshIdle(gpointer) {
  refresh();
  return G_SOURCE_REMOVE;
}
static gboolean tick(gpointer) {
  refresh();
  return G_SOURCE_CONTINUE;
}

static bool gFilling = false;  // setting the list ourselves, not the user

static void refreshMonitorLine() {
  if (!gMonitorCombo) return;
  auto ms = monitors();
  int sel;
  bool custom;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    sel = gSet.monitor < (int)ms.size() ? gSet.monitor : 0;
    custom = gSet.customArea && gSet.area.valid();
  }
  gFilling = true;
  gtk_combo_box_set_active(GTK_COMBO_BOX(gMonitorCombo), custom ? (int)ms.size() : sel);
  gFilling = false;
  tp::Rect c = customRect(false);
  std::string line;
  if (c.w > 0) line = tp::fmt(S(str::area_line), {{"w", std::to_string(c.w)}, {"h", std::to_string(c.h)}});
  else if (custom && gAreaFull) line = S(str::area_switched);
  line += (line.empty() ? "" : "\n") + S(str::linux_monitor_note);
  gtk_label_set_text(GTK_LABEL(gMonitorLine), line.c_str());
}

static void fillMonitors() {
  auto ms = monitors();
  gFilling = true;
  gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(gMonitorCombo));
  for (size_t i = 0; i < ms.size(); i++) {
    std::string t = tp::fmt(S(ms[i].primary ? str::tray_menu_monitor_item_main : str::tray_menu_monitor_item),
                            {{"n", std::to_string(i + 1)}, {"w", std::to_string(ms[i].r.w)}, {"h", std::to_string(ms[i].r.h)}});
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(gMonitorCombo), t.c_str());
  }
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(gMonitorCombo), S(str::area_custom).c_str());
  gFilling = false;
  if (gMonitorLine) refreshMonitorLine();
}

static void onMonitor(GtkComboBox* c, gpointer) {
  if (gFilling) return;
  int i = gtk_combo_box_get_active(c);
  if (i < 0) return;
  if (i >= (int)monitors().size()) {
    setCustomArea(true, false);
    return;
  }
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.monitor = i;
    gSet.customArea = false;
    gSet.save();
  }
  gAreaFull = false;
  applyMonitor();
  refreshMonitorLine();
}

static GtkWidget* switchRow(const std::string& label, bool on, GCallback cb) {
  GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* l = gtk_label_new(label.c_str());
  gtk_label_set_xalign(GTK_LABEL(l), 0);
  gtk_box_pack_start(GTK_BOX(row), l, TRUE, TRUE, 0);
  GtkWidget* s = gtk_switch_new();
  gtk_switch_set_active(GTK_SWITCH(s), on);
  gtk_widget_set_valign(s, GTK_ALIGN_CENTER);
  g_signal_connect(s, "notify::active", cb, nullptr);
  gtk_box_pack_end(GTK_BOX(row), s, FALSE, FALSE, 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(row), "row");
  return row;
}

static void showLog();
static void showAbout();
static void applyTheme();
static void showPaired();
static void showWeb();
static void buildWindow();

static void onLanguage(GtkComboBox* c, gpointer) {
  int i = gtk_combo_box_get_active(c);
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.lang = i <= 0 ? "" : str::kLocales[i - 1];
    gSet.save();
    gLang = i <= 0 ? systemLang() : i - 1;
  }
  // Rebuild the window in the new language.
  GtkWidget* old = gWin;
  gWin = nullptr;
  gtk_widget_destroy(old);
  buildWindow();
  gtk_widget_show_all(gWin);
  refresh();
}

static void buildWindow() {
  gWin = gtk_application_window_new(gApp);
  gtk_window_set_title(GTK_WINDOW(gWin), S(str::linux_title).c_str());
  gtk_window_set_default_size(GTK_WINDOW(gWin), 460, -1);
  gtk_window_set_resizable(GTK_WINDOW(gWin), FALSE);
  std::string icon = exeDir() + (gLightNow ? "/slate-light.png" : "/slate.png");
  gtk_window_set_icon_from_file(GTK_WINDOW(gWin), icon.c_str(), nullptr);
  g_signal_connect(gWin, "delete-event", G_CALLBACK(+[](GtkWidget* w, GdkEvent*, gpointer) -> gboolean {
                     if (gIndicator) {
                       gtk_widget_hide(w);
                       return TRUE;  // keep running in the tray
                     }
                     return FALSE;
                   }),
                   nullptr);

  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  gtk_container_set_border_width(GTK_CONTAINER(box), 20);
  gtk_container_add(GTK_CONTAINER(gWin), box);

  gStatusBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_style_context_add_class(gtk_widget_get_style_context(gStatusBox), "status");
  gStatusTitle = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(gStatusTitle), 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(gStatusTitle), "status-title");
  gStatusDetail = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(gStatusDetail), 0);
  gtk_label_set_line_wrap(GTK_LABEL(gStatusDetail), TRUE);
  gtk_label_set_max_width_chars(GTK_LABEL(gStatusDetail), 48);
  gtk_style_context_add_class(gtk_widget_get_style_context(gStatusDetail), "status-detail");
  gtk_box_pack_start(GTK_BOX(gStatusBox), gStatusTitle, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(gStatusBox), gStatusDetail, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(box), gStatusBox, FALSE, FALSE, 0);

  gAddress = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(gAddress), 0);
  gtk_label_set_selectable(GTK_LABEL(gAddress), TRUE);
  gtk_widget_set_can_focus(gAddress, FALSE);
  gtk_style_context_add_class(gtk_widget_get_style_context(gAddress), "dim");
  gtk_box_pack_start(GTK_BOX(box), gAddress, FALSE, FALSE, 0);

  GtkWidget* ms = gtk_label_new(S(str::win_monitor_section).c_str());
  gtk_label_set_xalign(GTK_LABEL(ms), 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(ms), "section");
  gtk_box_pack_start(GTK_BOX(box), ms, FALSE, FALSE, 6);
  gMonitorCombo = gtk_combo_box_text_new();
  fillMonitors();
  g_signal_connect(gMonitorCombo, "changed", G_CALLBACK(onMonitor), nullptr);
  GtkWidget* mrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_box_pack_start(GTK_BOX(mrow), gMonitorCombo, TRUE, TRUE, 0);
  GtkWidget* choose = gtk_button_new_with_label(S(str::area_choose).c_str());
  g_signal_connect(choose, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { setCustomArea(true, true); }), nullptr);
  gtk_box_pack_start(GTK_BOX(mrow), choose, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(box), mrow, FALSE, FALSE, 0);
  gMonitorLine = gtk_label_new(S(str::linux_monitor_note).c_str());
  gtk_label_set_xalign(GTK_LABEL(gMonitorLine), 0);
  gtk_label_set_line_wrap(GTK_LABEL(gMonitorLine), TRUE);
  gtk_label_set_max_width_chars(GTK_LABEL(gMonitorLine), 52);
  gtk_style_context_add_class(gtk_widget_get_style_context(gMonitorLine), "note");
  gtk_box_pack_start(GTK_BOX(box), gMonitorLine, FALSE, FALSE, 0);
  refreshMonitorLine();

  bool wifi, usb;
  std::string lang;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    wifi = gSet.wifi;
    usb = gSet.usb;
    lang = gSet.lang;
  }
  gtk_box_pack_start(GTK_BOX(box), switchRow(S(str::linux_toggle_startup), getStartup(), G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer) {
                                               setStartup(gtk_switch_get_active(GTK_SWITCH(o)));
                                             })),
                     FALSE, FALSE, 4);
  gtk_box_pack_start(GTK_BOX(box), switchRow(S(str::win_toggle_wifi), wifi, G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer) {
                                               std::lock_guard<std::mutex> l(gSetMu);
                                               gSet.wifi = gtk_switch_get_active(GTK_SWITCH(o));
                                               gSet.save();
                                               gServer->setWifiAllowed(gSet.wifi);
                                             })),
                     FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(box), switchRow(S(str::win_toggle_usb), usb, G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer) {
                                               std::lock_guard<std::mutex> l(gSetMu);
                                               gSet.usb = gtk_switch_get_active(GTK_SWITCH(o));
                                               gSet.save();
                                               gServer->setUsbAllowed(gSet.usb);
                                               gAdb.setEnabled(gSet.usb);
                                             })),
                     FALSE, FALSE, 0);

  GtkWidget* lrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* ll = gtk_label_new(S(str::win_language_label).c_str());
  gtk_label_set_xalign(GTK_LABEL(ll), 0);
  gtk_box_pack_start(GTK_BOX(lrow), ll, TRUE, TRUE, 0);
  GtkWidget* lc = gtk_combo_box_text_new();
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(lc), S(str::win_language_system).c_str());
  int active = 0;
  for (int i = 0; i < str::kLocaleCount; i++) {
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(lc), str::kNativeNames[i]);
    if (lang == str::kLocales[i]) active = i + 1;
  }
  gtk_combo_box_set_active(GTK_COMBO_BOX(lc), active);
  g_signal_connect(lc, "changed", G_CALLBACK(onLanguage), nullptr);
  gtk_box_pack_end(GTK_BOX(lrow), lc, FALSE, FALSE, 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(lrow), "row");
  gtk_box_pack_start(GTK_BOX(box), lrow, FALSE, FALSE, 0);

  GtkWidget* arow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* al = gtk_label_new(S(str::set_appearance_label).c_str());
  gtk_label_set_xalign(GTK_LABEL(al), 0);
  gtk_box_pack_start(GTK_BOX(arow), al, TRUE, TRUE, 0);
  GtkWidget* ac = gtk_combo_box_text_new();
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(ac), "system", S(str::set_appearance_system).c_str());
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(ac), "light", S(str::set_appearance_light).c_str());
  gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(ac), "dark", S(str::set_appearance_dark).c_str());
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(ac), gSet.appearance.c_str());
  }
  g_signal_connect(ac, "changed", G_CALLBACK(+[](GtkComboBox* c, gpointer) {
                     const char* id = gtk_combo_box_get_active_id(c);
                     {
                       std::lock_guard<std::mutex> l(gSetMu);
                       gSet.appearance = id ? id : "system";
                       gSet.save();
                     }
                     applyTheme();
                   }),
                   nullptr);
  gtk_box_pack_end(GTK_BOX(arow), ac, FALSE, FALSE, 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(arow), "row");
  gtk_box_pack_start(GTK_BOX(box), arow, FALSE, FALSE, 0);

  GtkWidget* grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
  GtkWidget* b1 = gtk_button_new_with_label(S(str::win_btn_paired).c_str());
  GtkWidget* b2 = gtk_button_new_with_label(S(str::win_btn_log).c_str());
  GtkWidget* b3 = gtk_button_new_with_label(S(str::win_btn_about).c_str());
  g_signal_connect(b1, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { showPaired(); }), nullptr);
  g_signal_connect(b2, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { showLog(); }), nullptr);
  g_signal_connect(b3, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { showAbout(); }), nullptr);
  gtk_grid_attach(GTK_GRID(grid), b1, 0, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), b2, 1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid), b3, 2, 0, 1, 1);
  GtkWidget* b4 = gtk_button_new_with_label(S(str::web_btn).c_str());
  g_signal_connect(b4, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { showWeb(); }), nullptr);
  gtk_grid_attach(GTK_GRID(grid), b4, 0, 1, 2, 1);
  GtkWidget* b5 = gtk_button_new_with_label(S(str::win_btn_help).c_str());
  g_signal_connect(b5, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { openHelp(); }), nullptr);
  gtk_grid_attach(GTK_GRID(grid), b5, 2, 1, 1, 1);
  gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 10);

  gUpdBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_style_context_add_class(gtk_widget_get_style_context(gUpdBox), "update");
  gUpdLabel = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(gUpdLabel), 0);
  gtk_box_pack_start(GTK_BOX(gUpdBox), gUpdLabel, TRUE, TRUE, 0);
  GtkWidget* dl = gtk_button_new_with_label(S(str::about_update_download).c_str());
  gtk_style_context_add_class(gtk_widget_get_style_context(dl), "suggested-action");
  g_signal_connect(dl, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { openItch(); }), nullptr);
  gtk_box_pack_end(GTK_BOX(gUpdBox), dl, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(box), gUpdBox, FALSE, FALSE, 4);
  gtk_widget_set_no_show_all(gUpdBox, TRUE);
  g_idle_add(+[](gpointer) -> gboolean { updateBanner(); return G_SOURCE_REMOVE; }, nullptr);  // after a language change

  GtkWidget* beta = gtk_label_new(S(str::linux_beta_note).c_str());
  gtk_label_set_xalign(GTK_LABEL(beta), 0);
  gtk_label_set_line_wrap(GTK_LABEL(beta), TRUE);
  gtk_label_set_max_width_chars(GTK_LABEL(beta), 52);
  gtk_style_context_add_class(gtk_widget_get_style_context(beta), "note");
  gtk_box_pack_start(GTK_BOX(box), beta, FALSE, FALSE, 0);
  std::string foot = tp::fmt(S(str::win_footer_version), {{"version", kVersion}});
  GtkWidget* fl = gtk_label_new(foot.c_str());
  gtk_label_set_xalign(GTK_LABEL(fl), 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(fl), "note");
  gtk_box_pack_start(GTK_BOX(box), fl, FALSE, FALSE, 0);
}

// ================================================================ dialogs

static GtkWidget* simpleDialog(const std::string& title) {
  GtkWidget* d = gtk_dialog_new_with_buttons(title.c_str(), GTK_WINDOW(gWin), GTK_DIALOG_DESTROY_WITH_PARENT, "OK", GTK_RESPONSE_CLOSE, nullptr);
  g_signal_connect(d, "response", G_CALLBACK(gtk_widget_destroy), nullptr);
  return d;
}

static void fillLog() {
  if (!gLogView) return;
  std::string t;
  for (auto& l : tp::Log::get().snapshot())
    t += l.source.empty() ? l.text + "\n" : l.time + "  " + S(l.source == "Tablet" ? str::log_source_tablet : str::log_source_pc) + "  " + l.text + "\n";
  if (t.empty()) t = S(str::log_empty);
  GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(gLogView));
  gtk_text_buffer_set_text(b, t.c_str(), -1);
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(b, &end);
  gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(gLogView), &end, 0, FALSE, 0, 0);
}

static void showLog() {
  GtkWidget* d = gtk_dialog_new_with_buttons(S(str::log_title).c_str(), GTK_WINDOW(gWin), GTK_DIALOG_DESTROY_WITH_PARENT,
                                             S(str::log_copy).c_str(), 1, S(str::log_clear).c_str(), 2, "OK", GTK_RESPONSE_CLOSE, nullptr);
  gtk_window_set_default_size(GTK_WINDOW(d), 720, 460);
  GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
  gLogView = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(gLogView), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(gLogView), TRUE);
  gtk_container_add(GTK_CONTAINER(sw), gLogView);
  gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), sw, TRUE, TRUE, 0);
  fillLog();
  g_signal_connect(d, "response", G_CALLBACK(+[](GtkDialog* dd, int r, gpointer) {
                     if (r == 1) {
                       std::string t = tp::Log::get().asText();
                       gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), t.c_str(), -1);
                     } else if (r == 2) {
                       tp::Log::get().clear();
                       fillLog();
                     } else {
                       gLogView = nullptr;
                       gtk_widget_destroy(GTK_WIDGET(dd));
                     }
                   }),
                   nullptr);
  gtk_widget_show_all(d);
}

static void showAbout() {
  GtkWidget* d = simpleDialog(S(str::about_title));
  gtk_window_set_default_size(GTK_WINDOW(d), 520, -1);
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  gtk_container_set_border_width(GTK_CONTAINER(box), 20);
  GtkWidget* head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
  std::string icon = exeDir() + (gLightNow ? "/slate-light.png" : "/slate.png");
  GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_size(icon.c_str(), 56, 56, nullptr);
  if (pb) {
    gtk_box_pack_start(GTK_BOX(head), gtk_image_new_from_pixbuf(pb), FALSE, FALSE, 0);
    g_object_unref(pb);
  }
  char* esc = g_markup_escape_text(S(str::about_tagline).c_str(), -1);
  std::string hm = "<span size=\"x-large\" weight=\"bold\">Slate</span>\n" + std::string(esc) + "\n<small>" +
                   tp::fmt(S(str::about_version), {{"version", kVersion}}) + " · made by Sam</small>";
  g_free(esc);
  GtkWidget* h = gtk_label_new(nullptr);
  gtk_label_set_markup(GTK_LABEL(h), hm.c_str());
  gtk_label_set_xalign(GTK_LABEL(h), 0);
  gtk_box_pack_start(GTK_BOX(head), h, TRUE, TRUE, 0);
  gtk_box_pack_start(GTK_BOX(box), head, FALSE, FALSE, 0);
  GtkWidget* page = gtk_link_button_new_with_label("https://bigdamnhero6.itch.io/slate-tablet", "bigdamnhero6.itch.io/slate-tablet");
  gtk_widget_set_halign(page, GTK_ALIGN_START);
  gtk_box_pack_start(GTK_BOX(box), page, FALSE, FALSE, 0);
  // The About text, justified.
  GtkWidget* desc = gtk_label_new(S(str::about_description).c_str());
  gtk_label_set_line_wrap(GTK_LABEL(desc), TRUE);
  gtk_label_set_justify(GTK_LABEL(desc), GTK_JUSTIFY_FILL);
  gtk_label_set_max_width_chars(GTK_LABEL(desc), 60);
  gtk_label_set_xalign(GTK_LABEL(desc), 0);
  gtk_box_pack_start(GTK_BOX(box), desc, FALSE, FALSE, 4);
  GtkWidget* lic = gtk_label_new(S(str::about_license).c_str());
  gtk_label_set_xalign(GTK_LABEL(lic), 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(lic), "dim");
  gtk_box_pack_start(GTK_BOX(box), lic, FALSE, FALSE, 0);
  // update check
  {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    static GtkWidget *checkB, *status, *dl;
    checkB = gtk_button_new_with_label(S(str::about_update_check).c_str());
    status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(status), TRUE);
    dl = gtk_button_new_with_label(S(str::about_update_download).c_str());
    gtk_style_context_add_class(gtk_widget_get_style_context(dl), "suggested-action");
    g_signal_connect(checkB, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { checkUpdates(true); }), nullptr);
    g_signal_connect(dl, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { openItch(); }), nullptr);
    gtk_box_pack_start(GTK_BOX(row), checkB, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), status, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(row), dl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 6);
    gUpdAboutRefresh = [] {
      int st = gUpdState;
      std::string v;
      {
        std::lock_guard<std::mutex> l(gUpdMu);
        v = gUpdate;
      }
      gtk_button_set_label(GTK_BUTTON(checkB), S(st == UPD_CHECKING ? str::about_update_checking : str::about_update_check).c_str());
      std::string t = st == UPD_FOUND ? tp::fmt(S(str::about_update_available), {{"version", v}})
                      : st == UPD_LATEST ? S(str::about_update_latest)
                      : st == UPD_FAILED ? S(str::about_update_failed) : "";
      gtk_label_set_text(GTK_LABEL(status), t.c_str());
      gtk_widget_set_visible(dl, st == UPD_FOUND);
    };
    g_signal_connect(d, "show", G_CALLBACK(+[](GtkWidget*, gpointer) { if (gUpdAboutRefresh) gUpdAboutRefresh(); }), nullptr);
    bool on;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      on = gSet.updateCheck;
    }
    gtk_box_pack_start(GTK_BOX(box), switchRow(S(str::about_update_startup), on, G_CALLBACK(+[](GObject* o, GParamSpec*, gpointer) {
                                                 std::lock_guard<std::mutex> l(gSetMu);
                                                 gSet.updateCheck = gtk_switch_get_active(GTK_SWITCH(o));
                                                 gSet.save();
                                               })),
                       FALSE, FALSE, 0);
    GtkWidget* where = gtk_label_new(S(str::about_update_where).c_str());
    gtk_label_set_xalign(GTK_LABEL(where), 0);
    gtk_label_set_line_wrap(GTK_LABEL(where), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(where), "note");
    gtk_box_pack_start(GTK_BOX(box), where, FALSE, FALSE, 0);
    g_signal_connect(d, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer) { gUpdAboutRefresh = nullptr; }), nullptr);
  }
  // Support Slate
  {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* sb = gtk_button_new_with_label(S(str::about_support).c_str());
    g_signal_connect(sb, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { openItch(); }), nullptr);
    GtkWidget* note = gtk_label_new(S(str::about_support_note).c_str());
    gtk_label_set_xalign(GTK_LABEL(note), 0);
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(note), "dim");
    gtk_box_pack_start(GTK_BOX(row), sb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), note, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 8);
  }
  std::string body = S(str::about_credits) + "\n" + S(str::about_credit_fonts) + "\n" + S(str::about_credit_icons) + "\n" +
                     S(str::about_credit_adb) + "\n\nLicenses: " + exeDir() + "/licenses";
  GtkWidget* b = gtk_label_new(body.c_str());
  gtk_label_set_xalign(GTK_LABEL(b), 0);
  gtk_label_set_line_wrap(GTK_LABEL(b), TRUE);
  gtk_label_set_selectable(GTK_LABEL(b), TRUE);
  gtk_style_context_add_class(gtk_widget_get_style_context(b), "dim");
  gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), box, TRUE, TRUE, 0);
  gtk_widget_show_all(d);
}

static void showPaired() {
  GtkWidget* d = simpleDialog(S(str::paired_title));
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_container_set_border_width(GTK_CONTAINER(box), 18);
  auto list = gServer->paired();
  if (list.empty()) gtk_box_pack_start(GTK_BOX(box), gtk_label_new(S(str::paired_empty).c_str()), FALSE, FALSE, 0);
  for (auto& t : list) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    std::string txt = t.name + "\n" + tp::fmt(S(str::paired_row_detail), {{"date", t.date}});
    GtkWidget* l = gtk_label_new(txt.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_box_pack_start(GTK_BOX(row), l, TRUE, TRUE, 0);
    GtkWidget* rm = gtk_button_new_with_label(S(str::paired_btn_remove).c_str());
    g_object_set_data_full(G_OBJECT(rm), "id", g_strdup(t.id.c_str()), g_free);
    g_signal_connect(rm, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer row) {
                       gServer->removePaired((const char*)g_object_get_data(G_OBJECT(b), "id"));
                       gtk_widget_destroy(GTK_WIDGET(row));
                     }),
                     row);
    gtk_box_pack_end(GTK_BOX(row), rm, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
  }
  gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), box, TRUE, TRUE, 0);
  gtk_widget_show_all(d);
}

// iPad (beta): the iPad opens a page served by this app, at this PC's address.
static void showWeb() {
  GtkWidget* d = simpleDialog(S(str::web_title));
  gtk_window_set_default_size(GTK_WINDOW(d), 460, -1);
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_container_set_border_width(GTK_CONTAINER(box), 20);
  auto para = [&](const std::string& t, const char* cls) {
    GtkWidget* l = gtk_label_new(t.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 52);
    if (cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), cls);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    return l;
  };
  bool wifi;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    wifi = gSet.wifi;
  }
  auto ips = localAddresses();
  para("1.  " + S(str::web_step1), nullptr);
  if (!wifi || ips.empty()) {
    para(S(!wifi ? str::web_wifioff : str::web_noaddress), "warn");
  } else {
    para("2.  " + S(str::web_step2), nullptr);
    GtkWidget* u = para("http://" + ips[0] + ":" + std::to_string(tp::kTcpPort) + "/", "url");
    gtk_label_set_selectable(GTK_LABEL(u), TRUE);
    gtk_label_set_xalign(GTK_LABEL(u), 0.5);
    gtk_widget_set_can_focus(u, FALSE);
    para("3.  " + S(str::web_step3), nullptr);
  }
  para(S(str::web_note), "note");
  gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), box, TRUE, TRUE, 0);
  gtk_widget_show_all(d);
  gtk_window_resize(GTK_WINDOW(d), 460, 1);  // fit the height to the text
}

static gboolean showPairing(gpointer) {
  if (gPairDialog) gtk_widget_destroy(gPairDialog);
  std::string code = gPairCode.size() == 6 ? gPairCode.substr(0, 3) + " " + gPairCode.substr(3) : gPairCode;
  gPairDialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s",
                                       tp::fmt(S(str::pcpair_title), {{"device", gPairDevice}}).c_str());
  std::string body = S(str::pcpair_body) + "\n\n" + tp::fmt(S(str::pcpair_code), {{"code", code}});
  gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(gPairDialog), "%s", body.c_str());
  gtk_dialog_add_buttons(GTK_DIALOG(gPairDialog), S(str::pcpair_btn_decline).c_str(), 0, S(str::pcpair_btn_confirm).c_str(), 1, nullptr);
  gtk_window_set_keep_above(GTK_WINDOW(gPairDialog), TRUE);
  g_signal_connect(gPairDialog, "response", G_CALLBACK(+[](GtkDialog* d, int r, gpointer) {
                     gServer->answerPairing(r == 1);
                     gtk_widget_destroy(GTK_WIDGET(d));
                     gPairDialog = nullptr;
                   }),
                   nullptr);
  gtk_widget_show_all(gPairDialog);
  gtk_window_present(GTK_WINDOW(gPairDialog));
  return G_SOURCE_REMOVE;
}

// ================================================================ platform bridge

struct LinuxPlatform : tp::Platform {
  void onPen(const tp::PenState& p) override { gIn.pen(gMapper.map(p)); }
  void onTouch(const tp::TouchPoint* pts, int n) override { gIn.touch(pts, n); }
  void onKey(int mods, int vk) override { gIn.key(mods, vk); }
  void onButton(int index) override {
    if (index < 0 || index >= 5) return;
    tp::Slot s;
    {
      std::lock_guard<std::mutex> l(gProfMu);
      s = gProfiles.list[0].slots[index];
    }
    if (s.vk == tp::kVkSwitchArea) g_idle_add(+[](gpointer) -> gboolean { switchArea(); return G_SOURCE_REMOVE; }, nullptr);
    else if (s.vk) gIn.key(s.mods, s.vk);
  }
  void onStateChanged() override { g_idle_add(refreshIdle, nullptr); }
  void onPairingRequest(const std::string& d, const std::string& c) override {
    gPairDevice = d;
    gPairCode = c;
    g_idle_add(showPairing, nullptr);
  }
  void onPairingClosed() override {
    g_idle_add(+[](gpointer) -> gboolean {
      if (gPairDialog) gtk_widget_destroy(gPairDialog), gPairDialog = nullptr;
      return G_SOURCE_REMOVE;
    }, nullptr);
  }
  void onLowBattery(int pct, const std::string& d) override {
    std::string t = tp::fmt(S(str::notif_battery_title), {{"n", std::to_string(pct)}});
    std::string b = tp::fmt(S(str::notif_battery_body), {{"device", d}});
    struct N { std::string t, b; };
    g_idle_add(+[](gpointer p) -> gboolean {
      N* n = (N*)p;
      GNotification* no = g_notification_new(n->t.c_str());
      g_notification_set_body(no, n->b.c_str());
      g_application_send_notification(G_APPLICATION(gApp), "battery", no);
      g_object_unref(no);
      delete n;
      return G_SOURCE_REMOVE;
    }, new N{t, b});
  }
  void savePaired(const std::vector<tp::PairedTablet>& list) override {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.paired = list;
    gSet.save();
  }
  std::string today() override {
    time_t t = time(nullptr);
    char b[16];
    strftime(b, sizeof b, "%Y-%m-%d", localtime(&t));
    return b;
  }
};
static LinuxPlatform gPlatform;

// ================================================================ app

// Light / dark: the dark style below, with each colour swapped for its light value when light mode is on.
static const char* kCssDark =
    "window, dialog, messagedialog, .message-dialog, .background, .dialog-action-area { background: #121215; color: #E6E6EA; }"
    "label { color: #E6E6EA; }"
    ".status { padding: 14px 16px; border-radius: 10px; border: 1px solid #2A2A31; background: #17171B; }"
    ".status.ok { background: #16221C; border-color: #234032; }"
    ".status.amber { background: #221D14; border-color: #40331F; }"
    ".status.error { background: #241716; border-color: #4A2522; }"
    ".status-title { font-size: 15px; font-weight: 500; }"
    ".status-detail { font-size: 12.5px; color: #B5C9BE; }"
    ".status.error .status-detail { color: #E9B4AA; }"
    ".status.amber .status-detail, .status.waiting .status-detail { color: #A3A3AC; }"
    ".dim { color: #A3A3AC; font-size: 12.5px; }"
    ".section { color: #9A9AA3; font-size: 11px; font-weight: 500; letter-spacing: 1px; }"
    ".note { color: #8A8A93; font-size: 12px; }"
    ".row { padding: 6px 0; border-bottom: 1px solid #1F1F24; }"
    "button { background: #1A1A1F; color: #E6E6EA; border: 1px solid #34343C; border-radius: 8px; padding: 8px 12px; box-shadow: none; }"
    "button:hover { background: #24242A; }"
    "switch:checked { background: #4C9BFF; }"
    "textview text { background: #0E0E10; color: #E6E6EA; }"
    ".url { font-size: 22px; font-weight: 600; padding: 14px; border: 1px solid #2A2A31; border-radius: 8px; background: #17171B; }"
    ".warn { color: #E9B4AA; font-weight: 500; }"
    ".update { padding: 10px 12px; border-radius: 8px; border: 1px solid #2A4A70; background: #1B2A3D; }"
    "button.suggested-action { background: #4C9BFF; color: #0B0B0D; border-color: #4C9BFF; }"
    "button.suggested-action label { color: #0B0B0D; }"
    ".dialog-action-area { padding: 0 16px 16px 16px; }";
static const char* kLight[][2] = {{"#121215", "#F5F5F7"}, {"#E6E6EA", "#18181B"}, {"#2A2A31", "#D6D6DC"}, {"#17171B", "#FFFFFF"},
                                  {"#16221C", "#E4F4EB"}, {"#234032", "#B9DEC9"}, {"#221D14", "#FBF2E0"}, {"#40331F", "#E9D3A8"},
                                  {"#241716", "#FBE7E3"}, {"#4A2522", "#E8B4AA"}, {"#B5C9BE", "#2F6B4C"}, {"#A3A3AC", "#55555F"},
                                  {"#9A9AA3", "#62626C"}, {"#8A8A93", "#6A6A74"}, {"#1F1F24", "#E3E3E8"}, {"#1A1A1F", "#FFFFFF"},
                                  {"#34343C", "#C2C2CA"}, {"#24242A", "#EDEDF1"}, {"#4C9BFF", "#1F6FE0"}, {"#0E0E10", "#FFFFFF"}, {"#E9B4AA", "#9A3A2A"},
                                  {"#2A4A70", "#A9C8F0"}, {"#1B2A3D", "#DCE9FB"}, {"#0B0B0D", "#FFFFFF"}};
static GtkCssProvider* gCss;

// "system" follows the desktop: GNOME/Cinnamon colour scheme, else the GTK theme's name.
static bool systemLight() {
  GSettingsSchemaSource* src = g_settings_schema_source_get_default();
  GSettingsSchema* sch = src ? g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE) : nullptr;
  if (sch) {
    bool has = g_settings_schema_has_key(sch, "color-scheme");
    g_settings_schema_unref(sch);
    if (has) {
      GSettings* gs = g_settings_new("org.gnome.desktop.interface");
      char* v = g_settings_get_string(gs, "color-scheme");
      std::string scheme = v ? v : "";
      g_free(v);
      g_object_unref(gs);
      if (scheme == "prefer-dark") return false;
      if (scheme == "prefer-light") return true;
    }
  }
  char* theme = nullptr;
  g_object_get(gtk_settings_get_default(), "gtk-theme-name", &theme, nullptr);
  std::string t = theme ? theme : "";
  g_free(theme);
  for (auto& ch : t) ch = (char)tolower((unsigned char)ch);
  return t.find("dark") == std::string::npos;
}

static void applyTheme() {
  std::string a;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    a = gSet.appearance;
  }
  gLightNow = a == "light" || (a != "dark" && systemLight());
  std::string css = kCssDark;
  if (gLightNow)
    for (auto& m : kLight)
      for (size_t pos; (pos = css.find(m[0])) != std::string::npos;) css.replace(pos, 7, m[1]);
  if (!gCss) {
    gCss = gtk_css_provider_new();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(gCss), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  gtk_css_provider_load_from_data(gCss, css.c_str(), -1, nullptr);
  if (gWin) {
    std::string icon = exeDir() + (gLightNow ? "/slate-light.png" : "/slate.png");
    gtk_window_set_icon_from_file(GTK_WINDOW(gWin), icon.c_str(), nullptr);
  }
}

static void activate(GtkApplication* app, gpointer data) {
  bool trayOnly = data != nullptr;
  if (gWin) {
    gtk_window_present(GTK_WINDOW(gWin));
    return;
  }
  applyTheme();
  g_signal_connect(gtk_settings_get_default(), "notify::gtk-theme-name", G_CALLBACK(+[](GObject*, GParamSpec*, gpointer) { applyTheme(); }), nullptr);
  g_application_hold(G_APPLICATION(app));  // keep running with the window closed

  gUinputOk = gIn.init();
  if (!gUinputOk) tp::Log::get().pc("No permission for /dev/uinput; run setup-uinput.sh");
  gServer = new tp::Server(&gPlatform);
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gServer->setPaired(gSet.paired);
    gServer->setWifiAllowed(gSet.wifi);
    gServer->setUsbAllowed(gSet.usb);
  }
  applyMonitor();
  {
    std::lock_guard<std::mutex> l(gProfMu);
    gMapper.setProfile(gProfiles.list[0]);
    std::vector<tp::ButtonInfo> b;
    for (auto& s : gProfiles.list[0].slots) b.push_back({s.enabled && !s.empty(), s.icon, s.name});
    gServer->setButtons(b);
  }
  char host[256] = "Linux PC";
  gethostname(host, sizeof host);
  gServer->start(host, "linux");
  gAdb.setEnabled(gSet.usb);
  gAdb.start(exeDir() + "/adb/adb");
  if (gAdb.missing()) gServer->setError("err.adbmissing");

  // Tray icon (AppIndicator); without it the app quits when its window closes.
  std::string iconDir = exeDir();
  gIndicator = app_indicator_new_with_path("slate", "slate-tray", APP_INDICATOR_CATEGORY_HARDWARE, iconDir.c_str());
  if (gIndicator) {
    GtkWidget* menu = gtk_menu_new();
    GtkWidget* open = gtk_menu_item_new_with_label(S(str::tray_menu_open).c_str());
    GtkWidget* web = gtk_menu_item_new_with_label(S(str::web_btn).c_str());
    g_signal_connect(web, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { showWeb(); }), nullptr);
    GtkWidget* help = gtk_menu_item_new_with_label(S(str::win_btn_help).c_str());
    g_signal_connect(help, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { openHelp(); }), nullptr);
    GtkWidget* swa = gtk_menu_item_new_with_label(S(str::area_switch).c_str());
    g_signal_connect(swa, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) { switchArea(); }), nullptr);
    GtkWidget* quit = gtk_menu_item_new_with_label(S(str::tray_menu_quit).c_str());
    g_signal_connect(open, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
                       gtk_widget_show_all(gWin);
                       gtk_window_present(GTK_WINDOW(gWin));
                     }),
                     nullptr);
    g_signal_connect(quit, "activate", G_CALLBACK(+[](GtkMenuItem*, gpointer) {
                       gServer->stop();
                       gAdb.stop();
                       gMapper.release();
                       gIn.close();
                       g_application_quit(G_APPLICATION(gApp));
                     }),
                     nullptr);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), open);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), swa);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), web);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), help);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), quit);
    gtk_widget_show_all(menu);
    app_indicator_set_menu(gIndicator, GTK_MENU(menu));
    app_indicator_set_status(gIndicator, APP_INDICATOR_STATUS_ACTIVE);
  }
  tp::Log::get().onChange = [] {
    g_idle_add(+[](gpointer) -> gboolean {
      fillLog();
      return G_SOURCE_REMOVE;
    }, nullptr);
  };

  buildWindow();
  {
    bool check;
    {
      std::lock_guard<std::mutex> l(gSetMu);
      check = gSet.updateCheck;
    }
    if (check) checkUpdates(false);
  }
  g_signal_connect(gWin, "destroy", G_CALLBACK(+[](GtkWidget* w, gpointer) {
                     if (w == gWin && !gIndicator) g_application_quit(G_APPLICATION(gApp));
                   }),
                   nullptr);
  g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(+[](GdkDisplay*, GdkMonitor*, gpointer) { applyMonitor(); fillMonitors(); }), nullptr);
  g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(+[](GdkDisplay*, GdkMonitor*, gpointer) { applyMonitor(); fillMonitors(); }), nullptr);
  g_timeout_add(1000, tick, nullptr);
  refresh();
  if (!trayOnly || !gIndicator) gtk_widget_show_all(gWin);
  refresh();
}

// If the app crashes, note it in the log before it closes.
static void onCrash(int sig) {
  char line[96];
  snprintf(line, sizeof line, "Crashed: signal %d (%s)", sig, strsignal(sig));
  tp::Log::get().crash(line);
  signal(sig, SIG_DFL);
  raise(sig);
}

int main(int argc, char** argv) {
  bool tray = false;
  for (int i = 1; i < argc; i++) if (strcmp(argv[i], "--tray") == 0) tray = true;
  {
    // The app used to be called Tablet Project: keep its settings.
    std::string old = configDir().substr(0, configDir().rfind('/')) + "/tabletproject";
    if (access(configDir().c_str(), F_OK) != 0 && access(old.c_str(), F_OK) == 0) rename(old.c_str(), configDir().c_str());
  }
  mkdirs(configDir());
  tp::Log::get().setFile(configDir() + "/log.txt", std::string("Slate ") + kVersion + " (Linux beta)");
  for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) signal(sig, onCrash);
  signal(SIGPIPE, SIG_IGN);  // a tablet dropping the link must not close the app
  tp::Log::get().pc(std::string("Slate ") + kVersion + " (Linux beta) started");
  gSet.load();
  gLang = systemLang();
  for (int i = 0; i < str::kLocaleCount; i++) if (gSet.lang == str::kLocales[i]) gLang = i;
  {
    std::string pp = configDir() + "/profiles.txt";
    if (!gProfiles.load(pp)) gProfiles.save(pp);  // Global defaults: undo / redo
  }
  gMapper.sendKey = [](int mods, int vk, bool down) { gIn.keyEdge(mods, vk, down); };
  gApp = gtk_application_new("app.slate.linux", (GApplicationFlags)0);
  g_signal_connect(gApp, "activate", G_CALLBACK(activate), tray ? (gpointer)1 : nullptr);
  char* args[] = {argv[0]};
  int st = g_application_run(G_APPLICATION(gApp), 1, args);
  g_object_unref(gApp);
  return st;
}
