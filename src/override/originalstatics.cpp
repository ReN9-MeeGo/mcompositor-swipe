// Override library only: locate the statics block of the original library, which is
// loaded as our DT_NEEDED dependency, so that the overridden functions share state with
// the original constructor and the functions we do not override.
#include <dlfcn.h>
#include <string.h>
#include <QtGlobal>
#include "mswipegestureextension.h"
#include "swipe/swipestatics.h"

SwipeStatics *original_swipe_statics;

// Addresses in libnokiaswipeextension 0.4.30-2 (md5 18bbc90aa9e7e3f8e9355eb20d39d153).
static const unsigned long kStaticMetaObject = 0x2c0a0; // MSwipeGestureExtension::staticMetaObject
static const unsigned long kStatics = 0x2ce44;          // SwipeStatics block (.bss)
static const unsigned long kVerification = 0x1fd9c;    // "pattern=QT_PLUGIN_VERIFICATION_DATA..."

static void __attribute__((constructor)) findOriginalStatics()
{
    Dl_info info;
    const void *smo = &MSwipeGestureExtension::staticMetaObject;
    if (!dladdr(smo, &info) || !info.dli_fbase)
        qFatal("nokiaswipe override: cannot locate the original library");
    const char *base = (const char *)info.dli_fbase;
    if ((const char *)smo != base + kStaticMetaObject
        // skip "pattern=": a second copy of the full marker in this file would be found by
        // QPluginLoader's scan (it searches from the end) and make it reject the plugin
        || strncmp(base + kVerification + 8, "QT_PLUGIN_VERIFICATION_DATA", 27) != 0)
        qFatal("nokiaswipe override: %s is not libnokiaswipeextension 0.4.30-2", info.dli_fname);
    original_swipe_statics = (SwipeStatics *)(base + kStatics);
}

#ifdef SWIPE_GENERIC_INPUT
// Lets the session scripts see which input variant is installed (they leave the
// xi2-touch-abs / strncmp shims out of mcompositor for this one). Must not contain the Qt
// plugin verification marker.
extern "C" __attribute__((visibility("default"), used))
const char nokiaswipe_variant[] = "nokiaswipe-variant=generic-input";
#endif
