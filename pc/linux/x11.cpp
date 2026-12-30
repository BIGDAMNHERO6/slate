#include "x11.h"

#include <gdk/gdkx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

bool x11WindowAt(GdkWindow* selfWin, int x, int y, int out[4]) {
  GdkDisplay* gd = gdk_display_get_default();
  if (!GDK_IS_X11_DISPLAY(gd)) return false;
  Display* d = GDK_DISPLAY_XDISPLAY(gd);
  Window root = DefaultRootWindow(d);
  Atom stacking = XInternAtom(d, "_NET_CLIENT_LIST_STACKING", True), wtype = XInternAtom(d, "_NET_WM_WINDOW_TYPE", True);
  Atom tDesk = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DESKTOP", True), tDock = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", True);
  if (stacking == None) return false;
  Atom type;
  int fmt;
  unsigned long n = 0, left;
  unsigned char* data = nullptr;
  if (XGetWindowProperty(d, root, stacking, 0, 4096, False, XA_WINDOW, &type, &fmt, &n, &left, &data) != Success || !data) return false;
  Window* list = (Window*)data;
  Window self = selfWin && GDK_IS_X11_WINDOW(selfWin) ? GDK_WINDOW_XID(selfWin) : 0;
  bool found = false;
  for (long i = (long)n - 1; i >= 0 && !found; i--) {
    Window w = list[i];
    if (w == self) continue;
    XWindowAttributes a;
    if (!XGetWindowAttributes(d, w, &a) || a.map_state != IsViewable) continue;
    if (wtype != None) {
      unsigned char* td = nullptr;
      unsigned long tn = 0;
      bool skip = false;
      if (XGetWindowProperty(d, w, wtype, 0, 8, False, XA_ATOM, &type, &fmt, &tn, &left, &td) == Success && td) {
        for (unsigned long k = 0; k < tn; k++)
          if (((Atom*)td)[k] == tDesk || ((Atom*)td)[k] == tDock) skip = true;
        XFree(td);
      }
      if (skip) continue;
    }
    int rx, ry;
    Window child;
    XTranslateCoordinates(d, w, root, 0, 0, &rx, &ry, &child);
    if (x >= rx && y >= ry && x < rx + a.width && y < ry + a.height) {
      out[0] = rx, out[1] = ry, out[2] = a.width, out[3] = a.height;
      found = true;
    }
  }
  XFree(data);
  return found;
}
