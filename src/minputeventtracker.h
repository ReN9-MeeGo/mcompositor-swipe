#ifndef MINPUTEVENTTRACKER_H
#define MINPUTEVENTTRACKER_H

#include <QSocketNotifier>
#include <X11/Xlib.h>

class MInputEventTrackerPrivate;

// Watches (via the XRecord extension) the core ButtonPress/ButtonRelease events delivered
// to one X client and emits fingerReleased() once that client has seen a press followed
// by a release (or when recording is stopped).
class MInputEventTracker : public QSocketNotifier
{
    Q_OBJECT
public:
    MInputEventTracker(QObject *parent, Display *dpy);
    ~MInputEventTracker();

    bool record(unsigned long client);
    void unrecord();

signals:
    void fingerReleased();

private slots:
    void processReplies();

private:
    MInputEventTrackerPrivate *d;
    friend class MInputEventTrackerPrivate;
};

#endif
