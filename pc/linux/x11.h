// Small X11 helpers kept out of main.cpp (Xlib's macros clash with the app's names).
#pragma once
#include <gdk/gdk.h>

// The top-most normal window under a desktop point (X11 pixels), as its client area.
// false on Wayland or when there's no window there. `self` is skipped.
bool x11WindowAt(GdkWindow* self, int x, int y, int out[4]);
