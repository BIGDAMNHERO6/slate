# Third-party files (not stored in the source zip)

Download these into this folder before building:

- `android-34/android.jar` — Android API 34 platform jar (Android SDK "platforms;android-34").
- `adb-win/` — `adb.exe`, `AdbWinApi.dll`, `AdbWinUsbApi.dll` from Android SDK Platform-Tools for Windows (Apache 2.0).
- `adb-linux/adb` — `adb` from Android SDK Platform-Tools for Linux (Apache 2.0).
- `tabler-outline/` — the `icons/outline` folder of `@tabler/icons` (`npm install @tabler/icons`), MIT.
  Only needed to re-generate icons with `tools/gen_icons.py`; the generated files are already in the source.
- `adb-mac/adb` — `adb` from Android SDK Platform-Tools for Mac (Apache 2.0). `pc/mac/build.sh` downloads it automatically.
