#include <QtOpenGL>
#include <QDesktopWidget>
#include <QX11Info>
#include <mcompositemanager.h>
#include <mcompositewindow.h>
#include <mcompositewindowanimation.h>
#include <mcompositewindowgroup.h>
#include <mwindowpropertycache.h>
#include <mstatusbartexture.h>
#include <X11/Xatom.h>
#include "mquicklaunchbaranimation.h"
#include "mswipegestureextension.h"
#include "mdimeffect.h"
#include "mdropshadoweffect.h"
#include "minputeventtracker.h"

static Atom qlb_open_atom;

// A property one of our animations drives.
struct RunningPropAnim
{
    RunningPropAnim(QObject *t, const QByteArray &p, QPropertyAnimation *a)
        : target(t), property(p), animation(a) {}
    bool operator==(const RunningPropAnim &o) const
    {
        return target == o.target && property == o.property;
    }

    QObject *target;
    QByteArray property;
    QPropertyAnimation *animation;
};

static inline RunningPropAnim runningProp(QPropertyAnimation *a)
{
    return RunningPropAnim(a->targetObject(), a->propertyName(), a);
}

static bool windowAnimates(QObject *o, const QList<RunningPropAnim> &props);
static bool groupAnimates(QAnimationGroup *group, const QList<RunningPropAnim> &props);

void MQuickLaunchBarAnimation::openAnimation(qreal home_dim_start)
{
    if (!button_panel || !app || !zoom_out)
        return;
    resetTargetObjects();
    MCompositeManager *m = static_cast<MCompositeManager *>(qApp);

    // Only the application, the home screen and the panel are shown.
    QList<Window>::const_iterator it = m->stackingList().end();
    do {
        --it;
        MCompositeWindow *cw = MCompositeWindow::compositeWindow(*it);
        if (!cw || cw == app || cw == button_panel || cw == zoom_out)
            continue;
        if (cw->propertyCache()->isDecorator() && cw->propertyCache()->isMapped())
            continue;
        cw->QGraphicsItem::setVisible(false);
    } while (it != m->stackingList().begin());

    button_panel->updateWindowPixmap();
    open = false;
    app->beginAnimation();
    app->setNotChangingStacking(true);
    animated_app = app;
    button_panel->beginAnimation();
    zoom_out->beginAnimation();
    long one = 1;
    XChangeProperty(QX11Info::display(), animated_app->window(), qlb_open_atom, XA_CARDINAL,
                    32, PropModeReplace, (unsigned char *)&one, 1);
    int w = QApplication::desktop()->width();
    int h = QApplication::desktop()->height();

    home_dim.setTargetObject(dim_effect);
    home_dim.setStartValue(home_dim_start);
    home_dim.setEndValue(m->config("home-dim").toFloat());
    dim_effect->installEffect(zoom_out);
    dim_effect->setEnabled(true);

    float home_zoom = m->config("home-zoom").toFloat();
    home_pos.setTargetObject(zoom_out);
    home_pos.setStartValue(zoom_out->pos());
    home_pos.setEndValue(QPointF((w - home_zoom * w) / 2, (h - home_zoom * h) / 2));
    home_scale.setTargetObject(zoom_out);
    home_scale.setStartValue(zoom_out->scale());
    home_scale.setEndValue(m->config("home-zoom").toFloat());
    zoom_out->QGraphicsItem::setVisible(true);
    zoom_out->setZValue(999);

    panel_scale.setTargetObject(button_panel);
    float panel_zoom = m->config("quick-launch-bar-panel-zoom").toFloat();
    panel_scale.setStartValue(panel_zoom);
    panel_scale.setEndValue(1.0);
    panel_opacity.setTargetObject(button_panel);
    float panel_alpha = m->config("quick-launch-bar-panel-opacity").toFloat();
    panel_opacity.setStartValue(panel_alpha);
    panel_opacity.setEndValue(1.0);
    panel_pos.setTargetObject(button_panel);
    int panel_h = button_panel->propertyCache()->realGeometry().height();
    int panel_w = button_panel->propertyCache()->realGeometry().width();
    panel_pos.setStartValue(QPointF(w, (panel_zoom * panel_h - h) / -2));
    panel_pos.setEndValue(QPointF(w - panel_w, 0));
    button_panel->QGraphicsItem::setVisible(true);
    button_panel->setZValue(1001);

    app_pos.setTargetObject(app);
    app_pos.setStartValue(app->pos());
    app_pos.setEndValue(QPointF(-panel_w, 0));

    app_dim.setTargetObject(shadow_effect);
    disableMyClashingAnimations();
    ext->setupStatusbarAnimation(zoom_out, app, dim_effect, shadow_effect, 0, 0);
    app_dim.setStartValue(1.0);
    float app_dim_end = m->config("quick-launch-bar-app-dim").toFloat();
    app_dim.setEndValue(app_dim_end);
    shadow_effect->installEffect(app);
    shadow_effect->setAppWindow(app);
    shadow_effect->setEnabled(true);
    ext->statusbarTexture()->updatePixmap();
    app->QGraphicsItem::setVisible(true);
    app->setZValue(1000);

    opening = true;
    start();
    m->playFeedback("priority2_popup");
    static_cast<MDockPropertyCache *>(button_panel->propertyCache())
        ->setTransientFor(app->window());
    m->positionWindow(button_panel->window(), MCompositeManager::STACK_TOP);
    // Lifting the finger that opened the bar closes it again.
    if (ext->input_tracker->record(button_panel->window()))
        connect(ext->input_tracker, SIGNAL(fingerReleased()), this, SLOT(closeAnimation()));
    pressed = false;
}

void MQuickLaunchBarAnimation::motionEvent(int x, int y)
{
    Q_UNUSED(y);
    if (press_x == -1)
        return;
    if (open || state() == QAbstractAnimation::Paused) {
        // Dragging down far enough on the swipe window closes the bar.
        if (static_cast<MCompositeManager *>(qApp)
                ->configInt("quick-launch-bar-swipe-down-threshold") <= x - press_x) {
            closeAnimation();
            ignore_next_release = true;
        }
    }
}

void MQuickLaunchBarAnimation::buttonEvent(const XButtonEvent *e)
{
    if (e->window != ext->swipe_window)
        return;
    if (e->type == ButtonPress) {
        if (open) {
            pressed = true;
            press_x = e->x_root;
        }
    } else if (e->type == ButtonRelease && pressed) {
        if (open || state() == QAbstractAnimation::Paused)
            closeAnimation();
    }
}

void MQuickLaunchBarAnimation::closeAnimation()
{
    resetTargetObjects();
    disconnect(ext->input_tracker, SIGNAL(fingerReleased()), this, SLOT(closeAnimation()));
    MCompositeManager *m = static_cast<MCompositeManager *>(qApp);
    if (button_panel) {
        static_cast<MDockPropertyCache *>(button_panel->propertyCache())->setTransientFor(0);
        m->setWindowState(button_panel->window(), IconicState);
        m->positionWindow(button_panel->window(), MCompositeManager::STACK_BOTTOM);
    }
    if (!button_panel || (!animated_app && !app) || !zoom_out)
        return;

    if (state() != QAbstractAnimation::Stopped) {
        open = true;
        stop();
    }
    open = false;
    press_x = -1;
    opening = false;
    if (!animated_app) {
        app->beginAnimation();
        app->setNotChangingStacking(true);
        animated_app = app;
    }
    button_panel->beginAnimation();
    zoom_out->beginAnimation();
    int w = QApplication::desktop()->width();
    int h = QApplication::desktop()->height();

    home_pos.setTargetObject(zoom_out);
    home_pos.setStartValue(zoom_out->pos());
    home_pos.setEndValue(QPointF(0, 0));
    home_dim.setTargetObject(dim_effect);
    home_dim.setStartValue(m->config("home-dim").toFloat());
    home_dim.setEndValue(1.0);
    dim_effect->installEffect(zoom_out);
    dim_effect->setEnabled(true);
    home_scale.setTargetObject(zoom_out);
    home_scale.setStartValue(zoom_out->scale());
    home_scale.setEndValue(1.0);
    zoom_out->QGraphicsItem::setVisible(true);
    zoom_out->setZValue(999);

    panel_opacity.setTargetObject(button_panel);
    float panel_alpha = m->config("quick-launch-bar-panel-opacity").toFloat();
    panel_opacity.setStartValue(1.0);
    panel_opacity.setEndValue(panel_alpha);
    panel_scale.setTargetObject(button_panel);
    panel_scale.setStartValue(button_panel->scale());
    float panel_zoom = m->config("quick-launch-bar-panel-zoom").toFloat();
    panel_scale.setEndValue(panel_zoom);
    panel_pos.setTargetObject(button_panel);
    panel_pos.setStartValue(button_panel->pos());
    QRect pg = button_panel->propertyCache()->realGeometry();
    panel_pos.setEndValue(QPointF(w, (panel_zoom * pg.height() - h) / -2));
    button_panel->QGraphicsItem::setVisible(true);
    button_panel->setZValue(1001);

    app_pos.setTargetObject(animated_app);
    app_pos.setStartValue(animated_app->pos());
    app_pos.setEndValue(QPointF(animated_app->propertyCache()->realGeometry().topLeft()));

    if (!disableMyClashingAnimations()) {
        ext->setupStatusbarAnimation(zoom_out, app ? app : animated_app, dim_effect,
                                     shadow_effect, 0, 0);
        float app_dim_start = m->config("quick-launch-bar-app-dim").toFloat();
        app_dim.setTargetObject(shadow_effect);
        app_dim.setStartValue(app_dim_start);
        app_dim.setEndValue(1.0);
        shadow_effect->installEffect(animated_app);
        shadow_effect->setAppWindow(animated_app);
        shadow_effect->setEnabled(true);
        animated_app->QGraphicsItem::setVisible(true);
        animated_app->setZValue(1000);
    }
    start();
}

// The window animators may already run some of our properties: then ours stay off.
bool MQuickLaunchBarAnimation::disableMyClashingAnimations()
{
    QList<RunningPropAnim> mine;
    mine.append(runningProp(&home_pos));
    mine.append(runningProp(&home_scale));
    mine.append(runningProp(&app_pos));
    if (windowAnimates(home_pos.targetObject(), mine)
        || windowAnimates(home_scale.targetObject(), mine)) {
        resetTargetObjects();
        return true;
    }
    return false;
}

MQuickLaunchBarAnimation::MQuickLaunchBarAnimation(MSwipeGestureExtension *extension)
    : opening(false), open(false), ext(extension), pressed(false), press_x(-1),
      ignore_next_release(false)
{
    if (!qlb_open_atom)
        qlb_open_atom = XInternAtom(QX11Info::display(), "_MEEGOTOUCH_QLB_OPEN", False);
    int duration = static_cast<MCompositeManager *>(qApp)
                       ->configInt("quick-launch-bar-animation-ms");

    home_scale.setPropertyName("scale");
    home_scale.setDuration(duration);
    home_scale.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&home_scale);
    home_pos.setPropertyName("pos");
    home_pos.setDuration(duration);
    home_pos.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&home_pos);

    dim_effect = new MDimEffect(extension);
    dim_effect->setSkipSbDim(true);
    home_dim.setPropertyName("dimFactor");
    home_dim.setDuration(duration);
    home_dim.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&home_dim);

    panel_pos.setPropertyName("pos");
    panel_pos.setDuration(duration);
    panel_pos.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&panel_pos);
    panel_scale.setPropertyName("scale");
    panel_scale.setDuration(duration);
    panel_scale.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&panel_scale);
    panel_opacity.setPropertyName("opacity");
    panel_opacity.setDuration(duration);
    panel_opacity.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&panel_opacity);

    app_pos.setPropertyName("pos");
    app_pos.setDuration(duration);
    app_pos.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&app_pos);

    shadow_effect = new MDropShadowEffect(extension);
    shadow_effect->enableDropShadow();
    shadow_effect->useDimShader();
    app_dim.setPropertyName("appDimFactor");
    app_dim.setDuration(duration);
    app_dim.setEasingCurve(QEasingCurve::OutQuint);
    addAnimation(&app_dim);
}

static bool windowAnimates(QObject *o, const QList<RunningPropAnim> &props)
{
    MCompositeWindow *cw = dynamic_cast<MCompositeWindow *>(o);
    if (cw) {
        MCompositeWindowAnimation *a = cw->windowAnimator();
        if (a)
            return groupAnimates(a->animationGroup(), props);
    }
    return false;
}

static bool groupAnimates(QAnimationGroup *group, const QList<RunningPropAnim> &props)
{
    if (group->state() == QAbstractAnimation::Stopped)
        return false;
    int n = group->animationCount();
    for (int i = 0; i < n; ++i) {
        QAbstractAnimation *a = group->animationAt(i);
        if (QPropertyAnimation *pa = dynamic_cast<QPropertyAnimation *>(a)) {
            if (props.indexOf(runningProp(pa)) >= 0)
                return true;
        } else if (QAnimationGroup *g = dynamic_cast<QAnimationGroup *>(a)) {
            if (groupAnimates(g, props))
                return true;
        }
    }
    return false;
}

void MQuickLaunchBarAnimation::updateCurrentTime(int currentTime)
{
    MCompositeWindow::update();
    // Stay open at the end of the open animation until closeAnimation().
    if (opening && duration() == currentTime) {
        pause();
        open = true;
    }
    QParallelAnimationGroup::updateCurrentTime(currentTime);
}

void MQuickLaunchBarAnimation::setButtonPanel(MCompositeWindow *cw)
{
    if (cw) {
        panel_region = QRegion(cw->propertyCache()->realGeometry());
    } else {
        panel_region = QRegion();
        if (isActive()) {
            open = false;
            stop();
        }
    }
    button_panel = cw;
}

int MQuickLaunchBarAnimation::highestZValue() const
{
    return button_panel ? (int)button_panel->zValue() : -1000;
}

void MQuickLaunchBarAnimation::endAnimationNow()
{
    if (state() == QAbstractAnimation::Running) {
        setCurrentTime(duration());
        stop();
    }
}

void MQuickLaunchBarAnimation::updateState(QAbstractAnimation::State newState,
                                           QAbstractAnimation::State oldState)
{
    MCompositeManager *m = static_cast<MCompositeManager *>(qApp);
    if (newState == QAbstractAnimation::Stopped) {
        if (open) {
            // Stopped while open: the bar stays, the home screen goes away.
            if (zoom_out) {
                zoom_out->endAnimation();
                zoom_out->QGraphicsItem::setVisible(false);
                m->recheckVisibility();
            }
        } else {
            if (button_panel) {
                static_cast<MDockPropertyCache *>(button_panel->propertyCache())
                    ->setTransientFor(0);
                m->setWindowState(button_panel->window(), IconicState);
                m->positionWindow(button_panel->window(), MCompositeManager::STACK_BOTTOM);
                button_panel->endAnimation();
            }
            shadow_effect->setEnabled(false);
            if (animated_app) {
                shadow_effect->removeEffect(animated_app);
                animated_app->endAnimation();
                animated_app->setNotChangingStacking(false);
                XDeleteProperty(QX11Info::display(), animated_app->window(), qlb_open_atom);
                animated_app = 0;
            }
            dim_effect->setEnabled(false);
            if (zoom_out) {
                if (zoom_out->type() == MCompositeWindowGroup::Type)
                    zoom_out->setZValue(-1);
                dim_effect->removeEffect(zoom_out);
                zoom_out->endAnimation();
                zoom_out = 0;
            }
            ext->statusbarTexture()->untrackDamages();
            opening = false;
            press_x = -1;
            emit quickLaunchBarIsDone(ignore_next_release);
            ignore_next_release = false;
        }
    }
    QParallelAnimationGroup::updateState(newState, oldState);
}

void MQuickLaunchBarAnimation::setApp(MCompositeWindow *cw)
{
    app = cw;
}

void MQuickLaunchBarAnimation::setZoomOutWindow(MCompositeWindow *cw)
{
    zoom_out = cw;
}

void MQuickLaunchBarAnimation::resetTargetObjects()
{
    home_scale.setTargetObject(0);
    home_pos.setTargetObject(0);
    home_dim.setTargetObject(0);
    app_pos.setTargetObject(0);
    app_dim.setTargetObject(0);
}

bool MQuickLaunchBarAnimation::isActive() const
{
    return open || state() == QAbstractAnimation::Running
           || state() == QAbstractAnimation::Paused;
}

QRegion MQuickLaunchBarAnimation::panelRegion()
{
    return panel_region;
}

bool MQuickLaunchBarAnimation::readyToAnimate() const
{
    return app && button_panel;
}
