# Matching build of libnokiaswipeextension (mcompositor-swipe 0.4.30-2, Harmattan PR1.3).
#
#   make            compile every unit that has a source into build/base/ (for objdiff)
#   make target     regenerate build/target/ from the original .so
#   make report     per-function match report (needs objdiff-cli)
#   make lib        link the full standalone build/libnokiaswipeextension.so
#
# Toolchain: the Harmattan Madde CodeSourcery 2009q3 gcc 4.4.1 (hard-float, armv7-a, neon).
MADDE    ?= $(HOME)/QtSDK/Madde
TC       ?= $(MADDE)/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-
SYSROOT  ?= $(MADDE)/sysroots/harmattan_sysroot_10.2011.34-1_slim
MOC      ?= $(MADDE)/tools/qt-tools_linux_2011-10-07_x86-64_qt4.7.4_mt0.22.12/bin/moc
MCOMP    ?= $(HOME)/MeeGo/mcompositor-1.1.35/src
OBJDIFF  ?= $(HOME)/MeeGo/libnokiaswipeextension/objdiff/target/release/objdiff-cli
ORIG_SO  := target/libnokiaswipeextension-0.4.30-2.so
# PR1.3 libmcompositor.so.1 (the slim sysroot only has the older 0.9)
MCOMPLIB ?= $(HOME)/MeeGo/arm-qemu-rm680-chroot/usr/lib/libmcompositor.so.1

.DEFAULT_GOAL := all

CXX      := $(TC)g++
DEFINES  := -D_REENTRANT -DQT_NO_DEBUG -DQT_OPENGL_LIB -DQT_DBUS_LIB -DQT_GUI_LIB \
            -DQT_CORE_LIB -DQT_SHARED
CXXFLAGS := --sysroot=$(SYSROOT) -pipe -O2 -g -fno-omit-frame-pointer -fPIC -Wno-psabi \
            -Wall -W $(DEFINES)
QTINC    := $(SYSROOT)/usr/include/qt4
INCLUDES := -Isrc -I$(MCOMP) -I$(QTINC) -I$(QTINC)/QtCore -I$(QTINC)/QtGui \
            -I$(QTINC)/QtOpenGL -I$(QTINC)/QtDBus -I$(SYSROOT)/usr/include/contextsubscriber

UNITS    := mswipegestureextension mswipeanimation mquicklaunchbaranimation mdimeffect \
            mdropshadoweffect minputeventtracker mswipeparallelanimation
HAVE     := $(foreach u,$(UNITS),$(if $(wildcard src/$(u).cpp),$(u)))
BASE     := $(foreach u,$(HAVE),build/base/$(u).o $(if $(wildcard src/$(u).h),build/base/moc_$(u).o))

# MSwipeGestureExtension (TU1): src/mswipegestureextension.cpp #includes src/swipe/*.cpp so
# GCC sees one translation unit like the original.
build/base/mswipegestureextension.o: $(wildcard src/swipe/*.cpp src/swipe/*.h)

all: $(BASE)

# Override plugin: our matched functions + the original library as DT_NEEDED. Install it as
# /usr/lib/mcompositor/libnokiaswipeextension.so and the original as
# /usr/lib/nokiaswipe/libnokiaswipeextension.so.0; our definitions win over the original's
# own (PLT and vtable) references because we come first in the plugin's lookup scope.
#   make override                    original (N9) behaviour
#   make override VARIANT=generic    -DSWIPE_GENERIC_INPUT (see src/swipe/device.h)
VARIANT  ?=
VARIANT_DEFINES := $(if $(filter generic,$(VARIANT)),-DSWIPE_GENERIC_INPUT)
OVR      := build/override$(if $(VARIANT),-$(VARIANT))
OVR_SRCS := $(wildcard src/*.h src/swipe/*.h src/swipe/*.cpp src/override/*.cpp)
OVERRIDE_OBJS := $(OVR)/override/pluginverification.o $(OVR)/override/originalstatics.o \
                 $(OVR)/mswipegestureextension.o $(OVR)/minputeventtracker.o
OVERRIDE_SO := build/libswipeoverride$(if $(VARIANT),-$(VARIANT)).so

override: $(OVERRIDE_SO)

$(OVR)/%.o: src/%.cpp $(OVR_SRCS)
	@mkdir -p $(dir $@)
	$(CXX) -c $(CXXFLAGS) -DNOKIASWIPE_OVERRIDE $(VARIANT_DEFINES) $(INCLUDES) -o $@ $<

$(OVERRIDE_SO): $(OVERRIDE_OBJS)
	@mkdir -p build/link && cp $(ORIG_SO) build/link/libnokiaswipeextension.so.0
	$(CXX) --sysroot=$(SYSROOT) -shared -Wl,-soname,libswipeoverride.so \
	  -Wl,-rpath,'$$ORIGIN/../nokiaswipe' -o $@ $(OVERRIDE_OBJS) \
	  build/link/libnokiaswipeextension.so.0 -L$(SYSROOT)/usr/lib \
	  -lQtGui -lQtCore -lX11 -lXi -lXtst -lXfixes -ldl
	$(TC)strip -o $(@:.so=.stripped.so) $@

build/base/%.o: src/%.cpp $(wildcard src/*.h)
	@mkdir -p $(dir $@)
	$(CXX) -c $(CXXFLAGS) $(INCLUDES) -o $@ $<

build/moc/moc_%.cpp: src/%.h
	@mkdir -p $(dir $@)
	$(MOC) $(DEFINES) -Isrc -I$(MCOMP) $< -o $@

build/base/moc_%.o: build/moc/moc_%.cpp
	@mkdir -p $(dir $@)
	$(CXX) -c $(CXXFLAGS) $(INCLUDES) -o $@ $<

target:
	python3 tools/gen_target.py $(ORIG_SO) tools/units.json build/target

report: all
	python3 tools/objdiff_json.py
	$(OBJDIFF) report generate -p . -o build/report.json
	python3 tools/report.py build/report.json $(V)

lib: $(BASE)
	$(CXX) --sysroot=$(SYSROOT) -shared -Wl,-soname,libnokiaswipeextension.so -o build/libnokiaswipeextension.so \
	  $(BASE) $(MCOMPLIB) -L$(SYSROOT)/usr/lib -lQtOpenGL -lQtGui -lQtCore -lQtDBus -lX11 -lXtst \
	  -lGLESv2 -lcontextsubscriber -lpthread

clean:
	rm -rf build/base build/moc build/report.json

.PHONY: all target report lib override clean
.PRECIOUS: build/moc/moc_%.cpp
