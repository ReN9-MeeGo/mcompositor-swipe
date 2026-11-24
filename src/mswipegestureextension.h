#ifndef MSWIPEGESTUREEXTENSION_H
#define MSWIPEGESTUREEXTENSION_H

#include <QObject>
#include <QTransform>
#include <QAbstractAnimation>
#include <QTimer>
#include <QPointer>
#include <QPoint>
#include <mcompositemanagerextension.h>
#include <mcompmgrextensionfactory.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>

class QPropertyAnimation;
class MCompositeWindow;
class MCompositeWindowGroup;
class MCompositeWindowAnimation;
class MWindowPropertyCache;
class MStatusBarTexture;
class MDimEffect;
class MDropShadowEffect;
class MSwipeParallelAnimation;
class MQuickLaunchBarAnimation;
class MInputEventTracker;
class Finker;

class MSwipeGestureExtension : public MCompositeManagerExtension
{
    Q_OBJECT

public:
    // Screen edge a swipe started from, in X screen coordinates (pressEdge()); NoSwipe also
    // means "cancelled". FromLeft/FromRight are horizontal swipes.
    enum SwipeDirection { FromLeft = 0, FromTop = 1, FromRight = 2, FromBottom = 3, NoSwipe = 4 };
    enum HomePathType { HomePath0, HomePath1 };       // TODO: names/values unverified

    MSwipeGestureExtension(QObject *parent = 0);

    MStatusBarTexture *statusbarTexture() const;
    const QTransform &portraitTransform() const { return portrait_transform; }

    void dumpState() const;
    bool x11Event(XEvent *event);
    void afterX11Event(XEvent *event);

    void initAnimation();
    void setupValues(qreal progress, bool to_app);
    void setTotalDuration(int ms);
    void setHomePath(HomePathType type, qreal value);
    void setReverseDesktopZoom(bool a, bool b);
    void setupCurrentAppAnimation(MCompositeWindow *cw, bool a, bool b);
    MCompositeWindow *setupDesktopAnimation(MCompositeWindow *cw);
    void setupStatusbarAnimation(MCompositeWindow *a, MCompositeWindow *b, MDimEffect *dim,
                                 MDropShadowEffect *shadow, QPropertyAnimation *pa,
                                 QPropertyAnimation *pb);
    void setupTSLockAnimation(MCompositeWindow *cw);
    void startSwipeAnim(bool b);
    void finishAnyOldAnimation();
    void addWithTransientsToWindowGroup(MCompositeWindowGroup *group,
                                        MCompositeWindow *cw) const;
    MCompositeWindow *topmostApp(MCompositeWindow *cw);
    MCompositeWindow *desktopRolePlayer(MCompositeWindow *cw, bool b);
    void closeWindowAndParents(MCompositeWindow *cw);
    void possiblyModifyDontIconify();
    void switch_to_view(int view);

    // input / gesture recognition (override library scope)
    bool translateXI2DeviceEvent(const XIDeviceEvent *xev);
    void extractStateOfPrimaryTouchpoint(const XIDeviceEvent *xev, int *x, int *y, bool *pressed);
    bool buttonEvent(XButtonEvent *e);
    bool motionEvent(Window w, int x, int y, bool compress);
    int startSwipeType(XButtonEvent *e) const;  // 0 none, 1/2 bottom-edge halves, 3 top edge (app-relative)
    bool canStartSwipe();
    qreal swipeProgress(int x, int y);
    int get_swipe_action();                     // 0 none, 1 minimize, 2 close, 3 launcher, 4 switcher, 5 events
    void synthButtonEvent(const QPoint *press, const QPoint *release);
    void setupSwipeArea(bool force);
    int getDeviceRotation() const;
    int getAppRotation(MCompositeWindow *cw) const;
    bool qlbPreconditionsMet();

signals:
    void enabledChanged(bool);

public slots:
    void setCurrentApp(Qt::HANDLE window);
    void endAnimation();
    void remapSwipeWindow();

private slots:
    void customRegionChanged(MWindowPropertyCache *pc);
    void forceSkippingTaskbar(MCompositeWindow *cw, bool force);
    void closeWindowRequest(MCompositeWindow *cw);
    void windowHung(MCompositeWindow *w, bool is_hung);
    void initializedWindow(MCompositeWindow *window);
    void swipeAway();
    void appPositionStopped(QAbstractAnimation::State oldState,
                            QAbstractAnimation::State newState);
    void quickLaunchBarTimerTimeout();
    void quickLaunchBarFinished(bool ignore_next_button_release);
    void displayOff(bool is_off_now);
    void screenTopEdge(QString top_edge);
    void damageReceived(MCompositeWindow *cw);
    void animationStopped(MCompositeWindowAnimation *a);
    void animationStarted(MCompositeWindowAnimation *a);

public:
    // Declaration order/access of the remaining members is not known yet; everything is
    // public so the pieces can be matched independently. Unnamed f_XX = offset 0xXX.
    void windowIconified(MCompositeWindow *cw, bool b);
    void windowRestored(MCompositeWindow *cw);
    void windowShown(MCompositeWindow *cw);

    QPropertyAnimation *f_08;
    QPropertyAnimation *f_0c;
    QPropertyAnimation *f_10;
    QPropertyAnimation *f_14;
    QPropertyAnimation *f_18;
    MSwipeParallelAnimation *parallel_anim;     // 0x1c
    QPointer<MCompositeWindow> current_app;     // 0x20
    QPointer<MCompositeWindow> next_app;        // 0x24 made current when current_app unmaps
    QPropertyAnimation *f_28;
    MDimEffect *dim_effect;                     // 0x2c
    MDropShadowEffect *shadow_effect;           // 0x30
    MCompositeWindowGroup *f_34;
    MCompositeWindow *f_38;
    int f_3c;
    MStatusBarTexture *sbtex;                   // 0x40
    Window swipe_window;                        // 0x44 InputOnly window covering the edges
    XRectangle *swipe_rects;                    // 0x48 its input shape (new[]'d)
    int n_swipe_rects;                          // 0x4c
    SwipeDirection swipe_dir;                   // 0x50 current swipe
    SwipeDirection last_swipe_dir;              // 0x54 last completed swipe
    bool swipe_running;                         // 0x58
    int swipe_type;                             // 0x5c 3 = touch screen lock transition, 4 = ?
    bool swipe_accepted;                        // 0x60 recognised, not cancelled
    int f_64;
    bool button_down;                           // 0x68 press seen on swipe_window
    bool ignore_next_release;                   // 0x69 quickLaunchBarFinished()
    QTimer progress_timer;                      // 0x6c
    QTimer qlb_timer;                           // 0x84
    XDevice *touch_device;                      // 0x9c XOpenDevice("Atmel*"), XTest injection
    MQuickLaunchBarAnimation *qlb_animation;    // 0xa0
    QTransform portrait_transform;              // 0xa4
    int swipe_action;                           // 0xd0 get_swipe_action()
    int f_d4;
    bool xi_pressed;                            // 0xd8 XI2 touch currently down
    int xi_last_x;                              // 0xdc
    int xi_last_y;                              // 0xe0
    int xi_opcode;                              // 0xe4 XInputExtension major opcode
    XIDeviceInfo *xi_master;                    // 0xe8 XIQueryDevice() of the master pointer
    MInputEventTracker *input_tracker;          // 0xec
    Finker *finker;                             // 0xf0
    QPointer<MCompositeWindow> f_f4;
    int f_f8;
    char pad_fc[0x110 - 0xfc];
    MWindowPropertyCache *dock_pc;              // 0x110 MDockPropertyCache of swipe_window
    int f_114;
};

// Gesture direction recogniser (heap object at MSwipeGestureExtension::finker).
class Finker
{
public:
    bool recognize(MSwipeGestureExtension::SwipeDirection *dir);
    // ctor: config(swipe-parallel-threshold, swipe-parallel-maxangle, swipe-threshold, swipe-maxangle)
    void config(unsigned par_threshold, unsigned par_maxangle, unsigned threshold, unsigned maxangle);

    float tan_a;            // 0x00 tan(par_maxangle)
    float tan_b;            // 0x04 tan(90 - par_maxangle)
    float tan_c;            // 0x08 tan(maxangle)
    float tan_d;            // 0x0c tan(90 - maxangle)
    unsigned par_threshold; // 0x10 swipe-parallel-threshold (px, across the swipe)
    unsigned threshold;     // 0x14 swipe-threshold (px, along the swipe)
    unsigned min_dist2;     // 0x18 (par_threshold * threshold)^2
    QPoint start;           // 0x1c press point
    QPoint end;             // 0x24 latest point
};

class NokiaSwipeExtension : public QObject, public MCompmgrExtensionFactory
{
    Q_OBJECT
    Q_INTERFACES(MCompmgrExtensionFactory)
public:
    MCompositeManagerExtension *create();
    QString extensionName();
};

#endif
