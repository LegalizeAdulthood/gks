#ifndef GKS_GDP_EXTENSIONS_H
#define GKS_GDP_EXTENSIONS_H

#include <gks/gks.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GGDP_RING = 8, GGDP_AED_BOUNDARY_FILL = 9, GGDP_TEK4014_INTENSITY_POINT = 10 };

// The distances from center to inner and outer define the two radii.
Gint gring(const Gpoint *center, const Gpoint *inner, const Gpoint *outer);

// Fill from seed until the indexed boundary or current fill color is met.
// Requires GNOCLIP and an AED output workstation. Replay uses its current pixels.
Gint gaedboundaryfill(const Gpoint *seed, Gint boundaryColor);

// The intensity code is a printable ASCII character from space through '}'.
// Table F-6 of the 4014 manual specifies focus and beam duration for each code.
Gint gtek4014intensitypoint(const Gpoint *position, Gint intensityCode);

#ifdef __cplusplus
}
#endif

#endif
