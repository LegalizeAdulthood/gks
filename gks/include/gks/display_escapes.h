#if !defined(GKS_DISPLAY_ESCAPES_H)
#define GKS_DISPLAY_ESCAPES_H

#include <gks/gks.h>

#define GREDRAW_EXPOSURE 0
#define GREDRAW_REGENERATION 1

typedef Gint Gredrawreason;

// Return normally. During a notification the handler can use the native
// drawing escape for wsId. Other GKS operations are reserved until it returns.
typedef void (*Gredrawhandler)(Gint wsId, Gredrawreason reason, void *context);

// The workstation calls the handler after presenting its backing image.
// A null handler unregisters the notification.
typedef struct Gdisplayredraw
{
    Gredrawhandler handler;
    void *context;
} Gdisplayredraw;

// Set a display's logical device width and height using a Gdisplayextent
// payload in Gescin.workstation. Both must be positive. Two zeros restore
// native coordinates. The mapping preserves aspect ratio at the lower left.
#define GESC_DISPLAY_SET_LOGICAL_EXTENT (-17)
typedef struct Gdisplayextent
{
    Gfloat width;
    Gfloat height;
} Gdisplayextent;

#endif
