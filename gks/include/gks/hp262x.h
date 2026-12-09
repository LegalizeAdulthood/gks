#ifndef GKS_HP262X_H
#define GKS_HP262X_H

#include <gks/hp239x.h>

// The HP 262x and 239x use the same additional preset line styles.
#define GLN_HP262X_PRESET_2 GLN_HP239X_PRESET_2
#define GLN_HP262X_PRESET_3 GLN_HP239X_PRESET_3
#define GLN_HP262X_PRESET_6 GLN_HP239X_PRESET_6
#define GLN_HP262X_PRESET_7 GLN_HP239X_PRESET_7

// Associate a GKS line type with a dot mask. The repeat limit is
// 16 on the HP 2623A and 255 on the HP 2627A.
#define GESC_HP262X_SET_LINE_PATTERN GESC_HP239X_SET_LINE_PATTERN
typedef Ghp239xlinepattern Ghp262xlinepattern;

// Apply a one-time raster operation to an inclusive rectangle in native
// pixel coordinates with upward Y. These edits affect the current bitmap.
// GKS regeneration restores retained geometry.
#define GESC_HP262X_RASTER_OPERATION (-36)
typedef enum Ghp262xrastermode
{
    GHP262X_ERASE,
    GHP262X_COMPLEMENT
} Ghp262xrastermode;

typedef struct Ghp262xrasterop
{
    Gipoint lowerLeft;
    Gipoint upperRight;
    Ghp262xrastermode operation;
} Ghp262xrasterop;

// Use with GP_STRING for fixed 45-degree graphics text slant.
#define GTXF_HP262X_SLANTED (-2621)

// Prefix the connection with graphics=uk: for a terminal already configured
// for the UK 7-bit character set and fitted with the national graphics ROM.
// Put the prefix before status and transport options.
// Prefix a duplex connection with tablet: to use an attached HP 17623A.
// Put tablet: before graphics=uk: and any status or transport options.
#endif
