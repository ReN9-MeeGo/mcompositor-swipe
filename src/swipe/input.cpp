// X input path of MSwipeGestureExtension: core/XI2 event dispatch, XI2 touch translation.
#include <QtOpenGL>
// MapNotify replaces MCompositeWindow::pc (private) for docks
#define private public
#include <mcompositewindow.h>
#undef private
#include <QX11Info>
#include <QApplication>
#include <QEasingCurve>
#include <QPropertyAnimation>
#include <float.h>
#include <mcompositemanager.h>
#include <mwindowpropertycache.h>
#include <mstatusbartexture.h>
#include <mcompatoms_p.h>
#include <X11/extensions/Xdamage.h>
#include "mswipegestureextension.h"
#include "swipe/swipestatics.h"
#include "swipe/stubs.h"
#include "swipe/device.h"





extern "C" {
static Bool FUN_0d5bc(Display *, XEvent *e, XPointer arg)
{
    if (e->type == ClientMessage && e->xclient.message_type == swipe_statics.transition_atom)
        return (Window)arg == e->xclient.window;
    return False;
}
}

#ifdef SWIPE_GENERIC_INPUT
// XI2 source (slave) device of the touch currently down; generic input variant only.
static int swipe_touch_source = -1;
#endif

void MSwipeGestureExtension::extractStateOfPrimaryTouchpoint(const XIDeviceEvent *xev,
                                                             int *x, int *y, bool *pressed)
{
#ifdef SWIPE_GENERIC_INPUT
    // The server has already scaled the device valuators to screen pixels.
    *x = qRound(xev->root_x);
    *y = qRound(xev->root_y);
    // While a touch is down, events that other slaves of the master pointer send through
    // it must not end it. Xwayland moves its (relative) pointer device when the Wayland
    // compositor gives pointer focus, e.g. Lomiri's wl_pointer.enter in the middle of the
    // first gesture after unlocking, and those motion events need not have button 1 set.
    if (xi_pressed && xev->sourceid != swipe_touch_source) {
        *pressed = true;
        return;
    }
    if (xev->evtype == XI_ButtonPress) {
        *pressed = xev->detail == 1;
        if (*pressed)
            swipe_touch_source = xev->sourceid;
    } else if (xev->evtype == XI_Motion)
        *pressed = xev->buttons.mask_len > 0 && XIMaskIsSet(xev->buttons.mask, 1);
    else if (xev->evtype == XI_ButtonRelease)
        *pressed = false;
#else
    int mt_x = -1, mt_y = -1, rel_x = -1, rel_y = -1;
    for (int i = 0; i < xi_master->num_classes; ++i) {
        XIAnyClassInfo *c = xi_master->classes[i];
        if (c->type != XIValuatorClass)
            continue;
        XIValuatorClassInfo *v = (XIValuatorClassInfo *)c;
        if (!XIMaskIsSet(xev->valuators.mask, v->number))
            continue;
        if (v->label == swipe_statics.abs_mt_position_x)
            mt_x = qRound(xev->valuators.values[v->number]);
        else if (v->label == swipe_statics.abs_mt_position_y)
            mt_y = qRound(xev->valuators.values[v->number]);
        else if (v->label == swipe_statics.rel_x)
            rel_x = qRound(xev->valuators.values[v->number]);
        else if (v->label == swipe_statics.rel_y)
            rel_y = qRound(xev->valuators.values[v->number]);
        else if (v->label == swipe_statics.abs_mt_tracking_id
                 && (int)xev->valuators.values[v->number] == 0) {
            *pressed = true;
            break;
        }
    }
    if (mt_x == -1 && mt_y == -1 && rel_x != -1) {
        *x = rel_x;
        *y = rel_y;
        if (xev->evtype == XI_ButtonPress || xev->evtype == XI_Motion)
            *pressed = true;
        else if (xev->evtype == XI_ButtonRelease)
            *pressed = false;
    } else {
        *x = mt_x;
        *y = mt_y;
    }
#endif
}

bool MSwipeGestureExtension::translateXI2DeviceEvent(const XIDeviceEvent *xev)
{
    if (xev->event != swipe_window)
        return false;

    XGenericEventCookie cookie;
    cookie.data = 0;
    if (xev->evtype == XI_Motion) {
        // compress pending motion
        XEvent next;
        bool more = true;
        while (more && XPending(QX11Info::display())) {
            XNextEvent(QX11Info::display(), &next);
            if (next.type == GenericEvent && next.xcookie.extension == xi_opcode
                && next.xcookie.evtype == XI_Motion
                && XGetEventData(QX11Info::display(), &next.xcookie)) {
                const XIDeviceEvent *nev = (const XIDeviceEvent *)next.xcookie.data;
                if (nev->event == swipe_window) {
                    int nx = 0, ny = 0;
                    bool np = false;
                    extractStateOfPrimaryTouchpoint(nev, &nx, &ny, &np);
                    if (np || xi_pressed) {
                        if (cookie.data)
                            XFreeEventData(QX11Info::display(), &cookie);
                        cookie = next.xcookie;
                        xev = nev;
                        if (xi_pressed && !np)
                            more = false;
                    } else {
                        XFreeEventData(QX11Info::display(), &next.xcookie);
                    }
                    continue;
                }
                XFreeEventData(QX11Info::display(), &next.xcookie);
            }
            XPutBackEvent(QX11Info::display(), &next);
            more = false;
        }
    }

    int x = 0, y = 0;
    bool pressed = false;
    extractStateOfPrimaryTouchpoint(xev, &x, &y, &pressed);
    if (!pressed) {
        if (xi_pressed) {
            XButtonEvent be;
            be.type = ButtonRelease;
            be.window = xev->event;
            be.x_root = xi_last_x;
            be.y_root = xi_last_y;
            buttonEvent(&be);
            xi_pressed = false;
        }
    } else {
        xi_pressed = true;
        if (xev->evtype == XI_Motion) {
            motionEvent(xev->event, x, y, true);
            xi_last_x = x;
            xi_last_y = y;
        } else if (xev->evtype == XI_ButtonPress) {
            XButtonEvent be;
            be.type = ButtonPress;
            be.window = xev->event;
            be.x_root = x;
            be.y_root = y;
            buttonEvent(&be);
        }
    }
    if (cookie.data)
        XFreeEventData(QX11Info::display(), &cookie);
    return true;
}

bool MSwipeGestureExtension::x11Event(XEvent *event)
{
    if (event->type == swipe_statics.damage_event_base + XDamageNotify) {
        XDamageNotifyEvent *de = (XDamageNotifyEvent *)event;
        if (de->drawable != sbtex->pixmapDrawable())
            return false;
        if (parallel_anim->state() != QAbstractAnimation::Stopped) {
            sbtex->updatePixmap();
            parallel_anim->appWindow()->update();
        }
        XDamageSubtract(QX11Info::display(), de->damage, None, None);
        return true;
    }

    bool ret = false;
    switch (event->type) {
    case ButtonPress:
    case ButtonRelease:
        return buttonEvent(&event->xbutton);
    case MotionNotify:
        return motionEvent(event->xmotion.window, event->xmotion.x_root,
                           event->xmotion.y_root, true);
    case UnmapNotify: {
        if (event->xunmap.window == desktopWindow()) {
            setupDesktopAnimation(0);
            lockscreen_wait = 0;
        } else {
            MCompositeWindow *cw = MCompositeWindow::compositeWindow(event->xunmap.window);
            if (cw) {
                if (cw == current_app && next_app && cw != next_app) {
                    setCurrentApp(next_app->window());
                } else if (cw->propertyCache()->windowType() == MCompAtoms::DOCK) {
                    if (qlb_animation->isActive()) {
                        qlb_animation->closeAnimation();
                        qlb_animation->endAnimationNow();
                    }
                    qlb_animation->setButtonPanel(0);
                }
                if (swipe_running && swipe_type != 4 && cw == parallel_anim->appWindow())
                    finishAnyOldAnimation();
            }
        }
        possiblyModifyDontIconify();
        return false;
    }
    case MapNotify: {
        MCompositeManager *m = static_cast<MCompositeManager *>(qApp);
        if (event->xmap.window == swipe_window && !dock_pc) {
            dock_pc = new MDockPropertyCache(swipe_window);
            m->propCaches()[swipe_window] = dock_pc;
            return true;
        }
        MWindowPropertyCache *pc = m->propCaches().value(event->xmap.window, 0);
        if (pc && pc->windowType() == MCompAtoms::DOCK) {
            MDockPropertyCache *dpc = new MDockPropertyCache(event->xmap.window);
            m->propCaches()[event->xmap.window] = dpc;
            MCompositeWindow *cw = MCompositeWindow::compositeWindow(event->xmap.window);
            if (cw)
                cw->pc = dpc;
            delete pc;
            return false;
        }
        pc = static_cast<MCompositeManager *>(qApp)->propCaches().value(event->xmap.window, 0);
        if (pc && !pc->is_virtual) {
            pc->customRegion(true);
            connect(pc, SIGNAL(customRegionChanged(MWindowPropertyCache*)),
                    this, SLOT(customRegionChanged(MWindowPropertyCache*)), Qt::UniqueConnection);
        }
        if (qlb_animation->isActive() && !(pc && pc->windowType() == MCompAtoms::NOTIFICATION))
            qlb_animation->closeAnimation();
        return false;
    }
    case ConfigureNotify:
        return event->xconfigure.window == swipe_window;
    case ClientMessage: {
        if (event->xclient.message_type != swipe_statics.transition_atom)
            break;
        XEvent ev;
        while (XCheckIfEvent(QX11Info::display(), &ev, FUN_0d5bc,
                             (XPointer)event->xclient.window) == True)
            event->xclient.data.l[0] = ev.xclient.data.l[0];
        float progress = *(float *)&event->xclient.data.l[0];
        ret = true;
        if (progress <= FLT_MIN || progress >= 1.0f - FLT_EPSILON) {
            if (swipe_running) {
                if (swipe_type == 3) {
                    parallel_anim->stop();
                    if (progress == 0)
                        swipe_accepted = false;
                    endAnimation();
                }
                break;
            }
        }
        if (!swipe_running) {
            MCompositeWindow *cw = MCompositeWindow::compositeWindow(event->xclient.window);
            if (!cw || !cw->isMapped())
                break;
            static_cast<MCompositeManager *>(qApp)->setDisableRedrawingDueToDamage(true);
            setupTSLockAnimation(cw);
            parallel_anim->setEasingCurve(home_scale->easingCurve(), QEasingCurve(QEasingCurve::Linear));
        } else if (swipe_type != 3) {
            break;
        }
        if (progress > 0 && progress < 1.0f)
            motionEvent(event->xclient.window,
                        int(swipe_statics.screen_width - progress * swipe_statics.screen_width),
                        swipe_statics.screen_height / 2, false);
        break;
    }
    case GenericEvent:
        if (event->xcookie.extension != xi_opcode)
            return false;
        if (event->xcookie.evtype == XI_DeviceChanged) {
            int id = xi_master->deviceid;
            XIFreeDeviceInfo(xi_master);
            xi_master = XIQueryDevice(QX11Info::display(), id, &id);
            return true;
        }
        if (event->xcookie.evtype >= XI_ButtonPress && event->xcookie.evtype <= XI_Motion)
            return translateXI2DeviceEvent((const XIDeviceEvent *)event->xcookie.data);
        return false;
    }
    return ret;
}

void MSwipeGestureExtension::afterX11Event(XEvent *event)
{
    switch (event->type) {
    case MapNotify: {
        MCompositeManager *m = static_cast<MCompositeManager *>(qApp);
        MWindowPropertyCache *pc = m->propCaches().value(event->xmap.window, 0);
        possiblyModifyDontIconify();
        if (!pc)
            return;
        MCompositeWindow *cw = MCompositeWindow::compositeWindow(event->xmap.window);
        if (desktopWindow() == event->xmap.window) {
            setupDesktopAnimation(cw);
            cw->propertyCache()->desktopView(true);
            return;
        }
        if (qlb_animation->isActive() && pc->windowType() == MCompAtoms::NOTIFICATION) {
            cw->setZValue(qlb_animation->highestZValue() + 1);
            return;
        }
        if (pc->windowType() == MCompAtoms::DOCK) {
            qlb_animation->setButtonPanel(cw);
            return;
        }
        if (pc->alwaysMapped() > 0) {
            m->setWindowState(event->xmap.window, IconicState);
            m->positionWindow(event->xmap.window, MCompositeManager::STACK_BOTTOM);
            connect(cw, SIGNAL(closeWindowRequest(MCompositeWindow*)),
                    this, SLOT(closeWindowRequest(MCompositeWindow*)), Qt::UniqueConnection);
            connect(cw, SIGNAL(windowHung(MCompositeWindow*, bool)),
                    this, SLOT(windowHung(MCompositeWindow*, bool)), Qt::UniqueConnection);
        }
        break;
    }
    case PropertyNotify:
        if (event->xproperty.atom == MCompAtoms::atoms[MCompAtoms::WM_TRANSIENT_FOR])
            possiblyModifyDontIconify();
        break;
    }
}
