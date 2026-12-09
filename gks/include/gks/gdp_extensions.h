#ifndef GKS_GDP_EXTENSIONS_H
#define GKS_GDP_EXTENSIONS_H

#include <gks/gks.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GGDP_RING = 8, GGDP_AED_BOUNDARY_FILL = 9 };

// The distances from center to inner and outer define the two radii.
Gint gring(const Gpoint *center, const Gpoint *inner, const Gpoint *outer);

// Fill from seed until the indexed boundary or current fill color is met.
// Requires GNOCLIP and an AED output workstation. Replay uses its current pixels.
Gint gaedboundaryfill(const Gpoint *seed, Gint boundaryColor);

#ifdef __cplusplus
}
#endif

#endif
