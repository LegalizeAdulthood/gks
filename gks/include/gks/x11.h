#if !defined(GKS_X11_H)
#define GKS_X11_H

#include <gks/config.h>

#if !defined(GKS_X11)
#error The GKS X11 backend is disabled
#endif

#include <gks/display_escapes.h>

// Input is Gescin.workstation with a workstation ID and no payload.
#define GESC_X11_INQUIRE_HANDLES (-2)
#define GESC_X11_DRAW (-4)
// Pass a Gdisplayredraw in Gescin.workstation.
#define GESC_X11_NOTIFY_REDRAW (-16)

struct _XDisplay;

// Borrowed Xlib Display and Window. Valid until the workstation closes.
typedef struct Gx11handles
{
    struct _XDisplay *display;
    unsigned long window;
} Gx11handles;

struct _XGC;

// The callback borrows the Display, backing Drawable and a private Xlib GC.
// Use them only for drawing during the callback. The callback must return
// normally and may not call GKS. GKS regeneration discards native marks.
typedef void (*Gx11drawhandler)(struct _XDisplay *display, unsigned long drawable,
    struct _XGC *graphics, void *context);

// Payload for GESC_X11_DRAW in Gescin.workstation.
typedef struct Gx11drawing
{
    Gx11drawhandler draw;
    void *context;
} Gx11drawing;

#endif
