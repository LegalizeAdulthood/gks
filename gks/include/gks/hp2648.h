#ifndef GKS_HP2648_H
#define GKS_HP2648_H

#include <gks/hp262x.h>

// Use with GP_STRING for fixed 45-degree HP 2648A graphics text slant.
#define GTXF_HP2648A_SLANTED GTXF_HP262X_SLANTED

// Pass Ghp2648azoom in Gescin.workstation. The center is in graphics
// memory pixels with upward Y. Magnification is 1 through 16 when
// enabled is 1. Set enabled to 0 to unzoom, ignoring the other fields.
#define GESC_HP2648A_SET_ZOOM (-24)

typedef struct Ghp2648azoom
{
    Gint enabled;
    Gint magnification;
    Gipoint center;
} Ghp2648azoom;

#endif
