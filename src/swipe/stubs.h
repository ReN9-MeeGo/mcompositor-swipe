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

class MQuickLaunchBarAnimation
{
public:
    bool isActive() const;
    void closeAnimation();
    void endAnimationNow();
    void setButtonPanel(MCompositeWindow *cw);
    int highestZValue() const;
    void buttonEvent(const XButtonEvent *e);
    void motionEvent(int x, int y);
    QRegion panelRegion();
};

// Declared in mquicklaunchbaranimation.h in the original (same moc unit).
class MDockPropertyCache : public MWindowPropertyCache
{
    Q_OBJECT
public:
    MDockPropertyCache(Window w, xcb_get_window_attributes_reply_t *attrs = 0,
                       xcb_get_geometry_reply_t *geom = 0, Damage damage_obj = 0)
        : MWindowPropertyCache(w, attrs, geom, damage_obj) {}
    ~MDockPropertyCache();
};

#endif
