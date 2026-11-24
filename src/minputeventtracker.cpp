#include <QX11Info>
#include <string.h>
#include "xrecord-compat.h"
#include "minputeventtracker.h"

class MInputEventTrackerPrivate
{
public:
    enum State { Idle, Pressed, Released };

    Display *dpy;               // the tracker's own (data) display connection
    XRecordContext context;
    XRecordClientSpec client;   // recorded client, 0 = not recording
    int state;

    static void xrecord_cb(char *closure, XRecordInterceptData *data);
};

void MInputEventTrackerPrivate::xrecord_cb(char *closure, XRecordInterceptData *data)
{
    MInputEventTrackerPrivate *d = reinterpret_cast<MInputEventTracker *>(closure)->d;
    if (d->client && data->category == XRecordFromServer) {
        const unsigned char *ev = data->data;
        switch (d->state) {
        case Idle:
            if (ev[0] == ButtonPress)
                d->state = Pressed;
            break;
        case Pressed:
            if (ev[0] == ButtonRelease)
                d->state = Released;
            break;
        }
    }
    XRecordFreeData(data);
}

void MInputEventTracker::unrecord()
{
    if (!d->client)
        return;
    Display *dpy = QX11Info::display();
    XRecordDisableContext(dpy, d->context);
    XRecordUnregisterClients(dpy, d->context, &d->client, 1);
    d->client = 0;
    emit fingerReleased();
}

void MInputEventTracker::processReplies()
{
    XEvent ev;
    XRecordProcessReplies(d->dpy);
    while (XPending(d->dpy))
        XNextEvent(d->dpy, &ev);
    if (d->client && d->state == MInputEventTrackerPrivate::Released)
        unrecord();
}

bool MInputEventTracker::record(unsigned long client)
{
    Display *dpy = QX11Info::display();
    XRecordRange *range = XRecordAllocRange();
    memset(range, 0, sizeof(XRecordRange));
    range->device_events.first = ButtonPress;
    range->device_events.last = ButtonRelease;

    if (!d->context) {
        d->client = client;
        d->context = XRecordCreateContext(dpy, 0, &d->client, 1, &range, 1);
    } else {
        if (d->client) {
            XRecordDisableContext(dpy, d->context);
            XRecordUnregisterClients(dpy, d->context, &d->client, 1);
            d->client = 0;
        }
        d->client = client;
        XRecordRegisterClients(dpy, d->context, 0, &d->client, 1, &range, 1);
    }
    XFree(range);
    XSync(dpy, False);
    d->state = MInputEventTrackerPrivate::Idle;
    bool ok = XRecordEnableContextAsync(d->dpy, d->context,
                                        (XRecordInterceptProc)MInputEventTrackerPrivate::xrecord_cb,
                                        (XPointer)this);
    XFlush(d->dpy);
    if (!ok)
        qWarning("MInputEventTracker::record() failed");
    return ok;
}

MInputEventTracker::~MInputEventTracker()
{
    delete d;
}

MInputEventTracker::MInputEventTracker(QObject *parent, Display *dpy)
    : QSocketNotifier(ConnectionNumber(dpy), QSocketNotifier::Read, parent)
{
    d = new MInputEventTrackerPrivate;
    d->dpy = dpy;
    d->context = 0;
    d->client = 0;
    connect(this, SIGNAL(activated(int)), this, SLOT(processReplies()));
}
