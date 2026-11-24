#ifndef XTEST_COMPAT_H
#define XTEST_COMPAT_H

// Minimal subset of <X11/extensions/XTest.h> (libXtst), missing from the Harmattan sysroot.
#include <X11/Xlib.h>
#include <X11/extensions/XInput.h>

extern "C" {
int XTestFakeMotionEvent(Display *dpy, int screen, int x, int y, unsigned long delay);
int XTestFakeButtonEvent(Display *dpy, unsigned int button, Bool is_press, unsigned long delay);
int XTestFakeDeviceButtonEvent(Display *dpy, XDevice *dev, unsigned int button, Bool is_press,
                               int *axes, int n_axes, unsigned long delay);
int XTestFakeDeviceMotionEvent(Display *dpy, XDevice *dev, Bool is_relative, int first_axis,
                               int *axes, int n_axes, unsigned long delay);
}

#endif
