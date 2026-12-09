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

/* Select and configure a native Tektronix view on a normally opened raster
 * terminal. The window uses terminal drawing units. The viewport uses
 * normalized screen coordinates. All bounds are inclusive and Y is up.
 * Surface 1 shares the workstation color representations across views.
 * Settings affect subsequent drawing and native GIN. They do not replay
 * the GKS picture or change its workstation transformation. */
#define GESC_TEK_SET_NATIVE_VIEW (-28)

typedef struct Gteknativeview
{
    Gint view;
    Gipoint windowLower;
    Gipoint windowUpper;
    Gipoint viewportLower;
    Gipoint viewportUpper;
    Gint surface;
    Gint wipeIndex;
    Gint borderIndex;
    Gint visibility; /* 0 hidden, 1 visible, 2 blinking */
    Gint priority;
} Gteknativeview;

/* Apply selected native GIN controls. Speed levels are 1 through 12.
 * Use highPressureSpeed 0 for a single shifted/high-pressure speed.
 * The stroke interval is combined with the GKS stroke distance filter. */
#define GESC_TEK_SET_GIN_CONTROLS (-29)
enum
{
    GTEK_GIN_PICK_APERTURE = 1,
    GTEK_GIN_CURSOR_SPEED = 2,
    GTEK_GIN_CURSOR_COLOR = 4,
    GTEK_GIN_STROKE_INTERVAL = 8
};

typedef struct Gtekgincontrols
{
    Gint options;
    Gint apertureWidth;    /* Terminal units, 0 through 4095 */
    Gint normalSpeed;
    Gint shiftedSpeed;
    Gint highPressureSpeed;
    Gcobundl cursorColor;
    Gint strokeInterval;   /* Milliseconds, 0 through 32767 */
} Gtekgincontrols;

#endif
