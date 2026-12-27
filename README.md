# libnokiaswipeextension — matching reconstruction (PR1.3, mcompositor-swipe 0.4.30-2)

Target: `target/libnokiaswipeextension-0.4.30-2.so` (md5 18bbc90a…), the build that runs in the
MeeGo rootfs. The older reconstruction (Sep 2011 build) is in ~/MeeGo/libnokiaswipeextension (not in this repo).

    make target        # split the original .so into per-TU objects in build/target/
    make               # build our units (Madde gcc 4.4.1, -O2 -fno-omit-frame-pointer -fPIC)
    make report V=-v   # objdiff-cli report, every non-100% function listed
    python3 tools/fdiff.py <unit> <function>     # instruction diff, original | ours
    python3 tools/disasm.py build/target/<unit>.o [function]   # original, strings inlined
    python3 tools/metadump.py target/*.so [Class] # signals/slots/properties from moc data

Translation units (from .text link order; tools/units.json):
mswipegestureextension (also NokiaSwipeExtension, Finker, plugin export, easing functions,
MDimEffect::loadDefaultShader, MDropShadowEffect::loadDimShader), mswipeanimation,
mquicklaunchbaranimation (+ MDockPropertyCache), mdimeffect, mdropshadoweffect,
minputeventtracker, mswipeparallelanimation, plus a moc_ unit for each header.

Headers: mcompositor 1.1.35 (`~/MeeGo/mcompositor-1.1.35/src`), Qt from the Madde sysroot.
objdiff runs with functionRelocDiffs=data_value: string/static relocations match on section
and contents, not on label names.

## Override library (current deliverable)

`make override` -> build/libswipeoverride.so: the matched input/gesture functions
(src/mswipegestureextension.cpp = unity include of src/swipe/*.cpp, plus MInputEventTracker)
built with -DNOKIASWIPE_OVERRIDE, on top of the original library:

    /usr/lib/mcompositor/libnokiaswipeextension.so    <- build/libswipeoverride.so (stripped)
    /usr/lib/nokiaswipe/libnokiaswipeextension.so.0   <- the original 0.4.30-2

mcompositor loads every library in /usr/lib/mcompositor, so the original must live elsewhere.
Our definitions win over the original's PLT calls and vtable slots (we are first in the
plugin's lookup scope). Pitfalls: QPluginLoader scans the *file* (from the end) for
"pattern=QT_PLUGIN_VERIFICATION_DATA"; we carry an identical copy
(src/override/pluginverification.cpp) and must not contain that literal anywhere else.
The TU statics block is shared with the original constructor, so in the override build
swipe_statics points at the original's .bss (src/override/originalstatics.cpp, which also
refuses to run against any other build of the original).

### Device variants

`make override VARIANT=generic` builds build/libswipeoverride-generic.so with
-DSWIPE_GENERIC_INPUT (all device-dependent code is behind it, see src/swipe/device.h;
without it the code matches the original): touch position from the XI2 event root
coordinates and button 1, XTest replays through the core XTest pointer when there is no
"Atmel" device, and events from other slaves of the master pointer cannot end a touch.
Works with Xwayland touch without the xi2-touch-abs / strncmp shims in mcompositor; the
plugin carries "nokiaswipe-variant=generic-input", which rootfs-builder-debos'
meego-session uses to leave those shims out of mcompositor.

## License

Our work here is
under the GNU LGPL 2.1, like the open MeeGo Touch projects. See `LICENSE.LGPL`.
Files with their own license notice keep it. This gives no rights to
Nokia's original closed programs.
