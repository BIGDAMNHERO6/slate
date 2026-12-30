#!/bin/bash
# Builds the Linux PC app (beta). Needs: g++, libgtk-3-dev, libayatana-appindicator3-dev.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -O2 -s main.cpp uinput.cpp x11.cpp ../common/core.cpp ../common/profiles.cpp ../common/adb.cpp -o build/slate \
  $(pkg-config --cflags --libs gtk+-3.0 ayatana-appindicator3-0.1) -lX11 -lpthread -Wno-deprecated-declarations
ls -la build/slate
