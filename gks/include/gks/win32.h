#if !defined(GKS_WIN32_H)
#define GKS_WIN32_H

#include <gks/config.h>

#if !defined(GKS_WIN32) && !defined(GKS_DIRECT2D)
#error The GKS Win32 backend is disabled
#endif

#include <gks/display_escapes.h>

// Input is Gescin.workstation with a workstation ID and no payload.
#define GESC_WIN32_INQUIRE_WINDOW (-3)
// Pass a Gdisplayredraw in Gescin.workstation.
#define GESC_WIN32_NOTIFY_REDRAW (-15)

struct HWND__;

// Borrowed HWND. Valid until the native window is destroyed.
typedef struct Gwin32window
{
    struct HWND__ *window;
} Gwin32window;

#if defined(GKS_WIN32)
#define GESC_WIN32_DRAW (-5)

struct HDC__;

// Borrow the backing HDC for drawing until the callback returns. Return
// normally, keep borrowed GDI objects alive, and avoid calls into GKS.
// The workstation restores DC attributes and discards native marks on GKS
// regeneration.
typedef void (*Gwin32drawhandler)(struct HDC__ *device, void *context);

// Payload for GESC_WIN32_DRAW in Gescin.workstation.
typedef struct Gwin32drawing
{
    Gwin32drawhandler draw;
    void *context;
} Gwin32drawing;
#endif

#endif
