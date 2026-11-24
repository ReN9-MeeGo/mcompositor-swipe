// Override-mechanism probe: proves that a library placed in front of the original
// libnokiaswipeextension (DT_NEEDED + same plugin path) wins both for vtable slots
// (x11Event) and for the original's internal PLT calls (setupSwipeArea).
// Each wrapper logs its first call to stderr and forwards to the original.
#include <dlfcn.h>
#include <stdio.h>

class MSwipeGestureExtension;
union _XEvent;

typedef bool (*x11Event_t)(MSwipeGestureExtension *, _XEvent *);
typedef void (*setupSwipeArea_t)(MSwipeGestureExtension *, bool);

extern "C" bool probe_x11Event(MSwipeGestureExtension *self, _XEvent *e)
    asm("_ZN22MSwipeGestureExtension8x11EventEP7_XEvent");
extern "C" void probe_setupSwipeArea(MSwipeGestureExtension *self, bool b)
    asm("_ZN22MSwipeGestureExtension14setupSwipeAreaEb");

bool probe_x11Event(MSwipeGestureExtension *self, _XEvent *e)
{
    static x11Event_t orig;
    if (!orig) {
        orig = (x11Event_t)dlsym(RTLD_NEXT, "_ZN22MSwipeGestureExtension8x11EventEP7_XEvent");
        fprintf(stderr, "swipe-probe: x11Event via vtable -> override (orig %p)\n", (void *)orig);
    }
    return orig(self, e);
}

void probe_setupSwipeArea(MSwipeGestureExtension *self, bool b)
{
    static setupSwipeArea_t orig;
    if (!orig) {
        orig = (setupSwipeArea_t)dlsym(RTLD_NEXT, "_ZN22MSwipeGestureExtension14setupSwipeAreaEb");
        fprintf(stderr, "swipe-probe: setupSwipeArea via PLT -> override (orig %p)\n", (void *)orig);
    }
    orig(self, b);
}
