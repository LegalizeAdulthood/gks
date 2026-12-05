#if !defined(GKS_TERMINAL_ESCAPES_H)
#define GKS_TERMINAL_ESCAPES_H

#include <gks/gks.h>

// Open a supported terminal without clearing its existing picture.
// GKS regeneration can erase inherited marks because they cannot be replayed.
#define GESC_TERMINAL_OPEN_PRESERVING (-11)
typedef struct Gpreserveopen
{
    Gwstype type;
    const Gconn *connection;
} Gpreserveopen;

#endif
