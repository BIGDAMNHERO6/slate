# Slate: translation addendum 4 (new name, Appearance, curve, About)

## Instructions for ChatGPT

This adds to the localization master and addenda 2 and 3. Please translate every row below into the same 10 locales: **en, es, pt-BR, fr, ja, zh-CN, ko, ru, de, it**. Return the result in the same table format as the master file (ID · context · one column per locale), with a "Removed IDs" list at the end.

Same rules as before:
- Keep `{placeholders}` byte for byte.
- **Slate** is the app's name. Never translate it, in any language.
- Keep "made by Sam", "GPL-3.0" and Windows version names unchanged.
- Sentence case, short and plain; this is UI for artists.
- Use the Unicode ellipsis (`…`) where shown.

What's new, for context:
- The app is now called **Slate** (it was "Tablet Project"). Its tagline is "A simpler way to draw".
- Both apps get light and dark mode. By default they follow the system's setting; an **Appearance** setting (System / Light / Dark) overrides it.
- The pressure curve in Pen settings now works like Photoshop's: click the curve to add points, drag a point off the graph to remove it.
- The About text (`about.description`) is already translated in `slate-about-10-languages.md`. It is listed here only so the IDs are complete; no need to translate it again.

## New name in existing strings

These existing strings mentioned "Tablet Project". Only the name changes.

| ID | Context | English |
|---|---|---|
| `win.title` | PC window title | Slate |
| `linux.title` | Linux PC window title | Slate (beta) |
| `tray.tip.connected` | Tray icon tooltip | Slate: connected ({net}) |
| `tray.tip.waiting` | Tray icon tooltip | Slate: waiting for tablet |
| `tray.tip.reconnecting` | Tray icon tooltip | Slate: reconnecting… |
| `err.oldwindows` | Error on very old Windows | Slate requires Windows 10 (October 2018 Update) or later for pen input. |
| `err.adbmissing` | Error, PC app | A file needed for USB connections is missing. Reinstall Slate. |
| `set.footer.about` | Tablet settings footer | Slate {version} · made by Sam · GPL-3.0 |

## About

| ID | Context | English |
|---|---|---|
| `about.title` | Heading of the About page / window (changed) | About Slate |
| `about.tagline` | Under the app name on the About page | A simpler way to draw |
| `about.description` | About text, three paragraphs (already translated: see `slate-about-10-languages.md`) | Most apps turn your tablet into a second screen for drawing. Slate does the opposite. … |

## Appearance (PC app and tablet app)

| ID | Context | English |
|---|---|---|
| `set.appearance.label` | Setting name | Appearance |
| `set.appearance.system` | Option: follow the system's light/dark setting | System |
| `set.appearance.light` | Option | Light |
| `set.appearance.dark` | Option | Dark |
| `set.appearance.hint` | Tablet only, under the setting | System follows the tablet's light or dark setting. The drawing surface always stays dark. |

## Pen settings (PC app)

| ID | Context | English |
|---|---|---|
| `pset.curve.hint` | Under the pressure curve | Click the curve to add a point. Drag a point off the graph to remove it. |
| `pset.add.has` | Add app list, next to an app that already has its own settings | Has settings |
| `sc.keys.press` | Set a shortcut dialog, keys box while waiting for a key press | Press the keys… |

## Removed IDs

- `icon.number1`, `icon.number2`, `icon.number3` (the 1/2/3 icons were removed from the shortcut picker)
- `pset.add.empty` (the Add app list now shows installed apps, so this message is no longer used)
