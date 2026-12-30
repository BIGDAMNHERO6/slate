#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
cp ../common/img/app.ico ../common/img/tray.ico ../common/img/tray-light.ico .
x86_64-w64-mingw32-windres app.rc -O coff -o build/app.res
x86_64-w64-mingw32-g++ -std=c++17 -O2 -s -municode -mwindows -static -static-libgcc -static-libstdc++ \
  -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNTDDI_VERSION=0x0A000006 -DUNICODE -D_UNICODE \
  main.cpp platform_win.cpp ../common/core.cpp ../common/profiles.cpp ../common/adb.cpp build/app.res -o build/Slate.exe \
  -lgdiplus -lws2_32 -ldwmapi -lshell32 -lole32 -luser32 -lgdi32 -ladvapi32 -liphlpapi -lversion -lcomdlg32 -luuid -ldbghelp -lcomctl32 -lwinhttp
ls -la build/Slate.exe
