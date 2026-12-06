#ifndef MQUICKLAUNCHBARANIMATION_H
#define MQUICKLAUNCHBARANIMATION_H

#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QPointer>
#include <QRegion>
#include <mwindowpropertycache.h>
#include <X11/Xlib.h>

class MCompositeWindow;
class MSwipeGestureExtension;
class MDimEffect;
class MDropShadowEffect;

// Quick launch bar: on a swipe from the bottom edge the home screen zooms out behind
// the application, the button panel slides in from the right and pushes the application
// left; closeAnimation() runs it all back.
class MQuickLaunchBarAnimation : public QParallelAnimationGroup
{
    Q_OBJECT
    friend class MSwipeGestureExtension;
public:
    MQuickLaunchBarAnimation(MSwipeGestureExtension *extension);

    void setApp(MCompositeWindow *cw);
    void setButtonPanel(MCompositeWindow *cw);
    void setZoomOutWindow(MCompositeWindow *cw);
    bool readyToAnimate() const;
    bool isActive() const;
    void openAnimation(qreal home_dim_start);
    void endAnimationNow();
    int highestZValue() const;
    QRegion panelRegion();
    void buttonEvent(const XButtonEvent *e);
    void motionEvent(int x, int y);

signals:
    void quickLaunchBarIsDone(bool ignore_next_button_release);

public slots:
    void closeAnimation();

protected:
    void updateCurrentTime(int currentTime);
    void updateState(QAbstractAnimation::State newState, QAbstractAnimation::State oldState);

private:
    void resetTargetObjects();
    bool disableMyClashingAnimations();

    QPointer<MCompositeWindow> app;             // 0x08
    QPointer<MCompositeWindow> button_panel;    // 0x0c
    QPointer<MCompositeWindow> zoom_out;        // 0x10 the home screen
    QPointer<MCompositeWindow> animated_app;    // 0x14 app while the bar is up
    QPropertyAnimation app_pos;                 // 0x18
    QPropertyAnimation app_dim;                 // 0x20 shadow effect's appDimFactor
    QPropertyAnimation home_scale;              // 0x28
    QPropertyAnimation home_dim;                // 0x30 dim effect's dimFactor
    QPropertyAnimation home_pos;                // 0x38
    QPropertyAnimation panel_scale;             // 0x40
    QPropertyAnimation panel_pos;               // 0x48
    QPropertyAnimation panel_opacity;           // 0x50
    MDimEffect *dim_effect;                     // 0x58
    MDropShadowEffect *shadow_effect;           // 0x5c
    bool opening;                               // 0x60 openAnimation() is running
    bool open;                                  // 0x61 open animation ended, bar is up
    MSwipeGestureExtension *ext;                // 0x64
    QRegion panel_region;                       // 0x68
    bool pressed;                               // 0x6c press on the swipe window while open
    int press_x;                                // 0x70 -1: none
    bool ignore_next_release;                   // 0x74
};

// Property cache of the windows the extension creates itself (swipe window, button panel).
class MDockPropertyCache : public MWindowPropertyCache
{
    Q_OBJECT
public:
    MDockPropertyCache(Window w, xcb_get_window_attributes_reply_t *attrs = 0,
                       xcb_get_geometry_reply_t *geom = 0, Damage damage_obj = 0)
        : MWindowPropertyCache(w, attrs, geom, damage_obj) {}

    void setTransientFor(Window w) { transient_for = w; }
};

#endif
