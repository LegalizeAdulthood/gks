#if !defined(GKS_FILE_ESCAPES_H)
#define GKS_FILE_ESCAPES_H

#include <gks/gks.h>

// Set a PostScript, EPS or PDF page's orientation before drawing on it.
// Pass a Gpageorientation in Gescin.workstation.
#define GESC_SET_PAGE_ORIENTATION (-7)
#define GPAGE_PORTRAIT 0
#define GPAGE_LANDSCAPE 1

typedef Gint Gpageorientation;

#endif
