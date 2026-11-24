#ifndef XRECORD_COMPAT_H
#define XRECORD_COMPAT_H

// Minimal subset of <X11/extensions/record.h> (libXtst), which is missing from the
// Harmattan sysroot. Type names and layouts follow libXtst so that mangled names and
// structure offsets match the original.
#include <X11/Xlib.h>

#define XRecordFromServer           0
#define XRecordFromClient           1
#define XRecordClientStarted        2
#define XRecordClientDied           3
#define XRecordStartOfData          4
#define XRecordEndOfData            5

#define XRecordCurrentClients       1
#define XRecordFutureClients        2
#define XRecordAllClients           3

typedef unsigned long XRecordClientSpec;
typedef unsigned long XRecordContext;

typedef struct {
    unsigned char first;
    unsigned char last;
} XRecordRange8;

typedef struct {
    unsigned short first;
    unsigned short last;
} XRecordRange16;

typedef struct {
    XRecordRange8 ext_major;
    XRecordRange16 ext_minor;
} XRecordExtRange;

typedef struct {
    XRecordRange8 core_requests;
    XRecordRange8 core_replies;
    XRecordExtRange ext_requests;
    XRecordExtRange ext_replies;
    XRecordRange8 delivered_events;
    XRecordRange8 device_events;
    XRecordRange8 errors;
    Bool client_started;
    Bool client_died;
} XRecordRange;

typedef struct {
    XID id_base;
    Time server_time;
    unsigned long client_seq;
    int category;
    Bool client_swapped;
    unsigned char *data;
    unsigned long data_len;
} XRecordInterceptData;

typedef void (*XRecordInterceptProc)(XPointer, XRecordInterceptData *);

extern "C" {
XRecordRange *XRecordAllocRange(void);
XRecordContext XRecordCreateContext(Display *dpy, int datum_flags,
                                    XRecordClientSpec *clients, int nclients,
                                    XRecordRange **ranges, int nranges);
Status XRecordRegisterClients(Display *dpy, XRecordContext context, int datum_flags,
                              XRecordClientSpec *clients, int nclients,
                              XRecordRange **ranges, int nranges);
Status XRecordUnregisterClients(Display *dpy, XRecordContext context,
                                XRecordClientSpec *clients, int nclients);
Status XRecordEnableContextAsync(Display *dpy, XRecordContext context,
                                 XRecordInterceptProc callback, XPointer closure);
void XRecordProcessReplies(Display *dpy);
Status XRecordDisableContext(Display *dpy, XRecordContext context);
void XRecordFreeData(XRecordInterceptData *data);
Status XRecordFreeContext(Display *dpy, XRecordContext context);
}

#endif
