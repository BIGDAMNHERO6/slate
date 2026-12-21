# Tablet Project: translation addendum 2 (pen settings, log, about, idle, background)

## Instructions for ChatGPT

This adds to `tablet-project-localization-master-updated.md`. Please translate every row below into the same 10 locales: **en, es, pt-BR, fr, ja, zh-CN, ko, ru, de, it**. Return the result in the same table format as the master file (ID · context · one column per locale), with a "Removed IDs" list at the end.

Same rules as before:
- Keep `{placeholders}` byte for byte.
- Keep "made by Sam", "GPL-3.0", and licence names (SIL Open Font License, MIT License, Apache License) unchanged.
- Sentence case, short and plain; this is UI for artists.
- ICU plural syntax where shown.
- Rows marked **(caps)** are shown in capital letters by the app. Translate them in normal sentence case; the app converts them.
- Log messages themselves stay in English (they're for troubleshooting). Only the log window's buttons and labels below are translated.

What's new, for context:
- The PC app's **Pen test** window becomes **Pen settings**: a pressure curve with three draggable points (Min, middle, Max) and a Soft–Heavy slider, a drawing **Preview**, and **per-app profiles**. The app switches settings automatically depending on which drawing app is in front.
- The **pen side button** and the **tablet's shortcut buttons** are now set on the PC, per app.
- A **Log** window, an **About** page with credits and an update check, idle dimming, Rotate 180°, running in the background, manual PC address, and a hotspot tip.

## PC app: Pen settings window

| ID | Context | English |
|---|---|---|
| `pset.title` | Window title | Pen settings |
| `pset.global.title` | Heading when "Global" is selected | Global defaults |
| `pset.global.sub` | Under heading (caps) | For all apps without their own settings |
| `pset.app.sub` | Under heading when an app is selected (caps) | Used automatically while {app} is in front |
| `pset.global.tile.a11y` | A11y, the Global tile | Global defaults |
| `pset.tab.pressure` | Tab | Pen pressure |
| `pset.tab.buttons` | Tab | Buttons |
| `pset.reset` | Button, resets the curve | Reset |
| `pset.add` | Button / dialog title | Add app |
| `pset.add.body` | Add app dialog | Its settings start as a copy of Global. |
| `pset.add.empty` | Add app dialog, nothing to add | No other drawing apps are open right now. Open one, then try again. |
| `pset.add.cancel` | Add app dialog button | Cancel |
| `pset.remove` | Right-click menu on an app tile | Remove app |
| `pset.remove.confirm` | Confirm dialog | Remove {app}? It will use Global settings again. |
| `pset.remove.yes` | Confirm button | Remove |
| `pset.remove.no` | Confirm button | Cancel |
| `pset.axis.high` | Graph axis, top | High |
| `pset.axis.output` | Graph axis, middle | Output |
| `pset.axis.low` | Graph axis, bottom | Low |
| `pset.min` | Label at the lower-left point | Min |
| `pset.max` | Label at the upper-right point | Max |
| `pset.curve.a11y` | A11y, the curve graph | Pressure curve. Drag the three points to change it. |
| `pset.feel.soft` | Slider, left end | Soft |
| `pset.feel.pressure` | Slider, middle | Pressure |
| `pset.feel.heavy` | Slider, right end | Heavy |
| `pset.feel.a11y` | A11y, the slider | Pressure feel, from soft to heavy |
| `pset.feel.label.soft` | Label above the sample stroke | Soft pressure |
| `pset.feel.label.medium` | Label above the sample stroke | Medium pressure |
| `pset.feel.label.heavy` | Label above the sample stroke | Heavy pressure |
| `pset.preview` | Label above the drawing area | Preview |
| `pset.pressure` | Next to the drawing area | Pressure {n}% |
| `pset.clear.a11y` | A11y, eraser icon button | Clear preview |
| `pset.penbtn.section` | Section label (caps) | Pen button |
| `pset.penbtn.right` | Option | Right-click |
| `pset.penbtn.eraser` | Option | Eraser (hold) |
| `pset.penbtn.shortcut` | Option | Shortcut |
| `pset.penbtn.off` | Option | Off |
| `pset.penbtn.hold` | Under options when Shortcut is chosen | Hold to send {keys} |
| `pset.penbtn.set` | Button, opens shortcut picker | Change shortcut |
| `pset.buttons.section` | Section label (caps) | Tablet buttons |
| `pset.buttons.note` | Next to section label | Position is set on the tablet |
| `pset.using` | Status line, right end | Using {profile} |

## PC app: main window, tray, status

| ID | Context | English |
|---|---|---|
| `win.btn.pensettings` | Button (replaces "Pen test") | Pen settings |
| `win.btn.log` | Button | Log |
| `win.btn.about` | Button | About |
| `tray.menu.pensettings` | Tray menu (replaces "Pen test") | Pen settings |
| `win.status.background` | Status card, second line, when the tablet app is minimized or locked | Connected · tablet app in background |
| `win.status.nodata` | Status card when the link is up but pen data stopped | Pen data stopped arriving. Reconnecting… |
| `win.address` | Under the status card | This PC's address: {ip} |
| `win.address.a11y` | A11y, copy button next to the address | Copy address |

## PC app: Log window (also reused on the tablet)

| ID | Context | English |
|---|---|---|
| `log.title` | Window / screen title | Log |
| `log.copy` | Button | Copy |
| `log.copied` | Short confirmation after Copy | Copied |
| `log.save` | Button | Save… |
| `log.clear` | Button | Clear |
| `log.empty` | Empty state | Nothing logged yet. |
| `log.source.pc` | Tag in front of PC lines | PC |
| `log.source.tablet` | Tag in front of tablet lines | Tablet |

## About page (PC and tablet)

| ID | Context | English |
|---|---|---|
| `about.title` | Window / screen title | About |
| `about.version` | Under the app name | Version {version} |
| `about.license` | Line under version | Free and open source under GPL-3.0 |
| `about.credits` | Section label (caps) | Credits |
| `about.credit.fonts` | Credit line | Roboto and Noto Sans fonts — SIL Open Font License 1.1 |
| `about.credit.icons` | Credit line | Tabler Icons — MIT License |
| `about.credit.adb` | Credit line (PC only) | Android Debug Bridge (adb) — Apache License 2.0 |
| `about.credit.appicons` | Credit line (PC only) | App icons in Pen settings belong to their makers and are read from apps installed on your PC. |
| `about.licenses` | Link / button | View licenses |
| `about.update.check` | Button | Check for updates |
| `about.update.soon` | Under the button while updates aren't live yet | Available after release |
| `about.update.checking` | While checking | Checking… |
| `about.update.latest` | Result | You're up to date. |
| `about.update.available` | Result | Version {version} is available. |
| `about.update.download` | Button after a new version is found | Download |
| `about.update.failed` | Result | Couldn't check for updates. Try again later. |
| `about.update.auto` | Switch | Check automatically once a week |

## Tablet app: new settings and messages

| ID | Context | English |
|---|---|---|
| `set.idle.label` | Settings label | Dim when idle |
| `set.idle.minutes` | Option, ICU plural | {n, plural, one {# min} other {# min}} |
| `set.idle.never` | Option | Never |
| `set.idle.hint` | Hint | Dims the screen when you haven't used the tablet for a while. Touch it to wake it. It stays connected. |
| `set.rotate.label` | Switch | Rotate 180° |
| `set.rotate.hint` | Hint | Turn the screen around if you prefer to hold the tablet the other way up. |
| `set.about` | Settings row | About |
| `set.log` | Settings row | Log |
| `set.buttons.pcnote` | Settings, Buttons section, replaces the slot list | Shortcuts for these buttons are set per app in the PC app, under Pen settings › Buttons. |
| `bg.title` | One-time dialog | Keep running in the background |
| `bg.body` | One-time dialog | To stay connected when the app is minimized or the screen is locked, allow unrestricted battery use for this app. |
| `bg.open` | Dialog button | Open battery settings |
| `bg.later` | Dialog button | Not now |
| `notif.channel` | Android notification category name | Connection |
| `notif.connected` | Ongoing notification text | Connected to {pc} over {net} |
| `notif.waiting` | Ongoing notification text | Waiting for your PC |
| `notif.disconnect` | Notification button | Disconnect |
| `conn.manual.link` | Connect screen link, under the Wi-Fi list | Enter PC address |
| `conn.manual.title` | Dialog title | Connect by address |
| `conn.manual.label` | Field label | PC address |
| `conn.manual.hint` | Field placeholder | e.g. 192.168.1.24 |
| `conn.manual.help` | Under the field | You'll find it in the PC app window. |
| `conn.manual.connect` | Dialog button | Connect |
| `conn.manual.cancel` | Dialog button | Cancel |
| `conn.wifi.hotspot` | Connect screen, small tip under the Wi-Fi list | No Wi-Fi? Turn on a hotspot on your phone or PC and connect both devices to it. |

## Removed IDs

These are replaced by the rows above. Drop them from the master file:
- `set.penbtn.label`, `set.penbtn.right`, `set.penbtn.eraser`, `set.penbtn.off` (pen button is now set per app on the PC; keep `set.penbtn.samsung.tip`, it moves to the PC's Buttons tab)
- `test.title`, `test.hint`, `test.btn.clear`, `test.tip.krita`, `test.tip.pressandhold`, `test.tip.admin` (keep the other `test.*` rows, which are still used in the readouts line)
- `win.btn.pentest`, `tray.menu.pentest`
- `set.licenses` (replaced by the About page)
- `set.slot.toggle.a11y`, `set.slot.setshortcut` stay, but are now used on the PC instead of the tablet
