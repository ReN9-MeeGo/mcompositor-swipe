// MSwipeGestureExtension and friends (original TU: mswipegestureextension.cpp).
//
// The parts live in src/swipe/ and are included here so that GCC sees one translation unit,
// as in the original (inlining and out-of-line decisions depend on the whole unit). The
// override library takes only the input / gesture part.
#include "swipe/input.cpp"
#include "swipe/gesture.cpp"
#include "swipe/setup.cpp"
#ifndef NOKIASWIPE_OVERRIDE
#include "swipe/animation.cpp"
#endif

#ifndef NOKIASWIPE_OVERRIDE
SwipeStatics swipe_statics;
#endif
