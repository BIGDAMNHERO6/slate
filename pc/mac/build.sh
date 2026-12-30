#!/bin/bash
# Builds Slate.app (Mac beta) and a zip of it, for Apple Silicon and Intel Macs.
# Run on a Mac with the Xcode Command Line Tools installed (xcode-select --install).
# Downloads adb (Android platform-tools) the first time, for USB connections.
set -euo pipefail
cd "$(dirname "$0")"
VERSION=1.2.0
OUT=build
APP=$OUT/Slate.app
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources/licenses" "$APP/Contents/Resources/adb"

clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=11.0 -arch arm64 -arch x86_64 \
  main.mm inject.cpp ../common/core.cpp ../common/profiles.cpp ../common/adb.cpp \
  -framework Cocoa -framework ApplicationServices -framework SystemConfiguration -framework UserNotifications \
  -o "$APP/Contents/MacOS/Slate"

cp Info.plist "$APP/Contents/"
cp res/Slate.icns res/menubar.png res/menubar@2x.png "$APP/Contents/Resources/"
for f in LICENSE.txt THIRD-PARTY-NOTICES.txt APACHE-2.0.txt OFL.txt TABLER-LICENSE.txt; do
  cp "../windows/installer/$f" "$APP/Contents/Resources/licenses/"
done

ADB=../../third_party/adb-mac/adb
if [ ! -f "$ADB" ]; then
  echo "Downloading adb (Android platform-tools for Mac)..."
  TMP=$(mktemp -d)
  curl -fsSL -o "$TMP/pt.zip" https://dl.google.com/android/repository/platform-tools-latest-darwin.zip
  unzip -q "$TMP/pt.zip" platform-tools/adb -d "$TMP"
  mkdir -p "$(dirname "$ADB")"
  cp "$TMP/platform-tools/adb" "$ADB"
  rm -rf "$TMP"
fi
cp "$ADB" "$APP/Contents/Resources/adb/adb"
chmod +x "$APP/Contents/Resources/adb/adb"

# Ad-hoc signature (no Apple developer account): Macs ask once, under Privacy & Security > Open Anyway.
codesign --force --sign - "$APP"
(cd "$OUT" && rm -f "Slate-$VERSION-mac.zip" && ditto -c -k --keepParent Slate.app "Slate-$VERSION-mac.zip")
ls -la "$OUT/Slate-$VERSION-mac.zip"
