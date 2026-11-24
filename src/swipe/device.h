#ifndef SWIPE_DEVICE_H
#define SWIPE_DEVICE_H

// Device-dependent parts of the swipe input path. Without any define the code is the
// original N9 (Harmattan, Atmel maXTouch via mtdev) behaviour and matches the original
// binary; build variants select the alternatives:
//
// SWIPE_GENERIC_INPUT - any XI2 pointer, e.g. Xwayland touch (valuators normalised to
//   0..65535, no "Abs MT Tracking ID", no "Atmel" device):
//   * touch position = the event root position (server-scaled screen pixels) and
//     pressed = button 1 state, instead of decoding N9 mtdev valuators;
//   * XTest replays of non-swipe touches use the core XTest pointer when there is no
//     "Atmel" XInput device (the original only had that fallback in synthButtonEvent,
//     the cancel path in motionEvent passed a null XDevice to libXtst).

#include <X11/Xlib.h>
#include <X11/extensions/XInput.h>
#include "xtest-compat.h"

#ifdef SWIPE_GENERIC_INPUT
static inline void swipeFakeDeviceButton(Display *dpy, XDevice *dev, Bool press,
                                         int *axes, int n_axes)
{
    if (dev) {
        XTestFakeDeviceButtonEvent(dpy, dev, 1, press, axes, n_axes, CurrentTime);
    } else {
        if (axes && n_axes >= 2)
            XTestFakeMotionEvent(dpy, DefaultScreen(dpy), axes[0], axes[1], CurrentTime);
        XTestFakeButtonEvent(dpy, 1, press, CurrentTime);
    }
}
#else
#define swipeFakeDeviceButton(dpy, dev, press, axes, n_axes) \
    XTestFakeDeviceButtonEvent(dpy, dev, 1, press, axes, n_axes, CurrentTime)
#endif

#endif
