// Gesture recognition part of MSwipeGestureExtension (group B).
#include <math.h>
#include <QtGui>
#include <QX11Info>
#include <QTimer>
#include <QPointer>
#include <mcompositemanager.h>
#include <mcompositewindow.h>
#include <mwindowpropertycache.h>
#include <mdevicestate.h>
#include <mcompositewindowgroup.h>
#include <mcompatoms_p.h>
#include <X11/extensions/XInput.h>
#include "mswipegestureextension.h"
#include "minputeventtracker.h"
#include "xtest-compat.h"
#include "swipe/swipestatics.h"
#include "swipe/stubs.h"
#include "swipe/device.h"


// Minimal declarations of classes from other units (only what is called here).



// Layout checks (offsets from the original's this-relative accesses).
#define LAYOUT_CHECK(name, cond) typedef char name[(cond) ? 1 : -1]
LAYOUT_CHECK(chk_size, sizeof(MSwipeGestureExtension) == 0x118);
LAYOUT_CHECK(chk_finker, sizeof(Finker) == 0x2c);
LAYOUT_CHECK(chk_statics, offsetof(SwipeStatics, minimize_anim_atom) == 0x34);

// NOTE: the original keeps these in its own .bss (anchor 0x2ce44) and initialises them in the
// constructor; in an override library this copy is separate from the original's (see header).

#define MCOMPMGR (static_cast<MCompositeManager *>(qApp))

// FUN_0de70. noinline/out-of-line helpers: in the original single big TU GCC kept these
// out of line; in this smaller TU it would inline them.
static int __attribute__((noinline)) configInt(const char *key)
{
    return MCOMPMGR->configInt(key);
}

// FUN_0e3d0
static qreal configReal(const char *key)
{
    return MCOMPMGR->config(key).toReal();
}

// FUN_0dea4: which screen edge (in screen coordinates) a press landed on.
static MSwipeGestureExtension::SwipeDirection pressEdge(XButtonEvent *e)
{
    int w = configInt("swipe-width");
    if (e->y_root <= swipe_statics.screen_height
        && e->y_root >= swipe_statics.screen_height - w)
        return MSwipeGestureExtension::FromBottom;
    if (e->y_root >= 0 && e->y_root <= w)
        return MSwipeGestureExtension::FromTop;
    if (e->x_root >= 0 && e->x_root <= w)
        return MSwipeGestureExtension::FromLeft;
    if (e->x_root <= swipe_statics.screen_width
        && e->x_root >= swipe_statics.screen_width - w)
        return MSwipeGestureExtension::FromRight;
    return MSwipeGestureExtension::NoSwipe;
}

// FUN_0d930: XCheckIfEvent predicate, motion events of the swipe window.
static Bool isMotionOf(Display *, XEvent *ev, XPointer arg)
{
    return ev->type == MotionNotify && (Window)arg == ev->xany.window;
}

// FUN_0dcbc (also used by quickLaunchBarFinished, endAnimation, startSwipeAnim): send a 32-bit ClientMessage (swipe_statics.minimize_anim_atom) with value to
// cw and to its transient input windows.
static void __attribute__((noinline)) sendMinimizeAnimationMessage(MCompositeWindow *cw, int value)
{
    if (!cw || !cw->window())
        return;
    if (value >= 1 && value <= 99)
        swipe_statics.minimize_anim_active = true;
    else
        swipe_statics.minimize_anim_active = false;
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.message_type = swipe_statics.minimize_anim_atom;
    ev.xclient.window = cw->window();
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = value;
    ev.xclient.data.l[1] = 0;
    XSendEvent(QX11Info::display(), cw->window(), False, NoEventMask, &ev);
    MWindowPropertyCache *pc = cw->propertyCache();
    for (QList<Window>::const_iterator it = pc->transientWindows().begin();
         it != pc->transientWindows().end(); ++it) {
        MCompositeWindow *t = MCompositeWindow::compositeWindow(*it);
        if (t && t->propertyCache()->windowTypeAtom() == ATOM(_NET_WM_WINDOW_TYPE_INPUT)) {
            ev.xclient.window = t->window();
            XSendEvent(QX11Info::display(), t->window(), False, NoEventMask, &ev);
        }
    }
}

bool Finker::recognize(MSwipeGestureExtension::SwipeDirection *dir)
{
    float lo, hi;
    unsigned sx, sy;
    bool horizontal_expected;
    switch (*dir) {
    case MSwipeGestureExtension::FromLeft:
    case MSwipeGestureExtension::FromRight:
        lo = tan_c;
        sy = threshold;
        hi = tan_b;
        sx = par_threshold;
        horizontal_expected = true;
        break;
    case MSwipeGestureExtension::FromTop:
    case MSwipeGestureExtension::FromBottom:
        sy = par_threshold;
        horizontal_expected = false;
        sx = threshold;
        lo = tan_a;
        hi = tan_d;
        break;
    default:
        return false;
    }
    int dx = end.x() - start.x();
    int dy = end.y() - start.y();
    if ((dx * sx) * (dx * sx) + (dy * sy) * (dy * sy) < min_dist2)
        return false;
    bool horizontal;
    if (dx == 0) {
        horizontal = false;
    } else {
        float r = fabsf((float)dy / (float)dx);
        if (r <= lo)
            horizontal = true;
        else if (r >= hi)
            horizontal = false;
        else
            return false;
    }
    if (horizontal != horizontal_expected)
        *dir = MSwipeGestureExtension::NoSwipe;
    return true;
}

void Finker::config(unsigned par_thr, unsigned par_maxangle, unsigned thr, unsigned maxangle)
{
    par_threshold = par_thr;
    threshold = thr;
    min_dist2 = (par_thr * thr) * (par_thr * thr);
    tan_a = tanf(par_maxangle * (M_PI / 180));
    tan_b = tanf((90 - par_maxangle) * (M_PI / 180));
    tan_c = tanf(maxangle * (M_PI / 180));
    tan_d = tanf((90 - maxangle) * (M_PI / 180));
}

qreal MSwipeGestureExtension::swipeProgress(int x, int y)
{
    qreal p;
    switch (swipe_dir) {
    case FromTop:
        p = (qreal)y / swipe_statics.screen_height;
        break;
    case FromLeft:
        p = (qreal)x / swipe_statics.screen_width;
        break;
    case FromRight:
        p = (qreal)(swipe_statics.screen_width - x) / swipe_statics.screen_width;
        break;
    case FromBottom:
        p = (qreal)(swipe_statics.screen_height - y) / swipe_statics.screen_height;
        break;
    default:
        return 0;
    }
    return p < 0 ? 0 : p;
}

bool MSwipeGestureExtension::qlbPreconditionsMet()
{
    MCompositeManager *m = MCOMPMGR;
    if (!swipe_running || swipe_dir != FromRight)
        return false;
    if (!current_app || current_app->propertyCache()->isVirtual())
        return false;
    if (qlb_animation->isActive())
        return false;
    if (m->deviceState().isFlat())
        return getAppRotation(current_app) == 1;
    return m->deviceState().screenTopEdge() == QLatin1String("left");
}

int MSwipeGestureExtension::startSwipeType(XButtonEvent *e) const
{
    SwipeDirection edge = pressEdge(e);
    if (edge == NoSwipe)
        return 0;
    switch (getAppRotation(current_app)) {
    case 3:
        if (edge == FromRight)
            return 3;
        if (edge == FromLeft)
            return e->y <= swipe_statics.screen_height / 2 ? 1 : 2;
        return 0;
    case 1:
        if (edge == FromLeft)
            return 3;
        if (edge == FromRight)
            return e->y > swipe_statics.screen_height / 2 ? 1 : 2;
        return 0;
    case 2:
        if (edge == FromBottom)
            return 3;
        if (edge == FromTop)
            return e->x > swipe_statics.screen_width / 2 ? 1 : 2;
        return 0;
    default:
        if (edge == FromTop)
            return 3;
        if (edge == FromBottom)
            return e->x > swipe_statics.screen_width / 2 ? 2 : 1;
        return 0;
    }
}

bool MSwipeGestureExtension::canStartSwipe()
{
    MCompositeWindow *cw = 0;
    if (current_app) {
        Window lvp = current_app->lastVisibleParent();
        if (lvp)
            cw = MCompositeWindow::compositeWindow(lvp);
    }
    if (!cw)
        cw = current_app;
    if (!cw || !cw->propertyCache())
        return false;
    if (!desktopWindow() && !desktopRolePlayer(cw, false))
        return false;
    if (cw->window() == desktopWindow()
        && current_app->propertyCache()->windowType() == MCompAtoms::INPUT)
        return false;
    if (cw->propertyCache()->cannotMinimize() > 0)
        return false;
    if (cw->propertyCache()->meegoStackingLayer() == 1)
        return false;
    if (cw->propertyCache()->isOverrideRedirect())
        return false;
    if (cw->propertyCache()->windowTypeAtom() == ATOM(_NET_WM_WINDOW_TYPE_DIALOG))
        return false;
    return cw->propertyCache()->windowTypeAtom() != ATOM(_NET_WM_WINDOW_TYPE_MENU);
}

int MSwipeGestureExtension::get_swipe_action()
{
    if (swipe_dir == NoSwipe)
        return 0;
    const char *keys[] = { "swipe-action-right", "swipe-action-down",
                           "swipe-action-left", "swipe-action-up" };
    int rot;
    if (MCOMPMGR->deviceState().isFlat())
        rot = getAppRotation(current_app);
    else
        rot = getDeviceRotation();
    QString action = MCOMPMGR->config(keys[(rot + swipe_dir) % 4]).toString();
    if (action == QLatin1String("close"))
        return (swipe_dir == FromLeft || swipe_dir == FromTop) ? 2 : 1;
    if (action == QLatin1String("switcher"))
        return 4;
    if (action == QLatin1String("launcher"))
        return 3;
    if (action == QLatin1String("events"))
        return 5;
    return 1;
}

bool MSwipeGestureExtension::motionEvent(Window w, int x, int y, bool compress)
{
    if (compress && w == swipe_window) {
        if (qlb_animation->isActive()) {
            qlb_animation->motionEvent(x, y);
            return true;
        }
        if (w == swipe_window) {
            XEvent ev;
            while (XCheckIfEvent(QX11Info::display(), &ev, isMotionOf, (XPointer)swipe_window) == True) {
                x = ev.xmotion.x_root;
                y = ev.xmotion.y_root;
            }
        }
    }
    Finker *fk = finker;
    fk->end = QPoint(x, y);

    bool ret;
    if (!swipe_running && !lockscreen_wait && w == swipe_window && button_down) {
        if (current_app && fk->recognize(&swipe_dir)) {
            if (swipe_dir == NoSwipe) {
                Display *dpy = QX11Info::display();
                int axes[5] = { x, y, 30, 30, 0 };
                swipeFakeDeviceButton(dpy, touch_device, False, axes, 5);
                XUnmapWindow(dpy, swipe_window);
                bool tracking = input_tracker->record(current_app->window());
                swipeFakeDeviceButton(dpy, touch_device, True, axes, 5);
                if (!tracking)
                    XMapWindow(dpy, swipe_window);
                else
                    connect(input_tracker, SIGNAL(fingerReleased()), this, SLOT(remapSwipeWindow()));
                XFlush(dpy);
                swipe_type = 0;
                button_down = false;
                swipe_running = false;
            } else if (canStartSwipe() && current_app->window() != desktopWindow()) {
                swipe_accepted = true;
                if (!current_app->propertyCache()->isLockScreen())
                    swipe_action = get_swipe_action();
                switch (swipe_action) {
                case 4: switch_to_view(0); break;
                case 5: switch_to_view(2); break;
                case 3: switch_to_view(1); break;
                }
                setupCurrentAppAnimation(current_app, swipe_action == 2, true);
                if (current_app->propertyCache()->isLockScreen()) {
                    lockscreen_window = current_app;
                    connect(lockscreen_window, SIGNAL(damageReceived(MCompositeWindow*)),
                            this, SLOT(damageReceived(MCompositeWindow*)), Qt::UniqueConnection);
                    lockscreen_wait = 1;
                    MCompositeManager *m = MCOMPMGR;
                    if (!m->isCompositing()) {
                        m->enableCompositing(true);
                        lockscreen_wait++;
                    }
                    sendMinimizeAnimationMessage(lockscreen_window, 1);
                    XFlush(QX11Info::display());
                } else {
                    startSwipeAnim(true);
                }
            }
        }
        ret = true;
    } else {
        if (compress && w == swipe_window && button_down) {
            int start_x = fk->start.x();
            if (qlbPreconditionsMet()
                && abs(x - start_x) >= configInt("quick-launch-bar-open-threshold"))
                qlb_timer.start();
        }
        ret = false;
    }

    if (((swipe_running && swipe_type == 3) || ((w == swipe_window || ret) && swipe_running)) && (button_down || swipe_type == 3)) {
        if (parallel_anim->state() != QAbstractAnimation::Running) {
            if (qlb_timer.isActive() && x != finker->end.x())
                qlb_timer.start();
            if (!progress_timer.isActive())
                progress_timer.start();
            ret = true;
        }
    }
    return ret;
}

bool MSwipeGestureExtension::buttonEvent(XButtonEvent *e)
{
    if (qlb_animation->isActive()) {
        qlb_animation->buttonEvent(e);
        return true;
    }
    if (e->type == ButtonPress) {
        if (e->window != swipe_window)
            return false;
        button_down = true;
        finker->end = QPoint(e->x_root, e->y_root);
        finker->start = finker->end;
        swipe_dir = pressEdge(e);
        return true;
    }
    if (e->type != ButtonRelease || e->window != swipe_window)
        return false;

    lockscreen_wait = 0;
    qlb_timer.stop();
    if (qlbPreconditionsMet() && !configInt("qlb-deskillmanned")
        && e->x_root > swipe_statics.screen_width * configReal("qlb-lower-x-factor")
        && e->x_root < swipe_statics.screen_width * configReal("qlb-upper-x-factor")) {
        button_down = false;
        ignore_next_release = false;
        quickLaunchBarTimerTimeout();
        return true;
    }
    motionEvent(e->window, e->x_root, e->y_root, false);
    if (parallel_anim->appWindow() && swipe_running && swipe_type == 1) {
        if (progress_timer.isActive()) {
            progress_timer.stop();
            swipeAway();
        }
        QGraphicsItem *item = app_group;
        if (!item)
            item = parallel_anim->appWindow();
        qreal sign = 1, d, size, factor;
        switch (swipe_dir) {
        case FromBottom:
            sign = -1;
        case FromTop:
            d = sign;
            if (item)
                d *= item->pos().y();
            size = swipe_statics.screen_height;
            factor = configReal("cancel-short-edge-swipe");
            break;
        case FromRight:
            sign = -1;
        case FromLeft:
            d = sign;
            if (item)
                d *= item->pos().x();
            size = swipe_statics.screen_width;
            factor = configReal("cancel-long-edge-swipe");
            break;
        default:
            d = sign;
            size = factor = 0;
            break;
        }
        if (!swipe_accepted)
            factor -= 1;
        if (swipe_dir != NoSwipe) {
            if (size * factor < d) {
                if (swipe_accepted)
                    last_swipe_dir = swipe_dir;
                if (swipe_action == 2) {
                    if (MCompositeWindow *a = parallel_anim->appWindow())
                        forceSkippingTaskbar(a, true);
                    MCOMPMGR->playFeedback("priority2_close");
                }
                parallel_anim->setDirection(QAbstractAnimation::Forward);
            } else {
                swipe_accepted = false;
                parallel_anim->setDirection(QAbstractAnimation::Backward);
            }
        }
        if (parallel_anim->state() == QAbstractAnimation::Paused)
            parallel_anim->resume();
    } else if (!ignore_next_release && current_app && !swipe_running && button_down && !current_app->propertyCache()->isVirtual()) {
        QPoint p(e->x_root, e->y_root);
        synthButtonEvent(&finker->end, &p);
    }
    button_down = false;
    ignore_next_release = false;
    return true;
}
