#ifndef SWIPESTATICS_H
#define SWIPESTATICS_H

#include <X11/Xlib.h>

// File-scope statics of the original mswipegestureextension.cpp. GCC put them in one
// section-anchor block (.bss 0x2ce44..0x2cea0 in the PR1.3 .so, accessed as
// GOTOFF(anchor) + offset); one struct reproduces that code. Offsets are load-bearing.
// Most are written only by the MSwipeGestureExtension constructor.
struct SwipeStatics
{
    float easing_h;             // 0x00 50.0 / screen height: myEasingFunctionH
    float easing_v;             // 0x04 50.0 / screen width:  myEasingFunctionV
    Atom transition_atom;       // 0x08 _MEEGOTOUCH_TRANSITION
    Atom abs_mt_position_x;     // 0x0c XI2 valuator labels
    Atom abs_mt_position_y;     // 0x10
    Atom rel_x;                 // 0x14
    Atom rel_y;                 // 0x18
    Atom abs_mt_tracking_id;    // 0x1c
    int screen_height;          // 0x20 QApplication::desktop()->height()
    int screen_width;           // 0x24 QApplication::desktop()->width()
    int plugin_instance[2];     // 0x28 Q_EXPORT_PLUGIN2 guard + QPointer
    bool minimize_anim_active;  // 0x30 sendMinimizeAnimationMessage(), endAnimation
    Atom minimize_anim_atom;    // 0x34 _MEEGOTOUCH_MINIMIZE_ANIMATION
    Atom desktop_view_atom;     // 0x38 _MEEGOTOUCH_DESKTOP_VIEW
    int unk3c[7];               // 0x3c (myAppDimEasingFunction uses 0x48..0x54)
    int damage_event_base;      // 0x58 XDamageQueryExtension
};

#ifdef NOKIASWIPE_OVERRIDE
// Override library: the original's constructor (still in charge) fills the original's
// block, so use that one rather than a private copy. See src/override/originalstatics.cpp.
extern SwipeStatics *original_swipe_statics __attribute__((visibility("hidden")));
#define swipe_statics (*original_swipe_statics)
#else
extern SwipeStatics swipe_statics __attribute__((visibility("hidden")));
#endif

#endif
