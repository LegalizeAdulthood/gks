#if !defined(GKS_TERMINAL_ESCAPES_H)
#define GKS_TERMINAL_ESCAPES_H

#include <gks/gks.h>

// Open a supported terminal without clearing its existing picture.
// GKS regeneration can erase inherited marks because they cannot be replayed.
// For a Tektronix color terminal, configure the view and surface to match the
// workstation profile before opening it through this escape.
// For Whizzard and WY-370 Tektronix compatibility, select the emulation at the terminal.
// For an AED terminal, configure the raster, origin and indexed display mode
// to match the workstation profile. The inherited palette stays in use.
#define GESC_TERMINAL_OPEN_PRESERVING (-11)
typedef struct Gpreserveopen
{
    Gwstype type;
    const Gconn *connection;
} Gpreserveopen;

// Reserve 16 consecutive palette entries on an AED 767 or 1024.
// Start on a cleared framebuffer with backgroundIndex as its color.
// The application reserves those entries while antialiased pixels use them.
// Set firstRampIndex to zero to disable antialiasing.
#define GESC_AED_SET_ANTIALIASING (-19)
typedef struct Gaedantialias
{
    Gint baseIndex;       // 0 through 7
    Gint backgroundIndex;
    Gint firstRampIndex;  // 128 through 240, or zero to disable
} Gaedantialias;

#endif
