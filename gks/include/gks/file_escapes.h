#if !defined(GKS_FILE_ESCAPES_H)
#define GKS_FILE_ESCAPES_H

#include <gks/gks.h>

// Set a PostScript, EPS or PDF page's orientation before drawing on it.
// Pass a Gpageorientation in Gescin.workstation.
#define GESC_SET_PAGE_ORIENTATION (-7)
#define GPAGE_PORTRAIT 0
#define GPAGE_LANDSCAPE 1

typedef Gint Gpageorientation;

// Place the drawable area in points from the oriented page's lower left.
// Coordinates within GKS continue to be relative to the drawable area.
// For MX-80 and LA34, these dimensions place the existing GKS raster on
// the next form. Set placement and form size before drawing that page.
#define GESC_SET_PAGE_PLACEMENT (-8)
typedef struct Gpageplacement
{
    Gfloat left;
    Gfloat bottom;
    Gfloat width;
    Gfloat height;
} Gpageplacement;

// Select background coverage for the next drawing on the pending page.
// Painted backgrounds use the realized representation of color index zero.
#define GESC_SET_PAGE_BACKGROUND (-9)
#define GPAGE_BACKGROUND_AUTO 0
#define GPAGE_BACKGROUND_NONE 1
#define GPAGE_BACKGROUND_DRAWABLE 2
#define GPAGE_BACKGROUND_FULL 3

typedef Gint Gpagebackground;

// Select the cap for subsequently submitted polylines on PostScript, EPS, or PDF.
// Pass a Gfilelinecap in Gescin.workstation.
#define GESC_SET_LINE_CAP (-12)
#define GFILE_CAP_FLAT 0
#define GFILE_CAP_ROUND 1
#define GFILE_CAP_SQUARE 2

typedef Gint Gfilelinecap;

// Select the join for subsequently submitted polylines on PostScript, EPS, or PDF.
#define GESC_SET_LINE_JOIN (-13)
#define GFILE_JOIN_MITER 0
#define GFILE_JOIN_ROUND 1
#define GFILE_JOIN_BEVEL 2

typedef Gint Gfilelinejoin;

// Set the miter limit to a finite ratio of at least one. The default is ten.
#define GESC_SET_MITER_LIMIT (-14)
typedef Gfloat Gfilemiterlimit;

// Copy a name for the next CGM picture. An empty clear does not use it.
#define GESC_CGM_NAME_NEXT_PICTURE (-10)
typedef struct Gcgmpicturename
{
    const Gchar *name;
} Gcgmpicturename;

#endif
