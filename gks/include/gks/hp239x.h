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

// Use with GP_STRING for fixed 27-degree graphics text slant.
#define GTXF_HP239X_SLANTED (-2391)

/* Prefix the connection with graphics=uk: for a terminal already configured
 * for UK 7-bit operation. Graphics labels accept the UTF-8 pound sign in
 * this mode. The prefix goes before status and transport options. */
#endif
