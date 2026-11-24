#include <mcompositewindow.h>
#include <QX11Info>
#include <QApplication>
#include <QDesktopWidget>
#include <QRegion>
#include <QVector>
#include <mcompositemanager.h>
#include <mwindowpropertycache.h>
#include <mdevicestate.h>
#include "minputeventtracker.h"
#include "mswipegestureextension.h"
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/shape.h>
#include "xtest-compat.h"
#include "swipe/swipestatics.h"
#include "swipe/stubs.h"

// TODO: replace with the real header once mquicklaunchbaranimation is reconstructed.



void MSwipeGestureExtension::remapSwipeWindow()
{
    XMapWindow(QX11Info::display(), swipe_window);
    XFlush(QX11Info::display());
    disconnect(input_tracker, SIGNAL(fingerReleased()), this, SLOT(remapSwipeWindow()));
}

void MSwipeGestureExtension::synthButtonEvent(const QPoint *press, const QPoint *release)
{
    Display *dpy = QX11Info::display();
    XRectangle empty;
    empty.x = empty.y = empty.width = empty.height = 0;
    XserverRegion region = XFixesCreateRegion(dpy, &empty, 1);
    // let the synthesized events through to whatever is below the swipe window
    XFixesSetWindowShapeRegion(dpy, swipe_window, ShapeInput, 0, 0, region);

    if (touch_device) {
        int axes[5] = {0, 0, 30, 30, 0};
        if (press) {
            axes[0] = press->x();
            axes[1] = press->y();
            XTestFakeDeviceMotionEvent(dpy, touch_device, False, 0, axes, 5, CurrentTime);
            XTestFakeDeviceButtonEvent(dpy, touch_device, 1, True, axes, 5, CurrentTime);
        }
        if (release) {
            axes[0] = release->x();
            axes[1] = release->y();
            XTestFakeDeviceMotionEvent(dpy, touch_device, False, 0, axes, 5, CurrentTime);
            XTestFakeDeviceButtonEvent(dpy, touch_device, 1, False, 0, 0, CurrentTime);
        }
    } else {
        int screen = DefaultScreen(dpy);
        if (press) {
            XTestFakeMotionEvent(dpy, screen, press->x(), press->y(), CurrentTime);
            XTestFakeButtonEvent(dpy, 1, True, CurrentTime);
        }
        if (release) {
            XTestFakeMotionEvent(dpy, screen, release->x(), release->y(), CurrentTime);
            XTestFakeButtonEvent(dpy, 1, False, CurrentTime);
        }
    }

    XFixesSetRegion(dpy, region, swipe_rects, n_swipe_rects);
    XFixesSetWindowShapeRegion(dpy, swipe_window, ShapeInput, 0, 0, region);
    XFixesDestroyRegion(dpy, region);
}

int MSwipeGestureExtension::getAppRotation(MCompositeWindow *cw) const
{
    if (cw) {
        if (cw->needDecoration())
            cw = static_cast<MCompositeManager *>(qApp)->decoratorWindow();
    } else {
        if (!desktopWindow())
            return 0;
        cw = MCompositeWindow::compositeWindow(desktopWindow());
    }
    if (!cw)
        return 0;
    switch (cw->propertyCache()->orientationAngle()) {
    case 180: return 2;
    case 270: return 1;
    case 90:  return 3;
    default:  return 0;
    }
}

void MSwipeGestureExtension::setupSwipeArea(bool force)
{
    static QPointer<MCompositeWindow> prev_app;
    static int prev_rotation;

    int rotation = getAppRotation(current_app);
    if (!qlb_animation->isActive() && !force
        && rotation == prev_rotation && current_app == prev_app)
        return;
    prev_rotation = rotation;
    prev_app = current_app;

    Display *dpy = QX11Info::display();
    int sw = configInt("swipe-width");
    QRegion region;
    if (qlb_animation->isActive()) {
        region = QRegion(QRect(0, 0, swipe_statics.screen_width, swipe_statics.screen_height));
        region -= qlb_animation->panelRegion();
    } else {
        if (!current_app || current_app->window() != desktopWindow()) {
            region += QRect(0, 0, sw, swipe_statics.screen_height);
            region += QRect(0, 0, swipe_statics.screen_width, sw);
            region += QRect(swipe_statics.screen_width - sw, 0, sw, swipe_statics.screen_height);
            region += QRect(0, swipe_statics.screen_height - sw, swipe_statics.screen_width, sw);
        }
        if (current_app && current_app->propertyCache()
            && current_app->status() != MCompositeWindow::Hung)
            region -= current_app->propertyCache()->customRegion();
    }

    QVector<QRect> rects = region.rects();
    if (swipe_rects)
        delete[] swipe_rects;
    XRectangle *xr = new XRectangle[rects.size()];
    n_swipe_rects = 0;
    swipe_rects = xr;
    for (int i = 0; n_swipe_rects < rects.size(); ++i) {
        xr[i].x = rects[n_swipe_rects].x();
        xr[i].y = rects[n_swipe_rects].y();
        xr[i].width = rects[n_swipe_rects].width();
        xr[i].height = rects[n_swipe_rects].height();
        ++n_swipe_rects;
    }
    XserverRegion xregion = XFixesCreateRegion(dpy, swipe_rects, n_swipe_rects);
    XFixesSetWindowShapeRegion(dpy, swipe_window, ShapeInput, 0, 0, xregion);
    XFixesDestroyRegion(dpy, xregion);
}

static inline bool edgeIs(const QString &edge, const char *name)
{
    return edge == name;
}

int MSwipeGestureExtension::getDeviceRotation() const
{
    QString edge = static_cast<MCompositeManager *>(qApp)->deviceState().screenTopEdge();
    if (edgeIs(edge, "left"))
        return 1;
    if (edgeIs(edge, "top"))
        return 0;
    if (edgeIs(edge, "right"))
        return 3;
    return 2;
}
