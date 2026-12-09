#ifndef GKS_GDP_EXTENSIONS_H
#define GKS_GDP_EXTENSIONS_H

#include <gks/gks.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GGDP_RING = 8 };

// The distances from center to inner and outer define the two radii.
Gint gring(const Gpoint *center, const Gpoint *inner, const Gpoint *outer);

#ifdef __cplusplus
}
#endif

#endif
