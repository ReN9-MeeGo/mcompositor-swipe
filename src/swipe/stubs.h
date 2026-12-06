#ifndef SWIPE_STUBS_H
#define SWIPE_STUBS_H

// Partial declarations of classes that are not reconstructed yet: only the members the
// matched MSwipeGestureExtension code calls. Replace with the real headers
// (mswipeparallelanimation.h, mquicklaunchbaranimation.h) once those units are done.
#include <QAbstractAnimation>
#include <QEasingCurve>
#include <QRegion>
#include <mwindowpropertycache.h>

class MSwipeParallelAnimation
{
public:
    MCompositeWindow *appWindow() const;
    QAbstractAnimation::State state() const;
    void stop();
    void resume();
    void setDirection(QAbstractAnimation::Direction d);
    void setEasingCurve(const QEasingCurve &a, const QEasingCurve &b);
};

#include "mquicklaunchbaranimation.h"

#endif
