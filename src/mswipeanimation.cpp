#include <QtOpenGL>
#include <QParallelAnimationGroup>
#include <mcompositemanager.h>
#include <mcompositewindow.h>
#include "mswipeanimation.h"
#include "mswipegestureextension.h"
#include "swipe/stubs.h"

static inline MSwipeGestureExtension *ext(const QObject *o)
{
    return static_cast<MSwipeGestureExtension *>(o->parent());
}

MSwipeAnimation::MSwipeAnimation(MSwipeGestureExtension *extension)
    : MCompositeWindowAnimation(extension), started(false)
{
    // The extension animates the windows itself; the group only reports the end.
    animationGroup()->clear();
    connect(animationGroup(), SIGNAL(finished()), extension, SLOT(endAnimation()));
}

MSwipeAnimation::~MSwipeAnimation()
{
    // Take the extension's animations back before the base class deletes the group.
    for (int i = 0; i < animationGroup()->animationCount(); ++i)
        animationGroup()->takeAnimation(i);
}

void MSwipeAnimation::finalizeState()
{
    if (started) {
        started = false;
        MCompositeWindowAnimation::finalizeState();
    }
}

void MSwipeAnimation::windowRestored()
{
    MSwipeGestureExtension *e = ext(this);
    MCompositeManager *m = static_cast<MCompositeManager *>(qApp);
    if (e->qlb_animation->isActive())
        e->qlb_animation->endAnimationNow();
    MCompositeWindow *cur = MCompositeWindow::compositeWindow(e->currentAppWindow());
    if (cur && cur != targetWindow()
        && cur != MCompositeWindow::compositeWindow(e->desktopWindow())) {
        // Restoring over another app: that app zooms out like the desktop does.
        e->setupDesktopAnimation(cur);
        e->swipe_accepted = false;
        int d = m->configInt("swipe-duration");
        e->setTotalDuration(m->configInt("restore-plus-swipe-duration") + d);
    }
    e->windowRestored(targetWindow());
    started = true;
}

void MSwipeAnimation::windowIconified()
{
    ext(this)->windowIconified(targetWindow(), false);
    started = true;
}

void MSwipeAnimation::windowClosed()
{
    MSwipeGestureExtension *e = ext(this);
    e->setTotalDuration(static_cast<MCompositeManager *>(qApp)->configInt("close-duration"));
    e->windowIconified(targetWindow(), true);
    started = true;
}

void MSwipeAnimation::windowShown()
{
    MSwipeGestureExtension *e = ext(this);
    e->finishAnyOldAnimation();
    e->windowShown(targetWindow());
    started = true;
}
