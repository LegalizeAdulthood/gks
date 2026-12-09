#ifndef GKS_HP2648_H
#define GKS_HP2648_H

#include <gks/hp262x.h>

// The HP 2648A uses the same preset numbers as the other HP terminals.
#define GLN_HP2648A_PRESET_2 GLN_HP239X_PRESET_2
#define GLN_HP2648A_PRESET_3 GLN_HP239X_PRESET_3
#define GLN_HP2648A_PRESET_6 GLN_HP239X_PRESET_6
#define GLN_HP2648A_PRESET_7 GLN_HP239X_PRESET_7

// Associate a GKS line type with an eight-bit native mask. The repeat
// factor is 1 through 16 on the HP 2648A.
#define GESC_HP2648A_SET_LINE_PATTERN GESC_HP262X_SET_LINE_PATTERN
typedef Ghp262xlinepattern Ghp2648alinepattern;

// Use with GP_STRING for fixed 45-degree HP 2648A graphics text slant.
#define GTXF_HP2648A_SLANTED GTXF_HP262X_SLANTED

// Pass Ghp2648azoom in Gescin.workstation. The center is in graphics
// memory pixels with upward Y. Magnification is 1 through 16 when
// enabled is 1. Set enabled to 0 to unzoom, ignoring the other fields.
#define GESC_HP2648A_SET_ZOOM (-24)

typedef struct Ghp2648azoom
{
    Gint enabled;
    Gint magnification;
    Gipoint center;
} Ghp2648azoom;

// Use the cartridge at its current file position. READ requires an
// eight-bit point-to-point host connection and returns a 720 by 360
// array of Gint indices, top row first. Use a null output and zero
// capacity to inquire the byte count without reading the cartridge.
// RESTORE uses JAM mode. Clear first to replace blank rows as well.
// To capture the current raster to cartridge, use GESC_DISPLAY_HARDCOPY.
#define GESC_HP2648A_READ_SNAPSHOT (-26)
#define GESC_HP2648A_RESTORE_SNAPSHOT (-27)

typedef struct Ghp2648asnapshot
{
    Gint drive;               // 1 for left, 2 for right
    Gint clearBeforeRestore;  // 0 for READ or overlay, 1 for replacement
} Ghp2648asnapshot;

#endif
