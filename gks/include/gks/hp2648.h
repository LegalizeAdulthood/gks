#ifndef GKS_HP2648_H
#define GKS_HP2648_H

#include <gks/hp262x.h>

// The HP 2648A uses the same preset numbers as the other HP terminals.
#define GLN_HP2648A_PRESET_2 GLN_HP239X_PRESET_2
#define GLN_HP2648A_PRESET_3 GLN_HP239X_PRESET_3
#define GLN_HP2648A_PRESET_6 GLN_HP239X_PRESET_6
#define GLN_HP2648A_PRESET_7 GLN_HP239X_PRESET_7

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
