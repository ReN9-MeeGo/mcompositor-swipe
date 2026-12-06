// Animation, window tracking and set-up part of MSwipeGestureExtension: the rest of the
// original mswipegestureextension.cpp. Not built into the override library, where the
// original's own copies of these functions stay in use.
//
// GCC 4.4 emits a unit's functions in roughly reverse source order, so these are written
// in reverse of the original .text order.
#include <QtOpenGL>
#include <QDebug>
#include <QDesktopWidget>
#include <QElapsedTimer>
#include <QSet>
#include <QX11Info>
#include <mcompositemanager.h>
#include <mcompositewindow.h>
#include <mcompositewindowgroup.h>
#include <mtexturepixmapitem.h>
#include <mcompositewindowanimation.h>
#include <mwindowpropertycache.h>
#include <mstatusbartexture.h>
#include <mdevicestate.h>
#include <mcompatoms_p.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/shape.h>
#include <X11/extensions/Xdamage.h>
#include "mswipegestureextension.h"
#include "mswipeanimation.h"
#include "mdimeffect.h"
#include "mdropshadoweffect.h"
#include "minputeventtracker.h"
#include "swipe/swipestatics.h"
#include "swipe/stubs.h"

float myEasingFunctionH(float progress);
float myEasingFunctionV(float progress);
float myAppDimEasingFunction(float progress);

// The application's "pos" animation. While the finger is down the extension drives it by
// hand (swipeProgress()); on release it is resumed and runs to the end on its own.
class MWindowPosAnimation : public QPropertyAnimation
{
public:
    MWindowPosAnimation(MSwipeGestureExtension *extension)
        : QPropertyAnimation(extension), starting(false)
    {
        setPropertyName("pos");
        ext = extension;
    }

    MSwipeGestureExtension *ext;    // 0x08
    bool starting;                  // 0x0c startSwipeAnim() is starting the group paused

protected:
    void updateCurrentValue(const QVariant &value)
    {
        QPropertyAnimation::updateCurrentValue(value);
        // closing: the application dims as it goes
        if (ext->swipe_action == 2) {
            QPointF p = value.toPointF();
            qreal progress = ext->swipeProgress(p.x(), p.y());
            ext->app_dim->setCurrentTime(progress * ext->app_dim->duration());
        }
    }

    void updateState(QAbstractAnimation::State newState, QAbstractAnimation::State oldState)
    {
        MSwipeParallelAnimation *group = static_cast<MSwipeParallelAnimation *>(parent());
        if (!starting && oldState == QAbstractAnimation::Paused
            && newState == QAbstractAnimation::Running) {
            // Released: run the rest of the way from where the finger left it.
            QVariant pos = currentValue();
            qreal progress = (qreal)currentTime() / (qreal)totalDuration();
            ext->setTotalDuration(configInt("released-swipe-duration"));
            if (direction() == QAbstractAnimation::Forward) {
                ext->setHomePath(MSwipeGestureExtension::HomeZoomIn, progress);
            } else {
                ext->setHomePath(MSwipeGestureExtension::HomeZoomOutReversed, progress);
                setEndValue(startValue());
            }
            setStartValue(pos);
            ext->setupValues(progress, direction() == QAbstractAnimation::Forward);
            group->setDirection(QAbstractAnimation::Forward);
            group->setCurrentTime(0);
            group->setEasingCurve(easingCurve(), QEasingCurve(QEasingCurve::OutQuint));
        } else if (!starting && oldState == QAbstractAnimation::Stopped
                   && newState == QAbstractAnimation::Running) {
            group->setEasingCurve(easingCurve(), QEasingCurve(QEasingCurve::OutQuint));
        } else if (oldState == QAbstractAnimation::Running
                   && newState == QAbstractAnimation::Paused) {
            group->setEasingCurve(easingCurve(), QEasingCurve(QEasingCurve::Linear));
        }
        QPropertyAnimation::updateState(newState, oldState);
    }
};

// dont_iconify has no setter in MWindowPropertyCache.
struct PropertyCacheAccess : MWindowPropertyCache
{
    static void setDontIconify(MWindowPropertyCache *pc, bool d)
    {
        static_cast<PropertyCacheAccess *>(pc)->dont_iconify = d;
    }
};

static inline MSwipeGestureExtension::SwipeDirection reverseOf(
    MSwipeGestureExtension::SwipeDirection d)
{
    switch (d) {
    case MSwipeGestureExtension::FromLeft: return MSwipeGestureExtension::FromRight;
    case MSwipeGestureExtension::FromTop: return MSwipeGestureExtension::FromBottom;
    case MSwipeGestureExtension::FromRight: return MSwipeGestureExtension::FromLeft;
    case MSwipeGestureExtension::FromBottom: return MSwipeGestureExtension::FromTop;
    default: return MSwipeGestureExtension::FromBottom;
    }
}

MCompositeManagerExtension *NokiaSwipeExtension::create()
{
    return new MSwipeGestureExtension;
}

static void setConfigDefaults();

MSwipeGestureExtension::MSwipeGestureExtension(QObject *parent)
    : MCompositeManagerExtension(parent),
      home_pos(0), home_scale(0), home_dim(0), parallel_anim(0), app_pos(0), dim_effect(0),
      app_dim(0), app_group(0), desktop_group(0), swipe_rects(0), swipe_dir(NoSwipe),
      last_swipe_dir(NoSwipe), swipe_running(false), swipe_type(0), swipe_accepted(true),
      lockscreen_wait(0), button_down(false), ignore_next_release(false), swipe_action(1),
      saved_desktop_view(-1), xi_pressed(false), dock_pc(0)
{
    // The touch screen, for replaying touches that were not swipes (XTest).
    int n_devices = 0;
    XDeviceInfo *devices = XListInputDevices(QX11Info::display(), &n_devices);
    XID touch_id = 0;
    int i;
    for (i = 0; i < n_devices; ++i) {
        if (!strncmp(devices[i].name, "Atmel", 5)) {
            touch_id = devices[i].id;
            break;
        }
    }
    XFreeDeviceList(devices);
    if (i == n_devices) {
        qWarning("%s: Couldn't find touchscreen.", __func__);
        touch_device = 0;
    } else {
        touch_device = XOpenDevice(QX11Info::display(), touch_id);
    }

    swipe_statics.transition_atom = XInternAtom(QX11Info::display(), "_MEEGOTOUCH_TRANSITION",
                                                False);
    swipe_statics.screen_height = QApplication::desktop()->height();
    swipe_statics.screen_width = QApplication::desktop()->width();
    swipe_statics.easing_h = (qreal)50 / swipe_statics.screen_width;
    swipe_statics.easing_v = (qreal)50 / swipe_statics.screen_height;
    MCompositeManager *m = MCOMPMGR;
    connect(m, SIGNAL(windowBound(MCompositeWindow*)),
            this, SLOT(initializedWindow(MCompositeWindow*)));
    connect(&m->deviceState(), SIGNAL(displayStateChange(bool)), this, SLOT(displayOff(bool)));
    connect(&m->deviceState(), SIGNAL(screenTopEdgeChange(const QString &)),
            this, SLOT(screenTopEdge(const QString &)));
    connect(&progress_timer, SIGNAL(timeout()), this, SLOT(swipeAway()));
    progress_timer.setInterval(10);
    progress_timer.setSingleShot(true);

    portrait_transform.rotate(90);
    portrait_transform.translate(0, -swipe_statics.screen_height);
    portrait_transform = portrait_transform.inverted();

    swipe_statics.minimize_anim_atom = XInternAtom(QX11Info::display(),
                                                   "_MEEGOTOUCH_MINIMIZE_ANIMATION", False);
    swipe_statics.desktop_view_atom = XInternAtom(QX11Info::display(),
                                                  "_MEEGOTOUCH_DESKTOP_VIEW", False);
    setConfigDefaults();

    qlb_animation = new MQuickLaunchBarAnimation(this);
    connect(qlb_animation, SIGNAL(quickLaunchBarIsDone(bool)),
            this, SLOT(quickLaunchBarFinished(bool)));
    qlb_timer.setInterval(configInt("quick-launch-bar-timeout-ms"));
    qlb_timer.setSingleShot(true);
    connect(&qlb_timer, SIGNAL(timeout()), this, SLOT(quickLaunchBarTimerTimeout()));
    connect(this, SIGNAL(currentAppChanged(Qt::HANDLE)), this, SLOT(setCurrentApp(Qt::HANDLE)));
    sbtex = MStatusBarTexture::instance();

    // The swipe window: an input-only window over the screen edges (setupSwipeArea()).
    XSetWindowAttributes attrs;
    attrs.override_redirect = True;
    swipe_window = XCreateWindow(QX11Info::display(), RootWindow(QX11Info::display(), 0),
                                 0, 0, swipe_statics.screen_width, swipe_statics.screen_height,
                                 0, CopyFromParent, InputOnly, CopyFromParent,
                                 CWOverrideRedirect, &attrs);
    XWMHints *hints = XAllocWMHints();
    hints->flags = InputHint;
    hints->input = False;
    XSetWMHints(QX11Info::display(), swipe_window, hints);
    XFree(hints);
    XStoreName(QX11Info::display(), swipe_window, "MCompositor swipe");
    XSelectInput(QX11Info::display(), swipe_window,
                 ButtonPressMask | ButtonReleaseMask | Button1MotionMask);
    XMapWindow(QX11Info::display(), swipe_window);
    XFixesSetWindowShapeRegion(QX11Info::display(), swipe_window, ShapeBounding, 0, 0, None);
    setupSwipeArea(true);
    initAnimation();

    input_tracker = new MInputEventTracker(this, XOpenDisplay(0));
    finker = new Finker();
    finker->config(configInt("swipe-parallel-threshold"), configInt("swipe-parallel-maxangle"),
                   configInt("swipe-threshold"), configInt("swipe-maxangle"));

    int damage_event, damage_error;
    XDamageQueryExtension(QX11Info::display(), &damage_event, &damage_error);
    swipe_statics.damage_event_base = damage_event;
    listenXEventType(damage_event + XDamageNotify);
    listenXEventType(MotionNotify);
    listenXEventType(ButtonRelease);
    listenXEventType(ButtonPress);
    listenXEventType(MapNotify);
    listenXEventType(UnmapNotify);
    listenXEventType(ConfigureNotify);
    listenXEventType(PropertyNotify);
    listenXEventType(ClientMessage);

    int xi_event, xi_error;
    XQueryExtension(QX11Info::display(), "XInputExtension", &xi_opcode, &xi_event, &xi_error);
    int major = 2, minor = 0;
    if (XIQueryVersion(QX11Info::display(), &major, &minor) == BadRequest) {
        qCritical() << "XInput2 not available";
    } else {
        swipe_statics.abs_mt_position_x = XInternAtom(QX11Info::display(),
                                                      "Abs MT Position X", False);
        swipe_statics.abs_mt_position_y = XInternAtom(QX11Info::display(),
                                                      "Abs MT Position Y", False);
        swipe_statics.abs_mt_tracking_id = XInternAtom(QX11Info::display(),
                                                       "Abs MT Tracking ID", False);
        swipe_statics.rel_x = XInternAtom(QX11Info::display(), "Rel X", False);
        swipe_statics.rel_y = XInternAtom(QX11Info::display(), "Rel Y", False);
        listenXEventType(GenericEvent);

        int n = 0;
        XIDeviceInfo *info = XIQueryDevice(QX11Info::display(), XIAllMasterDevices, &n);
        if (info) {
            for (int j = 0; j < n; ++j) {
                if (info[j].use == XIMasterPointer) {
                    int n_master = 0;
                    xi_master = XIQueryDevice(QX11Info::display(), info[j].deviceid, &n_master);
                    break;
                }
            }
            XIFreeDeviceInfo(info);
        }
        if (!xi_master)
            qFatal("No master device");
        unsigned char bits[2] = { 0, 0 };
        XISetMask(bits, XI_DeviceChanged);
        XISetMask(bits, XI_ButtonPress);
        XISetMask(bits, XI_ButtonRelease);
        XISetMask(bits, XI_Motion);
        XIEventMask mask;
        mask.deviceid = xi_master->deviceid;
        mask.mask_len = sizeof(bits);
        mask.mask = bits;
        XISelectEvents(QX11Info::display(), swipe_window, &mask, 1);
    }
    ungrab_grab_delay = m->configInt("ungrab-grab-delay");
}

void MSwipeGestureExtension::screenTopEdge(const QString &top_edge)
{
    // the quick launch bar is laid out for the top edge on the left
    if (qlb_animation->isActive() && !(top_edge == "left"))
        qlb_animation->closeAnimation();
}

// Touch screen lock: unlocking slides the lock screen out like a swipe.
void MSwipeGestureExtension::setupTSLockAnimation(MCompositeWindow *cw)
{
    if (swipe_running || !current_app || cw != current_app || !canStartSwipe())
        return;
    parallel_anim->removeAnimation(app_pos);
    swipe_accepted = true;
    swipe_action = 1;
    setupCurrentAppAnimation(cw, true, false);
    startSwipeAnim(true);
    swipe_running = true;
    swipe_type = 3;
    swipe_dir = FromRight;
}

bool MSwipeGestureExtension::windowRestored(MCompositeWindow *cw)
{
    if (cw->isNewlyMapped()
        || (swipe_running && (swipe_type == 1 || swipe_type == 2) && !swipe_accepted
            && parallel_anim->appWindow() == cw))
        return false;
    finishAnyOldAnimation();
    swipe_accepted = false;
    qlb_timer.stop();
    // come back in from where it was swiped away to
    swipe_dir = reverseOf(last_swipe_dir);
    cw->setUntransformed();
    setupCurrentAppAnimation(cw, false, false);
    cw->setVisible(true);
    cw->setOpacity(1.0);
    parallel_anim->setDirection(QAbstractAnimation::Forward);
    startSwipeAnim(false);
    return true;
}

bool MSwipeGestureExtension::windowShown(MCompositeWindow *cw)
{
    swipe_accepted = false;
    swipe_dir = reverseOf(last_swipe_dir);
    setupCurrentAppAnimation(cw, false, false);
    cw->setOpacity(1.0);
    parallel_anim->setDirection(QAbstractAnimation::Forward);
    startSwipeAnim(false);
    if (parallel_anim->state() == QAbstractAnimation::Running) {
        swipe_type = 2;
        swipe_running = true;
    }
    return true;
}

bool MSwipeGestureExtension::windowIconified(MCompositeWindow *cw, bool b)
{
    if (cw->propertyCache()->isLockScreen() || (b && swipe_action == 2))
        return true;
    finishAnyOldAnimation();
    swipe_accepted = true;
    if (last_swipe_dir == NoSwipe)
        swipe_dir = cw->propertyCache()->orientationAngle() % 180 ? FromTop : FromRight;
    else
        swipe_dir = last_swipe_dir;
    if (b) {
        swipe_running = true;
        swipe_type = 4;
    }
    setupCurrentAppAnimation(cw, false, false);
    cw->setOpacity(1.0);
    parallel_anim->setDirection(QAbstractAnimation::Forward);
    startSwipeAnim(false);
    if (b && parallel_anim->state() == QAbstractAnimation::Running) {
        swipe_type = 4;
        swipe_running = true;
    }
    return true;
}

// Sets up the application (and what is shown behind it) for a swipe out, or for coming
// back in when the swipe is not accepted.
void MSwipeGestureExtension::setupCurrentAppAnimation(MCompositeWindow *cw, bool closing,
                                                      bool by_gesture)
{
    if (!cw || !cw->propertyCache())
        return;
    finishAnyOldAnimation();
    MCompositeManager *m = MCOMPMGR;

    // What is shown behind the application while it moves.
    MCompositeWindow *player = 0;
    if (swipe_accepted && swipe_type == 4) {
        if (!m->stackingList().isEmpty()
            && cw->behind() != MCompositeWindow::compositeWindow(desktopWindow()))
            player = cw->behind();
    } else if (!m->stackingList().isEmpty()) {
        player = swipe_accepted ? desktopRolePlayer(cw, closing) : topmostApp(cw);
    }
    MCompositeWindow *desktop;
    bool decorated;
    if (player) {
        player->setVisible(true);
        player->updateWindowPixmap();
        desktop = setupDesktopAnimation(player);
        if (MCompositeWindowAnimation *a = cw->windowAnimator()) {
            connect(a, SIGNAL(animationStarted(MCompositeWindowAnimation*)),
                    this, SLOT(animationStarted(MCompositeWindowAnimation*)));
            connect(a, SIGNAL(animationStopped(MCompositeWindowAnimation*)),
                    this, SLOT(animationStopped(MCompositeWindowAnimation*)));
        }
        MCompositeWindow *home = MCompositeWindow::compositeWindow(desktopWindow());
        if (desktop != home) {
            MWindowPropertyCache *pc = desktop->propertyCache();
            if ((!pc->hasAlpha() || pc->opaqueWindow()) && !(desktop->opacity() < 1.0) && home)
                home->setVisible(false);
        }
        if (desktop->needDecoration() && desktop->status() != MCompositeWindow::Hung) {
            decorated = true;
            setHomePath(HomeZoomOutDecorated, 0);
        } else {
            decorated = false;
        }
    } else {
        MCompositeWindow *home = MCompositeWindow::compositeWindow(desktopWindow());
        desktop = 0;
        decorated = false;
        if (home) {
            dim_effect->installEffect(home);
            setupDesktopAnimation(home);
            home->updateWindowPixmap();
        }
    }

    // The window that casts the shadow: a virtual keyboard's application.
    MCompositeWindow *shadowed = cw;
    if (cw->propertyCache()->windowType() == MCompAtoms::INPUT) {
        MCompositeWindow *t = MCompositeWindow::compositeWindow(
            cw->propertyCache()->transientFor());
        if (t && t->propertyCache()->isMapped())
            shadowed = t;
    }
    // Transient windows move with their parent.
    Window parent_win = cw->lastVisibleParent();
    MCompositeWindow *parent = MCompositeWindow::compositeWindow(parent_win);
    if (parent && parent_win && parent != parallel_anim->desktopWindow()) {
        MWindowPropertyCache *ppc = parent->propertyCache();
        if (!ppc->isInputOnly() && !ppc->isOverrideRedirect() && !ppc->noAnimations()
            && ppc->windowTypeAtom() != ATOM(_NET_WM_WINDOW_TYPE_MENU)
            && ppc->windowTypeAtom() != ATOM(_NET_WM_WINDOW_TYPE_DIALOG)
            && !cw->propertyCache()->invokedBy()) {
            Window t = cw->propertyCache()->transientFor();
            if (cw->propertyCache()->windowTypeAtom() == ATOM(_NET_WM_WINDOW_TYPE_INPUT) && t)
                cw = MCompositeWindow::compositeWindow(t);
            else
                cw = parent;
        }
    }
    cw->setNewlyMapped(false);
    cw->setVisible(true);

    // Hide everything else but the decorator.
    MCompositeWindow *home = desktop ? desktop
                                     : MCompositeWindow::compositeWindow(desktopWindow());
    if (!m->stackingList().isEmpty() && swipe_type != 4) {
        QList<Window>::const_iterator it = m->stackingList().end();
        do {
            --it;
            MCompositeWindow *w = MCompositeWindow::compositeWindow(*it);
            if (w && w->propertyCache() && w->propertyCache()->isMapped()
                && w->propertyCache()->windowType() != MCompAtoms::NOTIFICATION
                && w->isVisible() && !w->propertyCache()->isDecorator()
                && w != cw && w != home)
                w->QGraphicsItem::setVisible(false);
        } while (it != m->stackingList().begin());
    }

    // A decorated application is drawn below the decorator.
    int x_offset = 0, y_offset = 0;
    if (cw->needDecoration() && cw->status() != MCompositeWindow::Hung
        && !cw->propertyCache()->netWmState().contains(ATOM(_NET_WM_STATE_FULLSCREEN))
        && m->decoratorWindow()) {
        int rotation = getAppRotation(cw);
        if (rotation == 0) {
            y_offset = m->availableRect().y();
            shadow_effect->setYOffset(y_offset);
        } else if (rotation == 1) {
            x_offset = m->availableRect().x();
        }
    }

    MCompositeWindow *target = cw;
    MWindowPropertyCache *pc = cw->propertyCache();
    for (QList<Window>::const_iterator it = pc->transientWindows().begin();
         it != pc->transientWindows().end(); ++it) {
        MCompositeWindow *t = MCompositeWindow::compositeWindow(*it);
        if (t && t->propertyCache()->isMapped() && t->paintedAfterMapping()
            && !t->propertyCache()->invokedBy()) {
            if (!app_group) {
                app_group = new MCompositeWindowGroup(static_cast<MTexturePixmapItem *>(cw));
                target = app_group;
            }
            addWithTransientsToWindowGroup(app_group, t);
        }
    }
    if (app_group)
        app_group->updateWindowPixmap();
    shadow_effect->installEffect(target);
    app_pos->setTargetObject(0);
    app_pos->setTargetObject(target);
    if (home)
        home->setZValue(m->stackingList().size());
    target->setZValue(m->stackingList().size() + 1);
    setupStatusbarAnimation(desktop, shadowed, dim_effect, shadow_effect, sb_dim_in, sb_dim_out);
    shadow_effect->setAppWindow(shadowed);
    shadow_effect->setEnabled(false);
    parallel_anim->setAppWindow(cw);
    shadow_effect->setYOffset(0);
    sbtex->updatePixmap();

    // Sheets slide along the long edge.
    if (!by_gesture && cw->propertyCache()->windowType() == MCompAtoms::SHEET) {
        bool landscape = cw->propertyCache()->orientationAngle() % 180 == 0;
        if (swipe_accepted)
            swipe_dir = landscape ? FromTop : FromLeft;
        else
            swipe_dir = landscape ? FromBottom : FromRight;
    }
    QPointF start, end;
    switch (swipe_dir) {
    case FromLeft:
        if (swipe_accepted)
            end.setX(swipe_statics.screen_width);
        else
            start.setX(-swipe_statics.screen_width);
        break;
    case FromTop:
        if (swipe_accepted)
            end.setY(swipe_statics.screen_height);
        else
            start.setY(-swipe_statics.screen_height);
        break;
    case FromRight:
        if (swipe_accepted)
            end.setX(-swipe_statics.screen_width);
        else
            start.setX(swipe_statics.screen_width);
        break;
    case FromBottom:
        if (swipe_accepted)
            end.setY(-swipe_statics.screen_height);
        else
            start.setY(swipe_statics.screen_height);
        break;
    default:
        break;
    }
    QPointF offset(x_offset, y_offset);
    start += offset;
    end += offset;
    app_pos->setStartValue(start);
    app_pos->setEndValue(end);

    if (!swipe_accepted) {
        shadow_effect->setShadowDirection(swipe_dir == NoSwipe ? NoSwipe : reverseOf(swipe_dir));
        setReverseDesktopZoom(true, false);
    } else {
        shadow_effect->setShadowDirection(NoSwipe);
        setReverseDesktopZoom(false, decorated);
    }
    if (cw->isNewlyMapped())
        target->setPos(start);
}

// The lock screen started to animate: start the swipe once it has been drawn.
void MSwipeGestureExtension::damageReceived(MCompositeWindow *cw)
{
    if (cw != lockscreen_window || --lockscreen_wait)
        return;
    startSwipeAnim(true);
    MCOMPMGR->servergrab.commit();
    lockscreen_window = 0;
    disconnect(cw, SIGNAL(damageReceived(MCompositeWindow*)),
               this, SLOT(damageReceived(MCompositeWindow*)));
}

void MSwipeGestureExtension::startSwipeAnim(bool paused)
{
    emit enabledChanged(true);
    swipe_running = true;
    swipe_type = 1;
    MCompositeManager *m = MCOMPMGR;
    if (!m->isCompositing())
        m->enableCompositing(true);
    MCompositeWindow *cw = parallel_anim->appWindow();
    if (swipe_accepted && cw && !cw->propertyCache()->isLockScreen())
        sendMinimizeAnimationMessage(cw, 1);
    if (parallel_anim->state() == QAbstractAnimation::Stopped) {
        if (paused) {
            // started paused: motionEvent() sets the progress
            parallel_anim->setDirection(QAbstractAnimation::Forward);
            app_pos->starting = true;
            parallel_anim->start();
            app_pos->starting = false;
            parallel_anim->pause();
        } else {
            parallel_anim->start();
        }
        MCompositeWindow *d = parallel_anim->desktopWindow();
        if (d && d->windowObscured())
            d->setWindowObscured(false);
    }
    if (swipe_action == 2) {
        app_dim->start();
        app_dim->pause();
    }
    if (parallel_anim->state() == QAbstractAnimation::Stopped)
        endAnimation();
    if (!cw || cw->propertyCache()->isVirtual() || cw->propertyCache()->videoOverlay())
        return;
    m->servergrab.commit();
    if (paused)
        grab_timer.start();
}

void MSwipeGestureExtension::displayOff(bool is_off_now)
{
    if (!is_off_now)
        return;
    if (lockscreen_window) {
        disconnect(lockscreen_window, SIGNAL(damageReceived(MCompositeWindow*)),
                   this, SLOT(damageReceived(MCompositeWindow*)));
        lockscreen_window = 0;
        lockscreen_wait = 0;
    }
    if (qlb_animation->isActive()) {
        qlb_animation->closeAnimation();
        qlb_animation->endAnimationNow();
    }
    if (!swipe_running)
        return;
    finishAnyOldAnimation();
}

void MSwipeGestureExtension::setCurrentApp(Qt::HANDLE window)
{
    if (button_down && current_app && !current_app->lastVisibleParent()
        && current_app->window() != window)
        finishAnyOldAnimation();
    next_app = MCompositeWindow::compositeWindow(window);
    current_app = next_app;
    // The topmost mapped transient is the one that gets the swipe.
    if (current_app) {
        const QList<Window> &transients = current_app->propertyCache()->transientWindows();
        if (!transients.isEmpty()) {
            MCompositeWindow *t = MCompositeWindow::compositeWindow(transients.last());
            if (t && t->isMapped()) {
                current_app = t;
                window = transients.last();
            }
        }
    }
    MCompositeManager *m = MCOMPMGR;
    if (!m->stackingList().isEmpty()) {
        for (int i = m->stackingList().size() - 1; i >= 0; --i) {
            MCompositeWindow *cw = MCompositeWindow::compositeWindow(m->stackingList().at(i));
            if (!cw || !cw->propertyCache() || !cw->propertyCache()->isMapped())
                continue;
            if (cw->window() == window || cw->window() == desktopWindow())
                break;
            // a virtual window above the application gets the swipe instead
            if (cw->propertyCache()->isVirtual()) {
                current_app = cw;
                window = cw->window();
                break;
            }
            if (cw->propertyCache()->isDecorator()
                || cw->propertyCache()->windowType() == MCompAtoms::DOCK
                || cw->propertyCache()->windowType() == MCompAtoms::NOTIFICATION) {
                window = cw->window();
                break;
            }
        }
    }
    // The swipe window is kept above the application.
    MWindowPropertyCache *pc = m->propCaches().value(swipe_window);
    if (!current_app) {
        if (pc && pc == dock_pc)
            static_cast<MDockPropertyCache *>(pc)->setTransientFor(0);
        m->setWindowState(swipe_window, IconicState);
        m->positionWindow(swipe_window, MCompositeManager::STACK_BOTTOM);
    } else {
        m->setWindowState(swipe_window, NormalState);
        if (pc && pc == dock_pc)
            static_cast<MDockPropertyCache *>(pc)->setTransientFor(window);
        m->positionWindow(swipe_window, MCompositeManager::STACK_TOP);
        setupSwipeArea(false);
    }

    MCompositeWindow *qlb_app = qlb_animation->app;
    if (qlb_app) {
        if (qlb_app->type() == MCompositeWindowGroup::Type
            && static_cast<MCompositeWindowGroup *>(qlb_app)->topWindow() == next_app)
            return;
        qlb_app = qlb_animation->app;
    }
    if (current_app != qlb_app) {
        qlb_timer.stop();
        if (qlb_animation->isActive())
            qlb_animation->closeAnimation();
    }
    if (current_app && !current_app->propertyCache()->isVirtual()
        && current_app->window() != desktopWindow())
        qlb_animation->setApp(current_app);
    else
        qlb_animation->setApp(0);
}

void MSwipeGestureExtension::finishAnyOldAnimation()
{
    if (parallel_anim->state() == QAbstractAnimation::Running) {
        parallel_anim->setCurrentTime(parallel_anim->duration());
        parallel_anim->stop();
        button_down = false;
    }
    if (parallel_anim->state() == QAbstractAnimation::Paused) {
        // a swipe in progress is cancelled
        parallel_anim->setCurrentTime(0);
        parallel_anim->stop();
        swipe_accepted = !swipe_accepted;
        endAnimation();
        button_down = false;
    }
}

void MSwipeGestureExtension::endAnimation()
{
    emit enabledChanged(false);
    MCompositeWindow *cw = parallel_anim->appWindow();
    MCompositeManager *m = MCOMPMGR;
    m->setDisableRedrawingDueToDamage(false);
    if (cw && cw->propertyCache() && swipe_accepted) {
        // The application went away.
        unsigned layer = cw->propertyCache()->meegoStackingLayer();
        MCompositeWindow::update();
        bool lowered = false;
        if (!cw->propertyCache()->isLockScreen()) {
            if (swipe_action == 2 && (unsigned)swipe_dir < 2) {
                // closed: lower it with its parents first
                Window p = m->getLastVisibleParent(cw->propertyCache());
                MCompositeWindow *w = p ? MCompositeWindow::compositeWindow(p) : cw;
                m->setWindowState(w->window(), IconicState);
                m->positionWindow(w->window(), MCompositeManager::STACK_BOTTOM);
                closeWindowAndParents(cw);
                lowered = true;
            }
            if (layer != 1) {
                if (swipe_type != 4) {
                    m->iconifyApps();
                    for (Window w = cw->propertyCache()->invokedBy(); w; ) {
                        m->positionWindow(w, MCompositeManager::STACK_BOTTOM);
                        MCompositeWindow *i = MCompositeWindow::compositeWindow(w);
                        if (!i || !i->propertyCache())
                            break;
                        w = i->propertyCache()->invokedBy();
                    }
                    m->positionWindow(cw->window(), MCompositeManager::STACK_BOTTOM);
                    m->exposeSwitcher();
                    if (current_app)
                        forceSkippingTaskbar(current_app, false);
                }
                sendMinimizeAnimationMessage(cw, 100);
            }
        } else {
            cw->stopPing();
            if (!m->displayOff()) {
                m->setWindowState(cw->window(), IconicState);
                m->positionWindow(cw->window(), MCompositeManager::STACK_BOTTOM);
                lowered = true;
            }
            if (layer != 1)
                sendMinimizeAnimationMessage(cw, lowered ? 100 : 0);
        }
        m->checkStacking(false);
        m->possiblyUnredirectTopmostWindow();
    } else if (cw && !swipe_accepted) {
        // It came back.
        if (swipe_type != 2 || !cw->propertyCache()->stackedUnmapped()) {
            m->setWindowState(cw->window(), NormalState);
            m->positionWindow(cw->window(), MCompositeManager::STACK_TOP);
        }
        if (saved_desktop_view != -1)
            switch_to_view(saved_desktop_view);
        if (!m->possiblyUnredirectTopmostWindow())
            m->enableCompositing(true);
        if (swipe_statics.minimize_anim_active)
            sendMinimizeAnimationMessage(cw, 0);
        forceSkippingTaskbar(cw, false);
    }

    swipe_type = 0;
    swipe_running = false;
    parallel_anim->unsetAppWindow();
    swipe_action = 1;
    saved_desktop_view = -1;
    if (app_group) {
        delete app_group;
        if (cw)
            MCompositeWindow::update();
        app_group = 0;
    }
    if (MCompositeWindow *d = parallel_anim->desktopWindow()) {
        d->setUntransformed();
        d->setPos(d->propertyCache()->realGeometry().x(),
                  d->propertyCache()->realGeometry().y());
    }
    MCompositeWindow *home = MCompositeWindow::compositeWindow(desktopWindow());
    if (home != parallel_anim->desktopWindow()) {
        if (parallel_anim->desktopWindow())
            dim_effect->removeEffect(parallel_anim->desktopWindow());
        if (home)
            home->setVisible(true);
        setHomePath(HomeZoomIn, 0);
        setupDesktopAnimation(home);
    }
    if (parallel_anim->indexOfAnimation(app_pos) == -1)
        parallel_anim->insertAnimation(0, app_pos);
    sbtex->untrackDamages();
    setTotalDuration(configInt("swipe-duration"));
    shadow_effect->setAppDim(1.0);
    app_dim->stop();
    m->resetGlobalAlpha();
    m->config("ungrab-grab-delay", ungrab_grab_delay);
    grab_timer.invalidate();
}

void MSwipeGestureExtension::quickLaunchBarTimerTimeout()
{
    MCompositeWindow *home = desktopRolePlayer(current_app, false);
    if (!home)
        home = MCompositeWindow::compositeWindow(desktopWindow());
    if (app_group)
        qlb_animation->setApp(app_group);
    // open only when the finger moved far enough left
    if (!home || !qlb_animation->readyToAnimate()
        || finker->start.x() - finker->end.x()
               < configInt("quick-launch-bar-open-threshold"))
        return;
    button_down = false;
    swipe_accepted = false;
    swipe_action = 1;
    swipe_running = false;
    swipe_type = 0;
    qreal scale, dim;
    QPointF pos;
    if (parallel_anim->state() == QAbstractAnimation::Paused && parallel_anim->desktopWindow()) {
        scale = parallel_anim->desktopWindow()->scale();
        pos = parallel_anim->desktopWindow()->pos();
        dim = dim_effect->dimFactor();
    } else {
        dim = 1.0;
        scale = 1.0;
    }
    parallel_anim->stop();
    home = setupDesktopAnimation(home);
    home->setScale(scale);
    home->setPos(pos);
    qlb_animation->setZoomOutWindow(home);
    MCompositeManager *m = MCOMPMGR;
    if (!m->isCompositing())
        m->enableCompositing(true);
    qlb_animation->openAnimation(dim);
    setupSwipeArea(true);
}

void MSwipeGestureExtension::quickLaunchBarFinished(bool ignore_next_button_release)
{
    if (parallel_anim->appWindow() && parallel_anim->appWindow()->window())
        sendMinimizeAnimationMessage(parallel_anim->appWindow(), 0);
    ignore_next_release = ignore_next_button_release;
    setupSwipeArea(true);
    if (app_group == (MCompositeWindow *)qlb_animation->app) {
        delete app_group;
        app_group = 0;
    }
    if (desktop_group)
        setupDesktopAnimation(MCompositeWindow::compositeWindow(desktopWindow()));
    MCompositeManager *m = MCOMPMGR;
    if (m->isCompositing() && !m->possiblyUnredirectTopmostWindow())
        MCompositeWindow::update();
    m->resetGlobalAlpha();
}

// Sets up the desktop part of the animation on desktop. A translucent desktop is grouped
// with the windows below it that show through. Returns what is animated.
MCompositeWindow *MSwipeGestureExtension::setupDesktopAnimation(MCompositeWindow *desktop)
{
    if (desktop) {
        desktop->setUntransformed();
        desktop->setPos(desktop->propertyCache()->realGeometry().x(),
                        desktop->propertyCache()->realGeometry().y());
    }
    if (desktop_group) {
        delete desktop_group;
        desktop_group = 0;
    }
    if (desktop && ((desktop->propertyCache()->hasAlpha()
                     && !desktop->propertyCache()->opaqueWindow())
                    || desktop->opacity() < 1.0)) {
        QList<MCompositeWindow *> above;
        MCompositeManager *m = MCOMPMGR;
        for (int i = m->stackingList().indexOf(desktop->window()); i >= 0; --i) {
            MCompositeWindow *cw = MCompositeWindow::compositeWindow(m->stackingList().at(i));
            if (!cw || !cw->isMapped())
                continue;
            if ((cw->propertyCache()->hasAlpha() && !cw->propertyCache()->opaqueWindow())
                || cw->opacity() < 1.0 || cw->lastVisibleParent()) {
                above.append(cw);
            } else if (!cw->lastVisibleParent()) {
                // the first opaque window: the group's bottom
                if (cw && !above.isEmpty()) {
                    shadow_effect->removeEffect(cw);
                    desktop_group = new MCompositeWindowGroup(static_cast<MTexturePixmapItem *>(cw));
                    foreach (MCompositeWindow *w, above) {
                        shadow_effect->removeEffect(w);
                        desktop_group->addChildWindow(static_cast<MTexturePixmapItem *>(w));
                    }
                }
                break;
            }
        }
    }
    if (desktop_group) {
        desktop_group->updateWindowPixmap();
        desktop = desktop_group;
    }
    if (desktop)
        dim_effect->installEffect(desktop);
    dim_effect->setEnabled(false);
    home_pos->setTargetObject(0);
    home_pos->setTargetObject(desktop);
    home_scale->setTargetObject(0);
    home_scale->setTargetObject(desktop);
    parallel_anim->setDesktopWindow(desktop);
    parallel_anim->setCurrentTime(0);
    return desktop;
}

void MSwipeGestureExtension::initAnimation()
{
    shadow_effect = new MDropShadowEffect(this);
    shadow_effect->enableDropShadow();
    shadow_effect->useDimShader();
    dim_effect = new MDimEffect(this);
    connect(this, SIGNAL(enabledChanged(bool)), dim_effect, SLOT(setEnabled(bool)));
    connect(this, SIGNAL(enabledChanged(bool)), shadow_effect, SLOT(setEnabled(bool)));

    home_pos = new QPropertyAnimation(this);
    home_pos->setPropertyName("pos");
    setHomePath(HomeZoomIn, 0);
    home_scale = new QPropertyAnimation(this);
    home_scale->setPropertyName("scale");
    home_dim = new QPropertyAnimation(dim_effect, "dimFactor", this);

    // The status bar fades out on the application and in on the desktop within the first
    // 50 pixels of the swipe.
    QEasingCurve curve_h(QEasingCurve::Linear);
    curve_h.setCustomType(myEasingFunctionH);
    QEasingCurve curve_v(QEasingCurve::Linear);
    curve_v.setCustomType(myEasingFunctionV);
    sb_dim_out = new QPropertyAnimation(this);
    sb_dim_out->setPropertyName("sbDimFactor");
    sb_dim_out->setTargetObject(shadow_effect);
    sb_dim_out->setStartValue(1.0);
    sb_dim_out->setEndValue(0);
    sb_dim_out->setEasingCurve(curve_v);
    sb_dim_in = new QPropertyAnimation(this);
    sb_dim_in->setPropertyName("sbDimFactor");
    sb_dim_in->setTargetObject(dim_effect);
    sb_dim_in->setStartValue(0.0);
    sb_dim_in->setEndValue(1.0);
    sb_dim_in->setEasingCurve(curve_h);

    app_pos = new MWindowPosAnimation(this);
    connect(app_pos, SIGNAL(stateChanged(QAbstractAnimation::State, QAbstractAnimation::State)),
            this, SLOT(appPositionStopped(QAbstractAnimation::State, QAbstractAnimation::State)));
    parallel_anim = new MSwipeParallelAnimation(this);
    setupValues(0, true);
    parallel_anim->addAnimation(app_pos);
    parallel_anim->addAnimation(home_pos);
    parallel_anim->addAnimation(home_scale);
    parallel_anim->addAnimation(home_dim);
    parallel_anim->addAnimation(sb_dim_out);
    parallel_anim->addAnimation(sb_dim_in);

    // closing dims the application; driven by MWindowPosAnimation
    app_dim = new QPropertyAnimation(shadow_effect, "appDimFactor", this);
    QEasingCurve curve_dim(QEasingCurve::Linear);
    curve_dim.setCustomType(myAppDimEasingFunction);
    app_dim->setEasingCurve(curve_dim);
    app_dim->setStartValue(1);
    app_dim->setEndValue(0);
    app_dim->setDuration(1000);
    setTotalDuration(configInt("swipe-duration"));
}

// The dim shader of both effects: dims everything, or with skip_dim set only video (pixels
// that are not the overlay colour key) when video_dim is set.
#define DIM_SHADER \
    "uniform mediump float dim_factor;\n" \
    "uniform lowp int skip_dim;\n" \
    "uniform lowp int video_dim;\n" \
    "uniform highp vec4 color_key;\n" \
    "lowp vec4 customShader(in lowp sampler2D texture,\n" \
    "                       in mediump vec2 fragTexCoord)\n" \
    "{\n" \
    "lowp vec4 tex = texture2D(texture, fragTexCoord);\n" \
    "if (skip_dim == 0)\n" \
    "    tex.rgb *= dim_factor;\n" \
    "else if (video_dim == 1) {\n" \
    "    lowp float do_dim = float(!(color_key.r == tex.r && color_key.g == tex.g &&" \
    "color_key.b == tex.b));\n" \
    "    mediump float video_dim_factor = 1.-(1.-dim_factor)*do_dim;\n" \
    "    tex.rgb *= video_dim_factor;\n" \
    "}\n" \
    "return tex;\n" \
    "}\n"

GLuint MDropShadowEffect::loadDimShader()
{
    return installShaderFragment(DIM_SHADER);
}

GLuint MDimEffect::loadDefaultShader()
{
    return installShaderFragment(DIM_SHADER);
}

// A dialog without a mapped parent stands alone and must not be iconified with the
// applications; one with a parent may.
void MSwipeGestureExtension::possiblyModifyDontIconify()
{
    MCompositeManager *m = MCOMPMGR;
    if (m->stackingList().isEmpty())
        return;
    for (int i = m->stackingList().size() - 1; i >= 0; --i) {
        MCompositeWindow *cw = MCompositeWindow::compositeWindow(m->stackingList().at(i));
        if (!cw || !cw->propertyCache())
            continue;
        MWindowPropertyCache *pc = cw->propertyCache();
        if (!pc->isMapped() || pc->windowState() == IconicState)
            continue;
        Window t = pc->transientFor();
        MWindowPropertyCache *tpc = t ? m->propCaches().value(t, 0) : 0;
        if (pc->windowTypeAtom() == ATOM(_NET_WM_WINDOW_TYPE_DIALOG)
            && !(t && tpc && tpc->isMapped()))
            PropertyCacheAccess::setDontIconify(pc, true);
        else if (pc->windowTypeAtom() == ATOM(_NET_WM_WINDOW_TYPE_DIALOG))
            PropertyCacheAccess::setDontIconify(pc, false);
    }
}

static void setConfigDefaults()
{
    MCompositeManager *m = MCOMPMGR;
    m->config("home-zoom", 0.8);
    m->config("home-dim", 0.3);
    m->config("swipe-duration", 300);
    m->config("released-swipe-duration", 250);
    m->config("swipe-width", 12);
    m->config("swipe-threshold", 15);
    m->config("swipe-maxangle", 75);
    m->config("swipe-parallel-threshold", 30);
    m->config("swipe-parallel-maxangle", 15);
    m->config("cancel-short-edge-swipe", 0.5);
    m->config("cancel-long-edge-swipe", 0.25);
    m->config("quick-launch-bar-timeout-ms", 60);
    m->config("quick-launch-bar-animation-ms", 200);
    m->config("quick-launch-bar-panel-zoom", 1.6);
    m->config("quick-launch-bar-app-dim", 0.4);
    m->config("quick-launch-bar-panel-opacity", 0.6);
    m->config("quick-launch-bar-open-threshold", 60);
    m->config("quick-launch-bar-swipe-down-threshold", 20);
    m->config("swipe-action-up", "away");
    m->config("swipe-action-down", "close");
    m->config("swipe-action-left", "away");
    m->config("swipe-action-right", "away");
    m->config("restore-plus-swipe-duration", 100);
    m->config("close-duration", 450);
    m->config("qlb-deskillmanned", 0);
    m->config("qlb-lower-x-factor", 0.7216);
    m->config("qlb-upper-x-factor", 0.9229);
    m->config("max-swipe-close-dim-factor", 0.9);
}

float myAppDimEasingFunction(float progress)
{
    static QEasingCurve curve(QEasingCurve::OutExpo);
    static float max_dim = configReal("max-swipe-close-dim-factor");
    return curve.valueForProgress(progress) * max_dim;
}

void MSwipeGestureExtension::setTotalDuration(int ms)
{
    home_pos->setDuration(ms);
    home_scale->setDuration(ms);
    home_dim->setDuration(ms);
    sb_dim_out->setDuration(ms);
    sb_dim_in->setDuration(ms);
    app_pos->setDuration(ms);
}

void MSwipeGestureExtension::customRegionChanged(MWindowPropertyCache *pc)
{
    pc->customRegion(true);
    if (current_app && pc == current_app->propertyCache())
        setupSwipeArea(true);
}

void MSwipeGestureExtension::windowHung(MCompositeWindow *w, bool is_hung)
{
    Q_UNUSED(is_hung);
    if (w == current_app && w->propertyCache()
        && !w->propertyCache()->customRegion().isEmpty())
        setupSwipeArea(true);
}

void MSwipeGestureExtension::closeWindowRequest(MCompositeWindow *cw)
{
    if (cw->isValid() && cw->propertyCache()->alwaysMapped() > 0)
        cw->closeWindowAnimation();
}

// The window that stands in for the desktop behind cw: the first suitable window below it.
MCompositeWindow *MSwipeGestureExtension::desktopRolePlayer(MCompositeWindow *cw, bool closing)
{
    MCompositeManager *m = MCOMPMGR;
    if (!cw || m->stackingList().isEmpty())
        return 0;
    if (closing && cw->propertyCache()->transientFor()) {
        if (Window p = m->getLastVisibleParent(cw->propertyCache()))
            cw = MCompositeWindow::compositeWindow(p);
    }
    bool below = false;
    QList<Window>::const_iterator it = m->stackingList().end();
    do {
        --it;
        MCompositeWindow *w = MCompositeWindow::compositeWindow(*it);
        if (!w)
            continue;
        if (w->window() == desktopWindow())
            return 0;
        MWindowPropertyCache *pc = w->propertyCache();
        if (!pc || !pc->isMapped() || pc->isDecorator() || pc->isVirtual()
            || pc->isOverrideRedirect() || pc->isInputOnly())
            continue;
        if (below) {
            if ((closing || pc->isLockScreen()) && pc->windowState() == NormalState)
                return w;
            if (pc->meegoStackingLayer() == 1 || pc->dontIconify())
                return w;
        }
        if (w == cw)
            below = true;
    } while (it != m->stackingList().begin());
    return 0;
}

// The topmost application window other than cw, if it is above the desktop.
MCompositeWindow *MSwipeGestureExtension::topmostApp(MCompositeWindow *cw)
{
    MCompositeManager *m = MCOMPMGR;
    QList<Window>::const_iterator it = m->stackingList().end();
    while (it != m->stackingList().begin()) {
        --it;
        MCompositeWindow *w = MCompositeWindow::compositeWindow(*it);
        if (!w)
            continue;
        if (w->window() == desktopWindow())
            return 0;
        MWindowPropertyCache *pc = w->propertyCache();
        if (pc && pc->isMapped() && !pc->isDecorator() && !pc->isVirtual() && w != cw
            && pc->isAppWindow(true) && pc->windowTypeAtom() != ATOM(_NET_WM_WINDOW_TYPE_DIALOG))
            return w;
    }
    return 0;
}

void MSwipeGestureExtension::addWithTransientsToWindowGroup(MCompositeWindowGroup *group,
                                                            MCompositeWindow *cw) const
{
    shadow_effect->removeEffect(cw);
    if (!group->addChildWindow(static_cast<MTexturePixmapItem *>(cw)))
        return;
    MWindowPropertyCache *pc = cw->propertyCache();
    for (QList<Window>::const_iterator it = pc->transientWindows().begin();
         it != pc->transientWindows().end(); ++it) {
        MCompositeWindow *t = MCompositeWindow::compositeWindow(*it);
        if (t && t->propertyCache()->isMapped())
            addWithTransientsToWindowGroup(group, t);
    }
}

// Desktop zoom and dim for progress (0 = where the swipe starts).
void MSwipeGestureExtension::setupValues(qreal progress, bool to_app)
{
    float zoom = configReal("home-zoom");
    float dim = configReal("home-dim");
    MCompositeWindow *desktop = parallel_anim->desktopWindow();
    if (to_app) {
        home_scale->setStartValue(zoom + (1 - zoom) * progress);
        home_scale->setEndValue(1.0);
        home_dim->setStartValue(dim + (1 - dim) * progress);
        home_dim->setEndValue(1.0);
        if (shadow_effect->statusbar_enabled) {
            if (!dim_effect->statusbar_enabled && desktop
                && desktop->propertyCache()->statusbarGeometry().isValid()) {
                sb_dim_out->setStartValue(1);
                sb_dim_out->setEndValue(1);
            } else {
                if (progress > swipe_statics.easing_v)
                    sb_dim_out->setStartValue(0);
                else
                    sb_dim_out->setStartValue(1);
                sb_dim_out->setEndValue(0);
            }
        }
        if (!dim_effect->statusbar_enabled)
            return;
        if (progress > swipe_statics.easing_h)
            sb_dim_in->setStartValue(1);
        else
            sb_dim_in->setStartValue(0);
        sb_dim_in->setEndValue(1);
        return;
    }
    home_scale->setStartValue(zoom + (1 - zoom) * progress);
    home_scale->setEndValue(zoom);
    home_dim->setStartValue(dim + (1 - dim) * progress);
    home_dim->setEndValue(dim);
    if (shadow_effect->statusbar_enabled) {
        if (!dim_effect->statusbar_enabled && desktop
            && desktop->propertyCache()->statusbarGeometry().isValid()) {
            sb_dim_out->setStartValue(1);
            sb_dim_out->setEndValue(1);
        } else {
            if (progress > swipe_statics.easing_v)
                sb_dim_out->setStartValue(0);
            else
                sb_dim_out->setStartValue(1);
            sb_dim_out->setEndValue(1);
        }
    }
    if (dim_effect->statusbar_enabled) {
        if (progress > swipe_statics.easing_h)
            sb_dim_in->setStartValue(1);
        else
            sb_dim_in->setStartValue(0);
        sb_dim_in->setEndValue(0);
    }
}

// reverse: the desktop zooms in (the application comes back).
void MSwipeGestureExtension::setReverseDesktopZoom(bool reverse, bool keep_home_path)
{
    float zoom = configReal("home-zoom");
    float dim = configReal("home-dim");
    if (reverse) {
        if (!keep_home_path)
            setHomePath(HomeZoomOut, 0);
        home_scale->setEndValue(zoom);
        home_scale->setStartValue(1.0);
        home_dim->setEndValue(dim);
        home_dim->setStartValue(1.0);
    } else {
        if (!keep_home_path)
            setHomePath(HomeZoomIn, 0);
        home_scale->setStartValue(zoom);
        home_scale->setEndValue(1.0);
        home_dim->setStartValue(dim);
        home_dim->setEndValue(1.0);
    }
}

// Status bar parts: drawn by the dim effect on the desktop and by the shadow effect on the
// application, faded with sb_in / sb_out when the two are in different orientations.
void MSwipeGestureExtension::setupStatusbarAnimation(MCompositeWindow *desktop,
                                                     MCompositeWindow *app, MDimEffect *dim,
                                                     MDropShadowEffect *shadow,
                                                     QPropertyAnimation *sb_in,
                                                     QPropertyAnimation *sb_out)
{
    MCompositeWindow *home = MCompositeWindow::compositeWindow(desktopWindow());
    if (desktop && desktop->type() == MCompositeWindowGroup::Type)
        desktop = static_cast<MCompositeWindowGroup *>(desktop)->topWindow();
    bool rotated;
    MCompositeWindow *d = desktop ? desktop : home;
    if (d && d->propertyCache()->orientationAngle()
                 != app->propertyCache()->orientationAngle()) {
        dim->setStatusbarEnabled(d->propertyCache()->statusbarGeometry().isValid());
        rotated = true;
    } else {
        dim->setStatusbarEnabled(false);
        rotated = false;
    }
    if (!app->propertyCache()->statusbarGeometry().isValid()) {
        shadow->setStatusbarEnabled(false);
        if (!desktop && !home)
            return;
        if (!d->propertyCache()->statusbarGeometry().isValid())
            return;
        dim->setStatusbarEnabled(true);
        dim->setSkipSbDim(true);
        return;
    }
    if (desktop && !desktop->propertyCache()->statusbarGeometry().isValid()) {
        dim->setStatusbarEnabled(false);
        shadow->setStatusbarEnabled(true);
        dim->setSkipSbDim(false);
    } else {
        shadow->setStatusbarEnabled(true);
        dim->setSkipSbDim(false);
        if (!rotated) {
            // same status bar on both: no fading
            if (sb_out) {
                sb_out->setStartValue(1.0);
                sb_out->setEndValue(1.0);
            }
            if (sb_in) {
                sb_in->setStartValue(1.0);
                sb_in->setEndValue(1.0);
            }
            return;
        }
    }
    if (!swipe_accepted) {
        if (sb_out) {
            sb_out->setStartValue(0);
            sb_out->setEndValue(1.0);
        }
        if (sb_in) {
            sb_in->setStartValue(1.0);
            sb_in->setEndValue(0);
        }
    } else {
        if (sb_out) {
            sb_out->setStartValue(1.0);
            sb_out->setEndValue(0);
        }
        if (sb_in) {
            sb_in->setStartValue(0);
            sb_in->setEndValue(1.0);
        }
    }
}

void MSwipeGestureExtension::animationStarted(MCompositeWindowAnimation *a)
{
    Q_UNUSED(a);
    if (parallel_anim->desktopWindow())
        parallel_anim->desktopWindow()->beginAnimation();
}

void MSwipeGestureExtension::animationStopped(MCompositeWindowAnimation *a)
{
    if (parallel_anim->desktopWindow())
        parallel_anim->desktopWindow()->endAnimation();
    disconnect(a, SIGNAL(animationStarted(MCompositeWindowAnimation*)),
               this, SLOT(animationStarted(MCompositeWindowAnimation*)));
    disconnect(a, SIGNAL(animationStopped(MCompositeWindowAnimation*)),
               this, SLOT(animationStopped(MCompositeWindowAnimation*)));
}

void MSwipeGestureExtension::setHomePath(HomePathType type, qreal progress)
{
    float zoom = configReal("home-zoom");
    float cy = swipe_statics.screen_height;
    float cx = swipe_statics.screen_width;
    cy = (cy - zoom * cy) * 0.5f;
    cx = (cx - zoom * cx) * 0.5f;
    switch (type) {
    case HomeZoomOutDecorated: {
        const QRect &r = MCOMPMGR->availableRect();
        home_pos->setStartValue(QPointF(cx, cy + zoom * r.y()));
        home_pos->setEndValue(QPointF(r.x(), r.y()));
        break;
    }
    case HomeZoomOutReversed:
        home_pos->setStartValue(QPointF((1 - progress) * cx, cy * (1 - progress)));
        home_pos->setEndValue(QPointF(cx, cy));
        break;
    case HomeZoomOut:
        home_pos->setStartValue(QPointF(progress * cx, progress * cy));
        home_pos->setEndValue(QPointF(cx, cy));
        break;
    default:
        home_pos->setStartValue(QPointF(cx - progress * cx, cy - progress * cy));
        home_pos->setEndValue(QPointF(0, 0));
        break;
    }
}

// Asks the desktop to show a view (_MEEGOTOUCH_DESKTOP_VIEW), remembering the old one
// for endAnimation().
bool MSwipeGestureExtension::switch_to_view(int view)
{
    Window desktop = desktopWindow();
    if (!desktop)
        return false;
    MCompositeWindow *cw = MCompositeWindow::compositeWindow(desktop);
    XEvent ev;
    if (!cw) {
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.message_type = swipe_statics.desktop_view_atom;
        ev.xclient.format = 32;
        ev.xclient.window = desktop;
        ev.xclient.data.l[0] = view;
        XSendEvent(QX11Info::display(), desktop, False, NoEventMask, &ev);
        return true;
    }
    if (cw->propertyCache()) {
        cw->propertyCache()->desktopView(true);
        int current = cw->propertyCache()->desktopView();
        if (current == view)
            return false;
        if (current > 0)
            saved_desktop_view = current;
    }
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.format = 32;
    ev.xclient.message_type = swipe_statics.desktop_view_atom;
    ev.xclient.window = desktop;
    ev.xclient.data.l[0] = view;
    XSendEvent(QX11Info::display(), desktop, False, NoEventMask, &ev);
    cw->setWindowObscured(false);
    return true;
}

void MSwipeGestureExtension::forceSkippingTaskbar(MCompositeWindow *cw, bool force)
{
    MWindowPropertyCache *pc = cw->propertyCache();
    if (Window p = cw->lastVisibleParent()) {
        if (MWindowPropertyCache *ppc = MCOMPMGR->propCaches().value(p, 0))
            pc = ppc;
    }
    pc->forceSkippingTaskbar(force);
}

// Closes cw and its mapped parents.
void MSwipeGestureExtension::closeWindowAndParents(MCompositeWindow *cw)
{
    QSet<MCompositeWindow *> closed;
    if (!cw->propertyCache() || !cw->propertyCache()->isMapped())
        return;
    for (;;) {
        cw->closeWindowRequest();
        closed.insert(cw);
        Window t = cw->propertyCache()->transientFor();
        MCompositeWindow *parent;
        if (!t || !(parent = MCompositeWindow::compositeWindow(t)) || closed.contains(parent))
            break;
        cw = parent;
        if (!cw->propertyCache() || !cw->propertyCache()->isMapped())
            break;
    }
}

// The progress timer (released finger): the application continues from the latest point.
void MSwipeGestureExtension::swipeAway()
{
    MCompositeWindow *app = parallel_anim->appWindow();
    if (app && !app->propertyCache()->isVirtual() && !app->propertyCache()->videoOverlay()) {
        MCompositeManager *m = MCOMPMGR;
        if (!m->servergrab.hasGrab() && grab_timer.isValid()
            && grab_timer.elapsed() > ungrab_grab_delay)
            m->config("ungrab-grab-delay", 0);
        m->servergrab.grab();
    }
    qreal progress = swipeProgress(finker->end.x(), finker->end.y());
    parallel_anim->setCurrentTime(progress * parallel_anim->duration());
}

void MSwipeGestureExtension::initializedWindow(MCompositeWindow *window)
{
    MSwipeAnimation *a = new MSwipeAnimation(this);
    a->setTargetWindow(window);
    parallel_anim->disableNonReplaceableAnimations(window);
}

QString NokiaSwipeExtension::extensionName()
{
    return "NokiaSwipeExtension";
}

Q_EXPORT_PLUGIN2(nokiaswipeextension, NokiaSwipeExtension)

void MSwipeGestureExtension::dumpState() const
{
}

MStatusBarTexture *MSwipeGestureExtension::statusbarTexture() const
{
    return sbtex;
}

void MSwipeGestureExtension::appPositionStopped(QAbstractAnimation::State oldState,
                                                QAbstractAnimation::State newState)
{
    Q_UNUSED(oldState);
    swipe_running = newState != QAbstractAnimation::Stopped;
}

float myEasingFunctionV(float progress)
{
    return progress > swipe_statics.easing_v ? 1.0f : progress / swipe_statics.easing_v;
}

float myEasingFunctionH(float progress)
{
    return progress > swipe_statics.easing_h ? 1.0f : progress / swipe_statics.easing_h;
}
