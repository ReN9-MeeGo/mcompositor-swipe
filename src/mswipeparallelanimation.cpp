#include <QtOpenGL>
#include <mcompositewindow.h>
#include "mswipeparallelanimation.h"
#include "mswipegestureextension.h"


MSwipeParallelAnimation::MSwipeParallelAnimation(QObject *parent)
    : QParallelAnimationGroup(parent), app_window(0), animator(0),
      ext(static_cast<MSwipeGestureExtension *>(parent))
{
}

void MSwipeParallelAnimation::setAppWindow(MCompositeWindow *cw)
{
    if (animator && animator->animationGroup()->indexOfAnimation(this) != -1)
        animator->animationGroup()->removeAnimation(this);
    app_window = cw;
    animator = cw->windowAnimator();
    if (animator)
        animator->animationGroup()->addAnimation(this);
    else
        qWarning("MSwipeParallelAnimation::%s(): window 0x%lx has no animator",
                 __func__, cw->window());
    disableNonReplaceableAnimations(cw);
}

void MSwipeParallelAnimation::unsetAppWindow()
{
    app_window = 0;
    if (animator && animator->animationGroup()->indexOfAnimation(this) != -1)
        animator->animationGroup()->removeAnimation(this);
    animator = 0;
}

void MSwipeParallelAnimation::windowIconified()
{
    if (targetWindow())
        ext->windowIconified(targetWindow(), false);
}

void MSwipeParallelAnimation::windowRestored()
{
    if (targetWindow())
        ext->windowRestored(targetWindow());
}

void MSwipeParallelAnimation::setDesktopWindow(MCompositeWindow *cw)
{
    desktop_window = cw;
}

// Takes over iconify/restore of a window whose animator could otherwise be replaced by
// another handler, and makes its group end the swipe.
void MSwipeParallelAnimation::disableNonReplaceableAnimations(MCompositeWindow *cw)
{
    MCompositeWindowAnimation *a = cw->windowAnimator();
    if (a->isReplaceable())
        return;
    a->setEnabled(false);
    disconnect(a->animationGroup(), SIGNAL(finished()), ext, SLOT(endAnimation()));
    connect(a->animationGroup(), SIGNAL(finished()), ext, SLOT(endAnimation()));
    a->setAnimationHandler(MCompositeWindowAnimation::Iconify, this);
    a->setAnimationHandler(MCompositeWindowAnimation::Restore, this);
}

void MSwipeParallelAnimation::setCurrentTime(int msecs)
{
    if (animator)
        animator->animationGroup()->setCurrentTime(msecs);
}

void MSwipeParallelAnimation::start()
{
    if (animator)
        animator->animationGroup()->start();
    else
        qWarning("MSwipeParallelAnimation::%s(): no animator!", __func__);
}

void MSwipeParallelAnimation::stop()
{
    if (animator)
        animator->animationGroup()->stop();
}

void MSwipeParallelAnimation::pause()
{
    if (animator)
        animator->animationGroup()->pause();
}

void MSwipeParallelAnimation::resume()
{
    if (animator)
        animator->animationGroup()->resume();
}

QAbstractAnimation::State MSwipeParallelAnimation::state() const
{
    if (animator)
        return animator->animationGroup()->state();
    return QAbstractAnimation::Stopped;
}

void MSwipeParallelAnimation::setDirection(QAbstractAnimation::Direction d)
{
    if (animator)
        animator->animationGroup()->setDirection(d);
}

// Only b is applied (to every non-custom curve); a only short-circuits the call.
void MSwipeParallelAnimation::setEasingCurve(const QEasingCurve &a, const QEasingCurve &b)
{
    if (a == b)
        return;
    int n = animationCount();
    for (int i = 0; i < n; ++i) {
        QVariantAnimation *va = qobject_cast<QVariantAnimation *>(animationAt(i));
        if (va && va->easingCurve().type() != QEasingCurve::Custom)
            va->setEasingCurve(b);
    }
}

MCompositeWindow *MSwipeParallelAnimation::desktopWindow() const
{
    return desktop_window;
}

MCompositeWindow *MSwipeParallelAnimation::appWindow() const
{
    return app_window;
}
