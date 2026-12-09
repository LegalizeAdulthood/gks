#ifndef GKS_HP239X_H
#define GKS_HP239X_H

#include <gks/gks.h>

// Additional HP 2393A and 2397A firmware line styles.
#define GLN_HP239X_PRESET_2 (-2392)
#define GLN_HP239X_PRESET_3 (-2393)
#define GLN_HP239X_PRESET_6 (-2396)
#define GLN_HP239X_PRESET_7 (-2397)

// Associate a supported GKS line type with a terminal dot mask. The most
// significant bit comes first. Repeat each bit from 1 through 255 times.
#define GESC_HP239X_SET_LINE_PATTERN (-23)
typedef struct Ghp239xlinepattern
{
    Gint lineType;
    Gint mask;
    Gint repeat;
} Ghp239xlinepattern;

// Control the display layers without changing graphics memory or input
// coordinates. Either layer can be left alone.
#define GESC_HP239X_SET_LAYERS (-37)
typedef enum Ghp239xlayer
{
    GHP239X_KEEP_LAYER,
    GHP239X_HIDE_LAYER,
    GHP239X_SHOW_LAYER
} Ghp239xlayer;

typedef struct Ghp239xlayers
{
    Ghp239xlayer alpha;
    Ghp239xlayer graphics;
} Ghp239xlayers;

// Select an HP 2397A user palette (1 through 15) on a standard open
// workstation. Supply eight colors to define a bank, or null to load a
// bank defined on this workstation. Bank zero with null restores the
// system colors in effect before the first bank selection.
#define GESC_HP2397A_SELECT_PALETTE (-38)
typedef struct Ghp2397apalette
{
    Gint bank;
    const Gcobundl *colors;
} Ghp2397apalette;

// Replace a rectangle of native indices in graphics memory. The upper
// left pixel uses upward Y and the data is packed top to bottom. Indices
// are 0 through 1 on the HP 2393A or 0 through 7 on the HP 2397A.
// GKS regeneration restores the retained picture.
#define GESC_HP239X_WRITE_RASTER (-39)
typedef struct Ghp239xrasterwrite
{
    Gipoint upperLeft;
    Gipoint dimensions;
    const Gint *pixels;
    Gint pixelCount;
} Ghp239xrasterwrite;

// Use with GP_STRING for fixed 27-degree graphics text slant.
#define GTXF_HP239X_SLANTED (-2391)

/* Prefix a standard open with raster=512: or raster=640: to set the native
 * raster before GKS establishes its device extent. Set the HP 2393A monitor
 * rear switch to match first. Without the prefix, duplex open detects the
 * existing raster.
 *
 * Prefix the connection with graphics=uk: for a terminal already configured
 * for UK 7-bit operation. Graphics labels accept the UTF-8 pound sign in
 * this mode. The prefix goes before status and transport options. */
#endif
