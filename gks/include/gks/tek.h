#ifndef GKS_TEK_H
#define GKS_TEK_H

#include <gks/gks.h>

/* Additional Tektronix raster line patterns. Facilities report the presets
 * distinct from the standard GKS patterns on the selected terminal. */
#define GLN_TEK_PRESET_3 (-4203)
#define GLN_TEK_PRESET_4 (-4204)
#define GLN_TEK_PRESET_5 (-4205)
#define GLN_TEK_PRESET_6 (-4206)
#define GLN_TEK_PRESET_7 (-4207)

/* Fixed-size Tektronix raster marker shapes. */
#define GMK_TEK_SMALL_PLUS (-4261)
#define GMK_TEK_SQUARE (-4266)
#define GMK_TEK_DOTTED_DIAMOND (-4267)
#define GMK_TEK_SQUARE_DOT (-4268)
#define GMK_TEK_HATCHED_DIAMOND (-4269)
#define GMK_TEK_INVERSE_PLUS (-4270)

/* Use GP_STROKE. The UK 7-bit code '#' selects the pound sign. */
#define GTXF_TEK_UK (-4201)
#define GTXF_TEK_UK_SLANTED (-4202)

/* Use GP_STROKE. Selecting this font reserves terminal stroke font 30000
 * on a normal open. Eligible ASCII A glyphs use the GKS host stroke data. */
#define GTXF_TEK_DOWNLOADED (-4208)

#endif
