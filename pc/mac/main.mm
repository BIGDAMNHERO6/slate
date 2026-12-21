// Slate — Mac PC app (beta). Menu bar icon + settings window; pen, keys and gestures through Quartz events.
#import <Cocoa/Cocoa.h>
#import <SystemConfiguration/SystemConfiguration.h>
#import <UserNotifications/UserNotifications.h>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <cfloat>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "../common/adb.h"
#include "../common/core.h"
#include "../common/profiles.h"
#include "../common/strings_gen.h"
#include "inject.h"

static const char* kVersion = "1.1.0";
static NSString* const kPageUrl = @"https://bigdamnhero6.itch.io/slate-tablet";

// ================================================================ text

static int gLang = 0;
static std::string S8(str::Id id) { return str::kTable[gLang][id]; }
static NSString* NS(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
static NSString* S(str::Id id) { return NS(S8(id)); }

static int systemLang() {
  NSString* pref = [NSLocale preferredLanguages].firstObject ?: @"en";
  std::string s = pref.UTF8String;
  if (s.compare(0, 2, "pt") == 0) return 2;
  if (s.compare(0, 2, "zh") == 0) return 5;
  for (int i = 0; i < str::kLocaleCount; i++)
    if (s.compare(0, 2, std::string(str::kLocales[i]).substr(0, 2)) == 0) return i;
  return 0;
}

// ================================================================ settings

static std::string configDir() {
  NSArray* dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
  NSString* base = dirs.firstObject ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support"];
  return std::string([base stringByAppendingPathComponent:@"Slate"].UTF8String);
}

struct Settings {
  int monitor = 0;
  bool wifi = true, usb = true;
  std::string lang, appearance = "system";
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
    mkdir(configDir().c_str(), 0700);
    std::ofstream f(configDir() + "/settings.ini", std::ios::trunc);
    f << "monitor=" << monitor << "\nwifi=" << (wifi ? 1 : 0) << "\nusb=" << (usb ? 1 : 0) << "\nlang=" << lang
      << "\nappearance=" << appearance << "\n";
    for (auto& t : paired) f << "paired=" << t.id << '\t' << t.name << '\t' << t.token << '\t' << t.date << "\n";
    chmod((configDir() + "/settings.ini").c_str(), 0600);
  }
};

// Start at login: a LaunchAgent that opens Slate in the menu bar only.
static NSString* agentPath() { return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/LaunchAgents/app.slate.mac.plist"]; }
static bool getStartup() { return [[NSFileManager defaultManager] fileExistsAtPath:agentPath()]; }
static void setStartup(bool on) {
  if (!on) {
    [[NSFileManager defaultManager] removeItemAtPath:agentPath() error:nil];
    return;
  }
  [[NSFileManager defaultManager] createDirectoryAtPath:[agentPath() stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:nil];
  NSDictionary* plist = @{
    @"Label" : @"app.slate.mac",
    @"ProgramArguments" : @[ [NSBundle mainBundle].executablePath ?: @"", @"--tray" ],
    @"RunAtLoad" : @YES,
    @"ProcessType" : @"Interactive",
  };
  [plist writeToFile:agentPath() atomically:YES];
}

// ================================================================ state

static Settings gSet;
static std::mutex gSetMu;
static tp::Server* gServer;
static tp::MacInput* gIn;
static tp::Adb gAdb;
static tp::ProfileStore gProfiles;
static std::mutex gProfMu;
static tp::PenMapper gMapper;
static bool gAllowed = false;

struct Mon {
  tp::Rect r;
  bool primary;
  std::string name;
};

static std::vector<Mon> monitors() {
  std::vector<Mon> out;
  NSArray<NSScreen*>* screens = [NSScreen screens];
  for (NSUInteger i = 0; i < screens.count; i++) {
    NSScreen* s = screens[i];
    CGDirectDisplayID did = [s.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    CGRect b = CGDisplayBounds(did);  // global points, origin top-left of the main display
    Mon m;
    m.r = {b.origin.x, b.origin.y, b.size.width, b.size.height};
    m.primary = i == 0;
    if (@available(macOS 10.15, *)) m.name = s.localizedName.UTF8String ?: "";
    // Report the size in pixels, like the other PC apps.
    double scale = s.backingScaleFactor > 0 ? s.backingScaleFactor : 1;
    m.r.w = b.size.width, m.r.h = b.size.height;
    m.name += "|" + std::to_string((int)std::lround(b.size.width * scale)) + "x" + std::to_string((int)std::lround(b.size.height * scale));
    out.push_back(m);
  }
  if (out.empty()) out.push_back({{0, 0, 1440, 900}, true, "|1440x900"});
  return out;
}

static void applyMonitor() {
  auto ms = monitors();
  int sel;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    sel = gSet.monitor;
  }
  if (sel < 0 || sel >= (int)ms.size()) sel = 0;
  gIn->setArea(ms[sel].r);
  if (gServer) gServer->setMonitor((int)ms[sel].r.w, (int)ms[sel].r.h, sel + 1);
}

static std::vector<std::string> localAddresses() {
  std::vector<std::string> out;
  ifaddrs* ifa = nullptr;
  if (getifaddrs(&ifa) != 0) return out;
  for (ifaddrs* a = ifa; a; a = a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
    if ((a->ifa_flags & IFF_LOOPBACK) || !(a->ifa_flags & IFF_UP)) continue;
    std::string name = a->ifa_name;
    // Skip tunnels, VPNs and virtual machine bridges.
    if (name.compare(0, 4, "utun") == 0 || name.compare(0, 6, "bridge") == 0 || name.compare(0, 5, "vmnet") == 0 ||
        name.compare(0, 4, "awdl") == 0 || name.compare(0, 4, "llw") == 0)
      continue;
    char ip[32];
    inet_ntop(AF_INET, &((sockaddr_in*)a->ifa_addr)->sin_addr, ip, sizeof ip);
    out.push_back(ip);
  }
  freeifaddrs(ifa);
  return out;
}

static NSString* resourcePath(NSString* rel) { return [[NSBundle mainBundle].resourcePath stringByAppendingPathComponent:rel]; }

// ================================================================ small UI helpers

static NSTextField* label(NSString* text, CGFloat size, NSFontWeight weight, NSColor* color) {
  NSTextField* l = [NSTextField wrappingLabelWithString:text ?: @""];
  l.font = [NSFont systemFontOfSize:size weight:weight];
  l.textColor = color;
  l.selectable = NO;
  return l;
}

static NSTextField* section(NSString* text) {
  NSTextField* l = label(text.uppercaseString, 11, NSFontWeightSemibold, NSColor.secondaryLabelColor);
  return l;
}

// A row: text on the left, control on the right, full width.
static NSStackView* row(NSString* text, NSView* control) {
  NSTextField* l = label(text, 13, NSFontWeightRegular, NSColor.labelColor);
  [l setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
  [l setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
  [control setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
  NSStackView* r = [NSStackView stackViewWithViews:@[ l, control ]];
  r.orientation = NSUserInterfaceLayoutOrientationHorizontal;
  r.alignment = NSLayoutAttributeCenterY;
  r.spacing = 12;
  return r;
}

static void fullWidth(NSStackView* stack, NSView* v) {
  [v.widthAnchor constraintEqualToAnchor:stack.widthAnchor constant:-(stack.edgeInsets.left + stack.edgeInsets.right)].active = YES;
}

// ================================================================ app delegate

@interface SlateApp : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(strong) NSStatusItem* item;
@property(strong) NSMenuItem* statusLine;
@property(strong) NSWindow* win;
@property(strong) NSTextField* statusTitle;
@property(strong) NSTextField* statusDetail;
@property(strong) NSView* statusDot;
@property(strong) NSButton* accessButton;
@property(strong) NSTextField* address;
@property(strong) NSPopUpButton* monitorPopup;
@property(strong) NSWindow* logWin;
@property(strong) NSTextView* logView;
@property(strong) NSWindow* aboutWin;
@property(strong) NSWindow* pairedWin;
@property(strong) NSWindow* webWin;
@property(assign) BOOL pairingOpen;
@property(assign) BOOL trayOnly;
- (void)refresh;
- (void)fillLog;
- (void)showPairing:(NSString*)device code:(NSString*)code;
- (void)closePairing;
- (void)lowBattery:(NSString*)title body:(NSString*)body;
@end

static SlateApp* gApp;

// ================================================================ platform bridge

struct MacPlatform : tp::Platform {
  void onPen(const tp::PenState& p) override { gIn->pen(gMapper.map(p)); }
  void onTouch(const tp::TouchPoint* pts, int n) override { gIn->touch(pts, n); }
  void onKey(int mods, int vk) override { gIn->key(mods, vk); }
  void onButton(int index) override {
    if (index < 0 || index >= 5) return;
    tp::Slot s;
    {
      std::lock_guard<std::mutex> l(gProfMu);
      s = gProfiles.list[0].slots[index];
    }
    if (s.vk) gIn->key(s.mods, s.vk);
  }
  void onStateChanged() override {
    dispatch_async(dispatch_get_main_queue(), ^{
      [gApp refresh];
    });
  }
  void onPairingRequest(const std::string& d, const std::string& c) override {
    NSString *dev = NS(d), *code = NS(c);
    dispatch_async(dispatch_get_main_queue(), ^{
      [gApp showPairing:dev code:code];
    });
  }
  void onPairingClosed() override {
    dispatch_async(dispatch_get_main_queue(), ^{
      [gApp closePairing];
    });
  }
  void onLowBattery(int pct, const std::string& d) override {
    NSString* t = NS(tp::fmt(S8(str::notif_battery_title), {{"n", std::to_string(pct)}}));
    NSString* b = NS(tp::fmt(S8(str::notif_battery_body), {{"device", d}}));
    dispatch_async(dispatch_get_main_queue(), ^{
      [gApp lowBattery:t body:b];
    });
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
static MacPlatform gPlatform;

@implementation SlateApp

// ---------------------------------------------------------------- appearance

- (void)applyAppearance {
  std::string a;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    a = gSet.appearance;
  }
  if (a == "light") NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
  else if (a == "dark") NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  else NSApp.appearance = nil;  // follow the system
}

// ---------------------------------------------------------------- main window

- (void)buildWindow {
  NSStackView* box = [[NSStackView alloc] init];
  box.orientation = NSUserInterfaceLayoutOrientationVertical;
  box.alignment = NSLayoutAttributeLeading;
  box.spacing = 10;
  box.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
  [box.widthAnchor constraintEqualToConstant:480].active = YES;

  // Status: a coloured dot, a title and a detail line.
  self.statusDot = [[NSView alloc] init];
  self.statusDot.wantsLayer = YES;
  self.statusDot.layer.cornerRadius = 5;
  [self.statusDot.widthAnchor constraintEqualToConstant:10].active = YES;
  [self.statusDot.heightAnchor constraintEqualToConstant:10].active = YES;
  self.statusTitle = label(@"", 15, NSFontWeightSemibold, NSColor.labelColor);
  NSStackView* head = [NSStackView stackViewWithViews:@[ self.statusDot, self.statusTitle ]];
  head.orientation = NSUserInterfaceLayoutOrientationHorizontal;
  head.alignment = NSLayoutAttributeCenterY;
  head.spacing = 8;
  [box addArrangedSubview:head];
  self.statusDetail = label(@"", 12.5, NSFontWeightRegular, NSColor.secondaryLabelColor);
  [box addArrangedSubview:self.statusDetail];
  fullWidth(box, self.statusDetail);
  self.accessButton = [NSButton buttonWithTitle:S(str::mac_btn_access) target:self action:@selector(openAccessibility:)];
  [box addArrangedSubview:self.accessButton];

  self.address = label(@"", 12.5, NSFontWeightRegular, NSColor.secondaryLabelColor);
  self.address.selectable = YES;
  [box addArrangedSubview:self.address];
  fullWidth(box, self.address);
  [box setCustomSpacing:18 afterView:self.address];

  [box addArrangedSubview:section(S(str::win_monitor_section))];
  self.monitorPopup = [[NSPopUpButton alloc] init];
  self.monitorPopup.target = self;
  self.monitorPopup.action = @selector(monitorChanged:);
  [self fillMonitors];
  [box addArrangedSubview:self.monitorPopup];
  fullWidth(box, self.monitorPopup);
  NSTextField* gnote = label(S(str::mac_gestures_note), 12, NSFontWeightRegular, NSColor.tertiaryLabelColor);
  [box addArrangedSubview:gnote];
  fullWidth(box, gnote);
  [box setCustomSpacing:18 afterView:gnote];

  bool wifi, usb;
  std::string lang, appearance;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    wifi = gSet.wifi, usb = gSet.usb, lang = gSet.lang, appearance = gSet.appearance;
  }
  NSSwitch* sStart = [[NSSwitch alloc] init];
  sStart.state = getStartup() ? NSControlStateValueOn : NSControlStateValueOff;
  sStart.target = self;
  sStart.action = @selector(startupChanged:);
  NSSwitch* sWifi = [[NSSwitch alloc] init];
  sWifi.state = wifi ? NSControlStateValueOn : NSControlStateValueOff;
  sWifi.target = self;
  sWifi.action = @selector(wifiChanged:);
  NSSwitch* sUsb = [[NSSwitch alloc] init];
  sUsb.state = usb ? NSControlStateValueOn : NSControlStateValueOff;
  sUsb.target = self;
  sUsb.action = @selector(usbChanged:);

  NSPopUpButton* langPop = [[NSPopUpButton alloc] init];
  [langPop addItemWithTitle:S(str::win_language_system)];
  NSInteger active = 0;
  for (int i = 0; i < str::kLocaleCount; i++) {
    [langPop addItemWithTitle:NS(str::kNativeNames[i])];
    if (lang == str::kLocales[i]) active = i + 1;
  }
  [langPop selectItemAtIndex:active];
  langPop.target = self;
  langPop.action = @selector(languageChanged:);

  NSPopUpButton* look = [[NSPopUpButton alloc] init];
  [look addItemsWithTitles:@[ S(str::set_appearance_system), S(str::set_appearance_light), S(str::set_appearance_dark) ]];
  [look selectItemAtIndex:appearance == "light" ? 1 : appearance == "dark" ? 2 : 0];
  look.target = self;
  look.action = @selector(appearanceChanged:);

  for (NSStackView* r in @[ row(S(str::linux_toggle_startup), sStart), row(S(str::win_toggle_wifi), sWifi), row(S(str::win_toggle_usb), sUsb),
                             row(S(str::win_language_label), langPop), row(S(str::set_appearance_label), look) ]) {
    [box addArrangedSubview:r];
    fullWidth(box, r);
  }

  NSButton* b1 = [NSButton buttonWithTitle:S(str::win_btn_paired) target:self action:@selector(showPaired:)];
  NSButton* b2 = [NSButton buttonWithTitle:S(str::win_btn_log) target:self action:@selector(showLog:)];
  NSButton* b3 = [NSButton buttonWithTitle:S(str::web_btn) target:self action:@selector(showWeb:)];
  NSButton* b4 = [NSButton buttonWithTitle:S(str::win_btn_about) target:self action:@selector(showAbout:)];
  NSStackView* buttons = [NSStackView stackViewWithViews:@[ b1, b2, b3, b4 ]];
  buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
  buttons.distribution = NSStackViewDistributionFillEqually;
  buttons.spacing = 8;
  [box setCustomSpacing:18 afterView:box.arrangedSubviews.lastObject];
  [box addArrangedSubview:buttons];
  fullWidth(box, buttons);
  [box setCustomSpacing:18 afterView:buttons];

  NSTextField* beta = label(S(str::mac_beta_note), 12, NSFontWeightRegular, NSColor.tertiaryLabelColor);
  [box addArrangedSubview:beta];
  fullWidth(box, beta);
  NSTextField* foot = label(NS(tp::fmt(S8(str::win_footer_version), {{"version", kVersion}})), 12, NSFontWeightRegular, NSColor.tertiaryLabelColor);
  [box addArrangedSubview:foot];

  NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 600)
                                            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
  w.title = S(str::linux_title);
  w.releasedWhenClosed = NO;
  w.delegate = self;
  w.contentView = box;
  [w setContentSize:box.fittingSize];
  [w center];
  self.win = w;
  [self refresh];
}

- (void)fillMonitors {
  auto ms = monitors();
  [self.monitorPopup removeAllItems];
  for (size_t i = 0; i < ms.size(); i++) {
    std::string name = ms[i].name.substr(0, ms[i].name.find('|'));
    std::string px = ms[i].name.substr(ms[i].name.find('|') + 1);
    std::string w = px.substr(0, px.find('x')), h = px.substr(px.find('x') + 1);
    std::string t = tp::fmt(S8(ms[i].primary ? str::tray_menu_monitor_item_main : str::tray_menu_monitor_item),
                            {{"n", std::to_string(i + 1)}, {"w", w}, {"h", h}});
    if (!name.empty()) t += " · " + name;
    [self.monitorPopup addItemWithTitle:NS(t)];
  }
  int sel;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    sel = gSet.monitor < (int)ms.size() ? gSet.monitor : 0;
  }
  [self.monitorPopup selectItemAtIndex:sel];
}

- (void)refresh {
  tp::Status st = gServer ? gServer->status() : tp::Status();
  gAllowed = tp::MacInput::allowed(false);
  NSString *title = @"", *detail = @"";
  NSColor* dot = NSColor.systemGrayColor;
  std::string net = S8(st.usb ? str::net_usb : str::net_wifi);
  if (!gAllowed) {
    title = S(str::win_status_waiting);
    detail = S(str::mac_err_access);
    dot = NSColor.systemRedColor;
  } else if (st.connected && st.nodata) {
    title = S(str::win_status_nodata);
    dot = NSColor.systemOrangeColor;
  } else if (st.connected) {
    title = S(st.background ? str::win_status_background : str::win_status_connected);
    detail = NS(tp::fmt(S8(st.charging ? str::win_status_connected_detail_charging : str::win_status_connected_detail),
                        {{"device", st.device}, {"net", net}, {"ms", st.rttMs >= 0 ? std::to_string(std::max(1, st.rttMs / 2)) : "–"},
                         {"n", st.battery >= 0 ? std::to_string(st.battery) : "–"}}));
    dot = NSColor.systemGreenColor;
  } else if (st.reconnecting) {
    title = S(st.nodata ? str::win_status_nodata : str::win_status_reconnecting);
    dot = NSColor.systemOrangeColor;
  } else {
    title = S(str::win_status_waiting);
    detail = S(str::win_status_waiting_detail);
    if (st.error == "err.port") detail = NS(tp::fmt(S8(str::err_port), {{"port", std::to_string(st.errorPort)}})), dot = NSColor.systemRedColor;
    else if (st.error == "err.adbmissing") detail = S(str::err_adbmissing), dot = NSColor.systemRedColor;
  }
  if (self.win) {
    self.statusTitle.stringValue = title;
    self.statusDetail.stringValue = detail;
    self.statusDetail.hidden = detail.length == 0;
    self.statusDot.layer.backgroundColor = dot.CGColor;
    self.accessButton.hidden = gAllowed;
    auto ips = localAddresses();
    std::string joined;
    for (size_t i = 0; i < ips.size() && i < 3; i++) joined += (i ? "  ·  " : "") + ips[i];
    self.address.stringValue = ips.empty() ? @"" : NS(tp::fmt(S8(str::win_address), {{"ip", joined}}));
  }
  std::string tip = st.connected ? tp::fmt(S8(str::tray_tip_connected), {{"net", net}}) : st.reconnecting ? S8(str::tray_tip_reconnecting) : S8(str::tray_tip_waiting);
  self.item.button.toolTip = NS(tip);
  self.statusLine.title = NS(tip);
}

- (void)openAccessibility:(id)sender {
  tp::MacInput::allowed(true);
  [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}

- (void)monitorChanged:(NSPopUpButton*)p {
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.monitor = (int)p.indexOfSelectedItem;
    gSet.save();
  }
  applyMonitor();
}

- (void)startupChanged:(NSSwitch*)s {
  setStartup(s.state == NSControlStateValueOn);
}

- (void)wifiChanged:(NSSwitch*)s {
  std::lock_guard<std::mutex> l(gSetMu);
  gSet.wifi = s.state == NSControlStateValueOn;
  gSet.save();
  gServer->setWifiAllowed(gSet.wifi);
}

- (void)usbChanged:(NSSwitch*)s {
  std::lock_guard<std::mutex> l(gSetMu);
  gSet.usb = s.state == NSControlStateValueOn;
  gSet.save();
  gServer->setUsbAllowed(gSet.usb);
  gAdb.setEnabled(gSet.usb);
}

- (void)languageChanged:(NSPopUpButton*)p {
  NSInteger i = p.indexOfSelectedItem;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    gSet.lang = i <= 0 ? "" : str::kLocales[i - 1];
    gSet.save();
    gLang = i <= 0 ? systemLang() : (int)i - 1;
  }
  // Rebuild everything in the new language.
  NSRect frame = self.win.frame;
  for (NSWindow* w in @[ self.logWin ?: (id)NSNull.null, self.aboutWin ?: (id)NSNull.null, self.pairedWin ?: (id)NSNull.null,
                         self.webWin ?: (id)NSNull.null ])
    if ([w isKindOfClass:NSWindow.class]) [w close];
  self.logWin = self.aboutWin = self.pairedWin = self.webWin = nil;
  self.logView = nil;
  [self.win orderOut:nil];
  [self buildWindow];
  [self.win setFrameTopLeftPoint:NSMakePoint(frame.origin.x, NSMaxY(frame))];
  [self buildMenu];
  [self showMain:nil];
}

- (void)appearanceChanged:(NSPopUpButton*)p {
  {
    std::lock_guard<std::mutex> l(gSetMu);
    NSInteger i = p.indexOfSelectedItem;
    gSet.appearance = i == 1 ? "light" : i == 2 ? "dark" : "system";
    gSet.save();
  }
  [self applyAppearance];
}

- (void)showMain:(id)sender {
  [NSApp activateIgnoringOtherApps:YES];
  [self.win makeKeyAndOrderFront:nil];
}

// ---------------------------------------------------------------- menu bar

- (void)buildMenu {
  NSMenu* m = [[NSMenu alloc] init];
  self.statusLine = [[NSMenuItem alloc] initWithTitle:@"" action:nil keyEquivalent:@""];
  self.statusLine.enabled = NO;
  [m addItem:self.statusLine];
  [m addItem:[NSMenuItem separatorItem]];
  NSMenuItem* open = [m addItemWithTitle:S(str::tray_menu_open) action:@selector(showMain:) keyEquivalent:@""];
  open.target = self;
  NSMenuItem* web = [m addItemWithTitle:S(str::web_btn) action:@selector(showWeb:) keyEquivalent:@""];
  web.target = self;
  [m addItem:[NSMenuItem separatorItem]];
  NSMenuItem* quit = [m addItemWithTitle:S(str::tray_menu_quit) action:@selector(quit:) keyEquivalent:@"q"];
  quit.target = self;
  self.item.menu = m;
  [self refresh];
}

- (void)quit:(id)sender {
  gServer->stop();
  gAdb.stop();
  gMapper.release();
  gIn->release();
  [NSApp terminate:nil];
}

// ---------------------------------------------------------------- pairing

// The prompt runs its own modal loop. It is started from a run-loop perform (not from inside a dispatch
// block), so status updates and "pairing closed" from the network thread keep arriving while it is open.
- (void)showPairing:(NSString*)device code:(NSString*)code {
  if (self.pairingOpen) [NSApp abortModal];
  [self performSelector:@selector(runPairing:) withObject:@[ device, code ] afterDelay:0 inModes:@[ NSRunLoopCommonModes ]];
}

- (void)runPairing:(NSArray*)args {
  NSString *device = args[0], *code = args[1];
  std::string c = code.UTF8String;
  if (c.size() == 6) c = c.substr(0, 3) + " " + c.substr(3);
  NSAlert* a = [[NSAlert alloc] init];
  a.messageText = NS(tp::fmt(S8(str::pcpair_title), {{"device", device.UTF8String}}));
  a.informativeText = NS(S8(str::pcpair_body) + "\n\n" + tp::fmt(S8(str::pcpair_code), {{"code", c}}));
  [a addButtonWithTitle:S(str::pcpair_btn_confirm)];
  [a addButtonWithTitle:S(str::pcpair_btn_decline)];
  a.window.level = NSFloatingWindowLevel;
  [NSApp activateIgnoringOtherApps:YES];
  self.pairingOpen = YES;
  NSModalResponse r = [a runModal];
  self.pairingOpen = NO;
  if (r == NSAlertFirstButtonReturn) gServer->answerPairing(true);
  else if (r == NSAlertSecondButtonReturn) gServer->answerPairing(false);
}

- (void)closePairing {
  if (self.pairingOpen) [NSApp abortModal];
}

- (void)lowBattery:(NSString*)title body:(NSString*)body {
  UNMutableNotificationContent* c = [[UNMutableNotificationContent alloc] init];
  c.title = title;
  c.body = body;
  UNNotificationRequest* r = [UNNotificationRequest requestWithIdentifier:@"battery" content:c trigger:nil];
  [[UNUserNotificationCenter currentNotificationCenter] addNotificationRequest:r withCompletionHandler:nil];
}

// ---------------------------------------------------------------- small windows

- (NSWindow*)panel:(NSString*)title content:(NSView*)v {
  NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 300)
                                            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
  w.title = title;
  w.releasedWhenClosed = NO;
  w.contentView = v;
  [w setContentSize:v.fittingSize];
  [w center];
  return w;
}

- (void)showLog:(id)sender {
  if (!self.logWin) {
    NSScrollView* sv = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 720, 420)];
    sv.hasVerticalScroller = YES;
    sv.borderType = NSBezelBorder;
    self.logView = [[NSTextView alloc] initWithFrame:sv.bounds];
    self.logView.editable = NO;
    self.logView.font = [NSFont monospacedSystemFontOfSize:11.5 weight:NSFontWeightRegular];
    self.logView.autoresizingMask = NSViewWidthSizable;
    self.logView.verticallyResizable = YES;
    self.logView.horizontallyResizable = NO;
    self.logView.maxSize = NSMakeSize(FLT_MAX, FLT_MAX);
    self.logView.textContainer.containerSize = NSMakeSize(sv.contentSize.width, FLT_MAX);
    self.logView.textContainer.widthTracksTextView = YES;
    sv.documentView = self.logView;
    [sv.widthAnchor constraintEqualToConstant:720].active = YES;
    [sv.heightAnchor constraintEqualToConstant:420].active = YES;
    NSButton* copy = [NSButton buttonWithTitle:S(str::log_copy) target:self action:@selector(copyLog:)];
    NSButton* clear = [NSButton buttonWithTitle:S(str::log_clear) target:self action:@selector(clearLog:)];
    NSStackView* btns = [NSStackView stackViewWithViews:@[ copy, clear ]];
    btns.spacing = 8;
    NSStackView* box = [NSStackView stackViewWithViews:@[ sv, btns ]];
    box.orientation = NSUserInterfaceLayoutOrientationVertical;
    box.alignment = NSLayoutAttributeTrailing;
    box.spacing = 12;
    box.edgeInsets = NSEdgeInsetsMake(16, 16, 16, 16);
    self.logWin = [self panel:S(str::log_title) content:box];
  }
  [self fillLog];
  [NSApp activateIgnoringOtherApps:YES];
  [self.logWin makeKeyAndOrderFront:nil];
}

- (void)fillLog {
  if (!self.logView) return;
  std::string t;
  for (auto& l : tp::Log::get().snapshot())
    t += l.source.empty() ? l.text + "\n" : l.time + "  " + S8(l.source == "Tablet" ? str::log_source_tablet : str::log_source_pc) + "  " + l.text + "\n";
  if (t.empty()) t = S8(str::log_empty);
  self.logView.string = NS(t);
  [self.logView scrollToEndOfDocument:nil];
}

- (void)copyLog:(id)sender {
  [[NSPasteboard generalPasteboard] clearContents];
  [[NSPasteboard generalPasteboard] setString:NS(tp::Log::get().asText()) forType:NSPasteboardTypeString];
}

- (void)clearLog:(id)sender {
  tp::Log::get().clear();
  [self fillLog];
}

- (void)showAbout:(id)sender {
  if (!self.aboutWin) {
    NSStackView* box = [[NSStackView alloc] init];
    box.orientation = NSUserInterfaceLayoutOrientationVertical;
    box.alignment = NSLayoutAttributeLeading;
    box.spacing = 10;
    box.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    [box.widthAnchor constraintEqualToConstant:520].active = YES;
    NSImageView* icon = [NSImageView imageViewWithImage:NSApp.applicationIconImage];
    [icon.widthAnchor constraintEqualToConstant:64].active = YES;
    [icon.heightAnchor constraintEqualToConstant:64].active = YES;
    NSStackView* names = [NSStackView stackViewWithViews:@[
      label(@"Slate", 20, NSFontWeightBold, NSColor.labelColor), label(S(str::about_tagline), 13, NSFontWeightRegular, NSColor.labelColor),
      label(NS(tp::fmt(S8(str::about_version), {{"version", kVersion}}) + " · made by Sam"), 11, NSFontWeightRegular, NSColor.secondaryLabelColor)
    ]];
    names.orientation = NSUserInterfaceLayoutOrientationVertical;
    names.alignment = NSLayoutAttributeLeading;
    names.spacing = 2;
    NSStackView* head = [NSStackView stackViewWithViews:@[ icon, names ]];
    head.spacing = 14;
    head.alignment = NSLayoutAttributeCenterY;
    [box addArrangedSubview:head];
    NSButton* link = [NSButton buttonWithTitle:@"bigdamnhero6.itch.io/slate-tablet" target:self action:@selector(openPage:)];
    link.bordered = NO;
    link.attributedTitle = [[NSAttributedString alloc] initWithString:@"bigdamnhero6.itch.io/slate-tablet"
                                                           attributes:@{NSForegroundColorAttributeName : NSColor.linkColor,
                                                                        NSFontAttributeName : [NSFont systemFontOfSize:13]}];
    [box addArrangedSubview:link];
    // The About text, justified.
    NSTextField* desc = label(S(str::about_description), 13, NSFontWeightRegular, NSColor.labelColor);
    desc.alignment = NSTextAlignmentJustified;
    [box addArrangedSubview:desc];
    fullWidth(box, desc);
    std::string body = S8(str::about_license) + "\n" + S8(str::about_update_check) + " — " + S8(str::about_update_soon) + "\n\n" +
                       S8(str::about_credits) + "\n" + S8(str::about_credit_fonts) + "\n" + S8(str::about_credit_icons) + "\n" +
                       S8(str::about_credit_adb);
    NSTextField* b = label(NS(body), 12, NSFontWeightRegular, NSColor.secondaryLabelColor);
    b.selectable = YES;
    [box addArrangedSubview:b];
    fullWidth(box, b);
    NSButton* lic = [NSButton buttonWithTitle:@"Licenses" target:self action:@selector(openLicenses:)];
    [box addArrangedSubview:lic];
    self.aboutWin = [self panel:S(str::about_title) content:box];
  }
  [NSApp activateIgnoringOtherApps:YES];
  [self.aboutWin makeKeyAndOrderFront:nil];
}

- (void)openPage:(id)sender {
  [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:kPageUrl]];
}

- (void)openLicenses:(id)sender {
  [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:resourcePath(@"licenses")]];
}

- (void)showPaired:(id)sender {
  [self.pairedWin close];
  NSStackView* box = [[NSStackView alloc] init];
  box.orientation = NSUserInterfaceLayoutOrientationVertical;
  box.alignment = NSLayoutAttributeLeading;
  box.spacing = 10;
  box.edgeInsets = NSEdgeInsetsMake(18, 18, 18, 18);
  [box.widthAnchor constraintEqualToConstant:420].active = YES;
  auto list = gServer->paired();
  if (list.empty()) [box addArrangedSubview:label(S(str::paired_empty), 13, NSFontWeightRegular, NSColor.secondaryLabelColor)];
  for (auto& t : list) {
    NSTextField* name = label(NS(t.name), 13, NSFontWeightMedium, NSColor.labelColor);
    NSTextField* when = label(NS(tp::fmt(S8(str::paired_row_detail), {{"date", t.date}})), 12, NSFontWeightRegular, NSColor.secondaryLabelColor);
    NSStackView* text = [NSStackView stackViewWithViews:@[ name, when ]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 2;
    NSButton* rm = [NSButton buttonWithTitle:S(str::paired_btn_remove) target:self action:@selector(removePaired:)];
    rm.identifier = NS(t.id);
    [text setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [rm setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView* r = [NSStackView stackViewWithViews:@[ text, rm ]];
    r.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    r.alignment = NSLayoutAttributeCenterY;
    r.spacing = 12;
    [box addArrangedSubview:r];
    fullWidth(box, r);
  }
  self.pairedWin = [self panel:S(str::paired_title) content:box];
  [NSApp activateIgnoringOtherApps:YES];
  [self.pairedWin makeKeyAndOrderFront:nil];
}

- (void)removePaired:(NSButton*)b {
  gServer->removePaired(b.identifier.UTF8String);
  [self showPaired:nil];
}

// ---------------------------------------------------------------- iPad (web) window

- (void)showWeb:(id)sender {
  [self.webWin close];
  NSStackView* box = [[NSStackView alloc] init];
  box.orientation = NSUserInterfaceLayoutOrientationVertical;
  box.alignment = NSLayoutAttributeLeading;
  box.spacing = 12;
  box.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
  [box.widthAnchor constraintEqualToConstant:440].active = YES;
  bool wifi;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    wifi = gSet.wifi;
  }
  auto ips = localAddresses();
  NSTextField* s1 = label(NS("1.  " + S8(str::web_step1)), 13, NSFontWeightRegular, NSColor.labelColor);
  [box addArrangedSubview:s1];
  fullWidth(box, s1);
  if (!wifi || ips.empty()) {
    NSTextField* warn = label(S(!wifi ? str::web_wifioff : str::web_noaddress), 13, NSFontWeightMedium, NSColor.systemRedColor);
    [box addArrangedSubview:warn];
    fullWidth(box, warn);
  } else {
    std::string url = "http://" + ips[0] + ":" + std::to_string(tp::kTcpPort) + "/";
    NSTextField* s2 = label(NS("2.  " + S8(str::web_step2)), 13, NSFontWeightRegular, NSColor.labelColor);
    [box addArrangedSubview:s2];
    fullWidth(box, s2);
    NSTextField* u = label(NS(url), 22, NSFontWeightSemibold, NSColor.labelColor);
    u.selectable = YES;
    [box addArrangedSubview:u];
    [box setCustomSpacing:16 afterView:u];
    NSTextField* s3 = label(NS("3.  " + S8(str::web_step3)), 13, NSFontWeightRegular, NSColor.labelColor);
    [box addArrangedSubview:s3];
    fullWidth(box, s3);
  }
  NSTextField* note = label(S(str::web_note), 12, NSFontWeightRegular, NSColor.secondaryLabelColor);
  [box addArrangedSubview:note];
  fullWidth(box, note);
  self.webWin = [self panel:S(str::web_title) content:box];
  [NSApp activateIgnoringOtherApps:YES];
  [self.webWin makeKeyAndOrderFront:nil];
}

// ---------------------------------------------------------------- start

- (void)applicationDidFinishLaunching:(NSNotification*)n {
  [self applyAppearance];
  gIn = new tp::MacInput();
  gAllowed = tp::MacInput::allowed(true);  // asks once, the first time
  if (!gAllowed) tp::Log::get().pc("Accessibility permission is off; the pen can't move until it's turned on");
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
  std::string host = "Mac";
  CFStringRef cn = SCDynamicStoreCopyComputerName(nullptr, nullptr);
  if (cn) {
    host = ((__bridge NSString*)cn).UTF8String ?: "Mac";
    CFRelease(cn);
  }
  gServer->start(host, "mac");
  bool usb;
  {
    std::lock_guard<std::mutex> l(gSetMu);
    usb = gSet.usb;
  }
  gAdb.setEnabled(usb);
  std::string adb = resourcePath(@"adb/adb").UTF8String;
  removexattr(adb.c_str(), "com.apple.quarantine", 0);  // it came inside Slate's own download
  gAdb.start(adb);
  if (gAdb.missing()) gServer->setError("err.adbmissing");

  self.item = [[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength];
  NSImage* img = [NSImage imageNamed:@"menubar"];
  img.template = YES;
  self.item.button.image = img;
  [self buildMenu];
  [self buildWindow];
  tp::Log::get().onChange = [] {
    dispatch_async(dispatch_get_main_queue(), ^{
      [gApp fillLog];
    });
  };
  [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidChangeScreenParametersNotification
                                                    object:nil
                                                     queue:[NSOperationQueue mainQueue]
                                                usingBlock:^(NSNotification* note) {
                                                  applyMonitor();
                                                  [self fillMonitors];
                                                }];
  NSTimer* t = [NSTimer timerWithTimeInterval:1.0 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
  [[NSRunLoop mainRunLoop] addTimer:t forMode:NSRunLoopCommonModes];
  [[UNUserNotificationCenter currentNotificationCenter] requestAuthorizationWithOptions:UNAuthorizationOptionAlert
                                                                      completionHandler:^(BOOL granted, NSError* e){
                                                                      }];
  if (!self.trayOnly) [self showMain:nil];
}

- (void)tick:(NSTimer*)t {
  [self refresh];
}

// Opening Slate again (Finder, Dock, Spotlight) shows the window.
- (BOOL)applicationShouldHandleReopen:(NSApplication*)app hasVisibleWindows:(BOOL)visible {
  [self showMain:nil];
  return NO;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
  return NO;  // keep running in the menu bar
}

- (void)applicationWillTerminate:(NSNotification*)n {
  if (gServer) gServer->stop();
  gAdb.stop();
  gMapper.release();
  if (gIn) gIn->release();
}

@end

// If the app crashes, note it in the log before it closes.
static void onCrash(int sig) {
  char line[96];
  snprintf(line, sizeof line, "Crashed: signal %d (%s)", sig, strsignal(sig));
  tp::Log::get().crash(line);
  signal(sig, SIG_DFL);
  raise(sig);
}

int main(int argc, char** argv) {
  @autoreleasepool {
    bool tray = false;
    for (int i = 1; i < argc; i++) if (strcmp(argv[i], "--tray") == 0) tray = true;
    signal(SIGPIPE, SIG_IGN);  // a tablet dropping the link must not close the app
    mkdir(configDir().c_str(), 0700);
    tp::Log::get().setFile(configDir() + "/log.txt", std::string("Slate ") + kVersion + " (Mac beta)");
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) signal(sig, onCrash);
    tp::Log::get().pc(std::string("Slate ") + kVersion + " (Mac beta) started");
    gSet.load();
    gLang = systemLang();
    for (int i = 0; i < str::kLocaleCount; i++) if (gSet.lang == str::kLocales[i]) gLang = i;
    {
      std::string pp = configDir() + "/profiles.txt";
      if (!gProfiles.load(pp)) gProfiles.save(pp);  // Global defaults: undo / redo
    }
    gMapper.sendKey = [](int mods, int vk, bool down) { gIn->keyEdge(mods, vk, down); };
    NSApplication* app = [NSApplication sharedApplication];
    gApp = [[SlateApp alloc] init];
    gApp.trayOnly = tray;
    app.delegate = gApp;
    [app setActivationPolicy:NSApplicationActivationPolicyAccessory];  // menu bar app, no Dock icon
    [app run];
  }
  return 0;
}
