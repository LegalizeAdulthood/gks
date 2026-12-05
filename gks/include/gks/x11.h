#if !defined(GKS_X11_H)
#define GKS_X11_H

#include <gks/config.h>

#if !defined(GKS_X11)
#error The GKS X11 backend is disabled
#endif

// Input is Gescin.workstation with a workstation ID and no payload.
#define GESC_X11_INQUIRE_HANDLES (-2)

struct _XDisplay;

// Borrowed Xlib Display and Window. Valid until the workstation closes.
typedef struct Gx11handles
{
    struct _XDisplay *display;
    unsigned long window;
} Gx11handles;

#endif
