<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/banner-dark.png">
    <img src="docs/images/banner-light.png" alt="Slate: a simpler way to draw" width="760">
  </picture>
</p>

<p align="center">
  <a href="https://bigdamnhero6.itch.io/slate-tablet"><b>Download on itch.io</b></a> ·
  Free and open source · GPL-3.0 · Made by Sam
</p>

<p align="center">
  <img src="docs/images/tablet.jpg" alt="Drawing on a Galaxy Tab S6 Lite with Slate" width="760">
</p>

Most apps turn your Android tablet into a second screen for drawing. Slate does the opposite. It turns your Android tablet into a screenless drawing tablet for your PC.

As much as I appreciate display tablets, I often prefer drawing on a screenless one. Long drawing sessions on my Android tablet were causing back pain, and I found it more comfortable to draw while looking directly at my monitor.

Rather than buying a separate drawing tablet, I built Slate to make use of the tablet I already owned. It's free, open source, and made for anyone who prefers drawing this way.

**New to Slate?** The [user guide (PDF)](docs/Slate-User-Guide.pdf) walks you through setup, connecting and every setting. It also comes with the app: press **Help** in the main window or tray menu.

## What it does

- Use your Android tablet like a regular drawing tablet. Draw on it while looking at your PC monitor, just like you would with a Wacom or XP-Pen.
- Map your pen to your entire screen, with support for multiple monitors, or to just part of it, like your canvas. Drag a box or click a window, and each drawing app can have its own area.
- Pressure sensitivity, pen hover, and palm rejection.
- Adjust your pressure curve for individual drawing apps.
- Customize your pen's side button for right-click, eraser, shortcuts, or disable it entirely.
- Set up to five shortcut buttons on your tablet, with different shortcuts for different drawing apps.
- Pinch to zoom, rotate, and pan using two fingers when you're not using the pen.
- Connect over Wi-Fi or USB. No internet connection needed for USB.
- Light and dark themes that follow your system settings.
- Available in 10 languages: English, Spanish, Brazilian Portuguese, French, Japanese, Simplified Chinese, Korean, Russian, German, and Italian.

<p align="center">
  <img src="docs/images/main-window.png" alt="Slate's main window on Windows" width="380">
  &nbsp;
  <img src="docs/images/app-profiles.png" alt="Per-app pen settings and shortcut buttons" width="440">
</p>

<p align="center">
  <img src="docs/images/pen-settings-desktop.jpg" alt="Pressure curve editor" width="760">
</p>

## What you need

**Android**

- Android 8 or later.
- A tablet with a compatible stylus for pressure sensitivity and hover.
- Tablets without a stylus can still use finger input, but without pressure sensitivity.

Slate was developed and tested on a Samsung Galaxy Tab S6 Lite with an S Pen. Other tablets may behave differently depending on their stylus support.

**Windows**

- Windows 10 (October 2018 Update) or later.

**Linux**

- Linux support is currently in beta. Pen input works, but individual app profiles are only available on Windows for now. Custom pen areas work on Linux too; clicking a window to pick it needs an X11 session (on Wayland, drag a box).

**Mac**

- There's no ready-made Mac download yet. An experimental, untested Mac version is in this repository; see [Building the Mac app](#building-the-mac-app-experimental-untested) if you'd like to try it.

## Getting started

1. Download and install Slate on your PC from [itch.io](https://bigdamnhero6.itch.io/slate-tablet).
2. Install the Android APK on your tablet.
3. Open Slate on both devices.

**To connect over Wi-Fi**

Make sure both devices are on the same network. Select your PC from the list on your tablet, then confirm the matching 6 digit pairing code.

**To connect over USB**

Enable USB debugging in your tablet's Developer options, connect it to your PC with a USB cable, and approve the connection if Android asks.

Slate should connect automatically once everything is set up.

## A few things worth knowing

**Windows security warning**

Slate isn't code-signed, so Windows may show a "Windows protected your PC" warning when you install it. If you'd rather not take my word for it (fair enough), you can scan the installer with VirusTotal or inspect the source code here and build it yourself.

**Installing the Android app**

Since the APK isn't distributed through Google Play, Android may ask you to allow installation from your browser or file manager.

**Can't find your PC?**

Make sure both devices are connected to the same Wi-Fi network. On Windows, check that Slate is allowed through the firewall on private networks. You can also connect manually using "Enter PC address" on your tablet.

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/faq-dark.png">
    <img src="docs/images/faq-light.png" alt="FAQ" width="520">
  </picture>
</p>

**Is Slate really free?**

Yes. No ads, no accounts, no trial, no paid version. It's free and open source under the GNU GPL 3.0.

**Does it need an internet connection? Does it collect any data?**

No. Slate talks directly between your tablet and your PC over your own Wi-Fi network or a USB cable. There's no tracking or analytics.

The only time Slate goes online is the update check. When the app starts, it looks at Slate's itch.io page and the `VERSION` file on GitHub to see if there's a newer version. Nothing about you is sent, and it never downloads or installs anything by itself. If there's an update, it tells you and links to the itch.io page. You can turn this off in About.

**Can the pen use just part of the screen?**

Yes. In the main window, choose Custom area, then drag a box over the part of the screen you want, like your canvas, or click a window to use all of it. The tablet takes the same shape. In Pen settings, each app can have its own area under Pen area. You can also set a tablet button to Switch area, which flips between your custom area and the whole monitor while you draw. If you move or resize the window later, choose the area again.

**Which drawing apps does it work with?**

Any app that supports pen input through Windows Ink, which covers most modern drawing apps: Photoshop, Krita, Clip Studio Paint, Affinity, MediBang, and others. In some apps you may need to switch the tablet setting to Windows Ink:

- **Krita:** Settings › Configure Krita › Tablet settings › Windows 8+ Pointer Input.
- **Clip Studio Paint:** File › Preferences › Tablet › Use TabletPC.

Apps that only support the older Wintab system won't get pressure.

**Does it work with any Android tablet?**

Any tablet running Android 8 or later should connect. Pressure and hover depend on your tablet's stylus. Active styluses like the Samsung S Pen work best. Basic capacitive styluses and fingers can still draw, just without pressure. I've only tested Slate on a Galaxy Tab S6 Lite, so if you try it on something else, I'd love to hear how it goes.

**Can I use my phone instead of a tablet?**

Yes, but the small screen makes for a tiny drawing area. It works best on tablets.

**Is there any lag?**

Over USB, it's very low. Over Wi-Fi, it depends on your network. On a decent home network it feels close to a regular drawing tablet, but a busy or weak network will add some delay. If it feels laggy, try USB.

**Does my tablet's screen stay on while drawing?**

Yes. Slate keeps the screen on, and you can dim it while drawing to save battery.

**Why do I need USB debugging for a USB connection?**

That's how Android lets a PC talk to an app over a USB cable. Slate only uses it to connect to its own app. If you'd rather not turn it on, Wi-Fi works without it.

**Is there a Mac or iPad version?**

There's no ready-made Mac download yet. An experimental version is in this repository if you'd like to build it yourself. An experimental iPad version (a web page the PC app serves, opened in Safari or Chrome) is also in the code, but it hasn't been tested on a real iPad yet.

**Will it be on the Google Play Store?**

No. Slate is only on itch.io, with the source code here on GitHub.

**Was Slate made with AI?**

The code was written with help from AI. I'm an artist and animator, not a programmer, and AI-assisted coding is how I can build tools like this.

There's nothing generative in Slate itself. It doesn't create images, it isn't trained on anyone's artwork, and it doesn't touch what you draw. Slate's job is to carry your pen strokes from your tablet to your PC, nothing more. Every line you draw with it is yours.

As an animator, I'm against generative AI that copies other artists' work or passes generated images off as art. Using AI to help write the code for a free drawing tool is a different thing.

The full source code is right here for anyone to read, check, or build themselves. If AI-assisted code is still a dealbreaker for you, that's completely fair, and there are other tools out there that might suit you better.

## Building from source

### What's in here

| Folder | What it is |
|---|---|
| `android/` | Tablet app (Java, no Gradle). |
| `pc/common/` | Shared PC core: protocol, networking, pairing, safety timers, profiles, pressure curve, generated strings and icons. |
| `pc/windows/` | Windows tray app (C++, Win32, GDI+) and its NSIS installer. |
| `pc/linux/` | Linux tray app, beta (C++, GTK 3, AppIndicator, uinput). |
| `pc/mac/` | Mac menu bar app, beta (Objective-C++, Cocoa, Quartz tablet events). |
| `pc/web/` | The iPad page (HTML + JavaScript), served by the PC apps. |
| `tools/` | Generators: `gen_strings.py` (10 languages), `gen_icons.py` (Tabler icons for Android and PC), `subset_fonts.sh`. Plus the translation sources. |
| `tests/` | Protocol, pressure-curve, profile-store and log tests. |
| `fonts/` | Roboto and Noto Sans JP/SC/KR, subset to the characters the apps use. |
| `third_party/` | Where you put the SDK files and adb before building (not stored here; see below). |
| `PROTOCOL.md` | The wire protocol between tablet and PC. |

### Before building: third-party files

Some files come from other projects and are not stored in this repository. Download them into `third_party/` as described in [`third_party/README.md`](third_party/README.md):

- `android-34/android.jar`: needed for the tablet app.
- `adb-win/`: needed for the Windows installer.
- `adb-linux/adb`: optional for Linux (the system `adb` also works).
- `adb-mac/adb`: for Mac; `pc/mac/build.sh` downloads it by itself.
- `tabler-outline/`: only if you want to regenerate the icons.

All builds below were made on Debian/Ubuntu. Windows builds are cross-compiled from Linux; WSL works.

### Building the tablet app (Android)

```sh
sudo apt install aapt dalvik-exchange zipalign apksigner openjdk-17-jdk-headless
android/build.sh
```

The output is `android/build/Slate.apk`. Install it with `adb install android/build/Slate.apk`.

Without any settings, the script makes a throwaway signing key (`android/debug.keystore`) for your own builds. Android won't install your build over the official itch.io one because the keys differ, so uninstall the official app first.

Official releases are signed with a private key that is never in this repository:

```sh
SLATE_KEYSTORE=/path/to/release.keystore SLATE_KEY_PASS=... SLATE_KEY_ALIAS=... android/build.sh
```

### Building the Windows app

```sh
sudo apt install mingw-w64 nsis
pc/windows/build.sh                                  # pc/windows/build/Slate.exe
makensis pc/windows/installer/installer.nsi          # pc/windows/build/Slate-Setup-1.2.0.exe
```

The installer needs `third_party/adb-win/`. It adds Windows Firewall rules for Slate's ports (TCP 47821, UDP 47820 and 47822) so Wi-Fi works.

### Building the Linux app (beta)

```sh
sudo apt install g++ pkg-config libgtk-3-dev libayatana-appindicator3-dev adb
pc/linux/build.sh                                    # pc/linux/build/slate
sudo pc/linux/setup-uinput.sh                        # once: lets your user create the virtual pen
```

Log out and back in after `setup-uinput.sh` so the group change takes effect.

### Building the Mac app (experimental, untested)

On a Mac with the Xcode Command Line Tools (`xcode-select --install`):

```sh
pc/mac/build.sh                                      # pc/mac/build/Slate.app and Slate-1.2.0-mac.zip
```

The script downloads adb for USB the first time. The app is signed ad hoc (no Apple developer account), so the first time it's opened macOS blocks it: open System Settings › Privacy & Security and click Open Anyway. Slate also needs the Accessibility permission to move the pen.

No Mac? The repository includes a GitHub Actions workflow (`.github/workflows/mac.yml`): open the Actions tab, choose Mac build, then Run workflow, and download the zip from the finished run.

### The iPad page

`pc/web` is packed into the PC apps by `python3 tools/gen_web.py pc/web pc/common/web_gen.h` (run it after changing the page). The PC apps show the address to open under iPad (beta).

### Tests

```sh
cd tests
g++ -std=c++17 -I../pc/common curve_test.cpp ../pc/common/profiles.cpp -o curve_test && ./curve_test
g++ -std=c++17 -I../pc/common store_test.cpp ../pc/common/profiles.cpp -o store_test && ./store_test
g++ -std=c++17 -I../pc/common update_test.cpp ../pc/common/profiles.cpp -o update_test && ./update_test
g++ -std=c++17 -I../pc/common harness.cpp ../pc/common/core.cpp ../pc/common/profiles.cpp -o harness -lpthread
./harness 16 & python3 link_test.py $(hostname -I | awk '{print $1}')
```

`link_test.py` needs your PC's network address (not `127.0.0.1`), just like a real tablet.

### Regenerating strings, icons and fonts

You only need these if you change the texts, icons or characters used.

```sh
python3 tools/gen_strings.py tools/strings-master.md,tools/addendum2-translated.md,tools/addendum3-translated.md,tools/addendum4-translated.md,tools/addendum5-about.md,tools/addendum6-mac-ipad.md,tools/addendum7-area-updates.md android/res pc/common/strings_gen.h pc/web
python3 tools/gen_web.py pc/web pc/common/web_gen.h
python3 tools/gen_icons.py third_party/tabler-outline android/res pc/common/icons_gen.h pc/common/img
FONT_SRC=/path/to/full/fonts tools/subset_fonts.sh
```

## Licence

Slate is licensed under the GNU General Public License v3.0; see [`LICENSE`](LICENSE). Third-party parts are listed in [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt):

- Tabler Icons (MIT)
- Roboto and Noto Sans (SIL Open Font License 1.1)
- adb from Android SDK Platform-Tools (Apache 2.0, shipped with the PC apps, not stored here)

Made by Sam.
