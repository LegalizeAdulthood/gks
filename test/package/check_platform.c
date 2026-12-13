#include <gks/gks.h>
#include <gks/gkserror.h>

#if defined(GKS_PACKAGE_WIN32)
#if !defined(GKS_WIN32) || !defined(GESC_WIN32_INQUIRE_WINDOW)
#error The installed package must expose the Win32 workstation API
#endif
#define WORKSTATION_TYPE GWSTYPE_WIN32
#elif defined(GKS_PACKAGE_X11)
#if !defined(GKS_X11) || !defined(GESC_X11_INQUIRE_HANDLES)
#error The installed package must expose the X11 workstation API
#endif
#define WORKSTATION_TYPE GWSTYPE_X11
#endif

int main(void)
{
    Gwscat category;
    if (gopengks(stderr, 0) != GERROR_NONE)
    {
        return 1;
    }

    const Gint result = ginqwscategory(WORKSTATION_TYPE, &category);

    const Gint closed = gclosegks();
    return result == GERROR_NONE && category == GOUTIN && closed == GERROR_NONE ? 0 : 1;
}
