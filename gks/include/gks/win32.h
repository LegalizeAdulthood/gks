#if !defined(GKS_WIN32_H)
#define GKS_WIN32_H

#include <gks/config.h>

#if !defined(GKS_WIN32)
#error The GKS Win32 backend is disabled
#endif

// Input is Gescin.workstation with a workstation ID and no payload.
#define GESC_WIN32_INQUIRE_WINDOW (-3)

struct HWND__;

// Borrowed HWND. Valid until the native window is destroyed.
typedef struct Gwin32window
{
    struct HWND__ *window;
} Gwin32window;

#endif
