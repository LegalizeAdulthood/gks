#ifndef GKS_DIRECT2D_H
#define GKS_DIRECT2D_H

#include <gks/config.h>

#if !defined(GKS_DIRECT2D)
#error The GKS Direct2D backend is disabled
#endif

#define GESC_DIRECT2D_DRAW (-46)

struct ID2D1RenderTarget;

// Borrow the backing target inside a drawing session until the callback
// returns. Balance clips and layers and leave BeginDraw and EndDraw to
// GKS. Return normally and avoid calling back into GKS. GKS restores the
// drawing state and replaces these marks when it regenerates the picture.
typedef void (*Gdirect2ddrawhandler)(struct ID2D1RenderTarget *target, void *context);

typedef struct Gdirect2ddrawing
{
    Gdirect2ddrawhandler draw;
    void *context;
} Gdirect2ddrawing;

#endif
