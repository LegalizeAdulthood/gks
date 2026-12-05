#include <gks/gks.h>
#include <gks/config.h>

#if defined(GKS_HAVE_X11) != defined(GKS_X11)
#error GKS_X11 must match the configured X11 backend
#endif

#if defined(GKS_HAVE_WIN32) != defined(GKS_WIN32)
#error GKS_WIN32 must match the configured Win32 backend
#endif

#if defined(GKS_X11) != defined(GKS_X11_H)
#error The umbrella header must include gks/x11.h when enabled
#endif

#if defined(GKS_X11) != defined(GESC_X11_DRAW)
#error Xlib drawing must only be declared when X11 is enabled
#endif

#if defined(GKS_X11) != defined(GESC_X11_INQUIRE_HANDLES)
#error The X11 inquiry must only be declared when X11 is enabled
#endif

#if defined(GKS_WIN32) != defined(GKS_WIN32_H)
#error The umbrella header must include gks/win32.h when enabled
#endif

#if defined(GKS_WIN32) != defined(GESC_WIN32_DRAW)
#error GDI drawing must only be declared when Win32 is enabled
#endif

#if defined(GKS_WIN32) != defined(GESC_WIN32_INQUIRE_WINDOW)
#error The Win32 inquiry must only be declared when Win32 is enabled
#endif
