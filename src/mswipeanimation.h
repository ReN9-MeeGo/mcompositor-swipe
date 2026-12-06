#ifndef MSWIPEANIMATION_H
#define MSWIPEANIMATION_H

#include <mcompositewindowanimation.h>

class MSwipeGestureExtension;

// Window animation handler that hands every show/close/iconify/restore over to the swipe
// extension, which drives the windows itself.
class MSwipeAnimation : public MCompositeWindowAnimation
{
    Q_OBJECT
public:
    MSwipeAnimation(MSwipeGestureExtension *extension);
    ~MSwipeAnimation();

    void windowShown();
    void windowClosed();
    void windowIconified();
    void windowRestored();

private slots:
    void finalizeState();

private:
    bool started;   // 0x0c: one of the window*() hooks ran since the last finalizeState()
};

#endif
