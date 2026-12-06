#ifndef MSWIPEPARALLELANIMATION_H
#define MSWIPEPARALLELANIMATION_H

#include <QParallelAnimationGroup>
#include <QPointer>
#include <QEasingCurve>
#include <mcompositewindowanimation.h>

class MSwipeGestureExtension;

// Animations that run alongside an application window's own animator: the group is added to
// the window animator's group, and the animator's iconify/restore are routed to the extension.
class MSwipeParallelAnimation : public QParallelAnimationGroup, public MAbstractAnimationHandler
{
    Q_OBJECT
public:
    MSwipeParallelAnimation(QObject *parent);

    void setAppWindow(MCompositeWindow *cw);
    void unsetAppWindow();
    void setDesktopWindow(MCompositeWindow *cw);
    MCompositeWindow *appWindow() const;
    MCompositeWindow *desktopWindow() const;

    // These drive the app window animator's group (no-ops without an animator).
    void setCurrentTime(int msecs);
    void start();
    void stop();
    void pause();
    void resume();
    QAbstractAnimation::State state() const;
    void setDirection(QAbstractAnimation::Direction d);

    void setEasingCurve(const QEasingCurve &a, const QEasingCurve &b);

public slots:
    void windowIconified();
    void windowRestored();

public:
    // TU1 has its own copy of this in initializedWindow().
    void disableNonReplaceableAnimations(MCompositeWindow *cw);

private:

    QPointer<MCompositeWindow> desktop_window;          // 0x14
    QPointer<MCompositeWindow> app_window;              // 0x18
    QPointer<MCompositeWindowAnimation> animator;       // 0x1c app_window's windowAnimator()
    MSwipeGestureExtension *ext;                        // 0x20
};

#endif
