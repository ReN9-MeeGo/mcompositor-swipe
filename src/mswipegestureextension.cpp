// MSwipeGestureExtension and friends (original TU: mswipegestureextension.cpp).
//
// Only the input / gesture part is reconstructed so far; it lives in src/swipe/ and is
// included here so that GCC sees one translation unit, as in the original (inlining and
// out-of-line decisions depend on the whole unit).
#include "swipe/input.cpp"
#include "swipe/gesture.cpp"
#include "swipe/setup.cpp"

#ifndef NOKIASWIPE_OVERRIDE
SwipeStatics swipe_statics;
#endif
