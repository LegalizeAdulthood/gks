#ifndef GKS_OUTLINE_FONTS_H
#define GKS_OUTLINE_FONTS_H

#include <gks/gks.h>

// Load a scalable face into the current GKS session.
// Pass {0, &request, sizeof(request)} in Gescin.workstation.
// Supply a Gint in Gescout.extension and sizeof(Gint) as the output capacity.
// Select the returned font at GP_STROKE precision.
#define GESC_LOAD_OUTLINE_FONT (-47)
typedef struct Goutlinefontload
{
    const Gchar *path;  // UTF-8 font filename
    Gint faceIndex;    // Zero-based face index in a collection
} Goutlinefontload;

#endif
