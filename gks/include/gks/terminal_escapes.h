#if !defined(GKS_TERMINAL_ESCAPES_H)
#define GKS_TERMINAL_ESCAPES_H

#include <gks/gks.h>

// Open a supported terminal without clearing its existing picture.
// GKS regeneration can erase inherited marks because they cannot be replayed.
// For a Tektronix color terminal, configure the view and surface to match the
// workstation profile before opening it through this escape.
// For Whizzard and WY-370 Tektronix compatibility, select the emulation at the terminal.
// For an AED terminal, configure the raster, origin and indexed display mode
// to match the workstation profile. The inherited palette stays in use.
#define GESC_TERMINAL_OPEN_PRESERVING (-11)
typedef struct Gpreserveopen
{
    Gwstype type;
    const Gconn *connection;
} Gpreserveopen;

// Select AED writable and visible planes. Mask out protected planes
// from writable to draw or clear an overlay. Use 255 in both fields
// to restore ordinary indexed presentation. Pixel inquiries return the
// stored index before display masking.
#define GESC_AED_SET_PLANES (-44)
typedef struct Gaedplanes
{
    Gint writable;
    Gint visible;
} Gaedplanes;

// Select the IBM 7371/7372 pen velocity in centimeters per second (1-38).
// Zero restores the plotter default. This applies to every pen.
#define GESC_PLOTTER_SET_PEN_VELOCITY (-45)
typedef struct Gpenvelocity
{
    Gint centimetersPerSecond;
} Gpenvelocity;

// Control the non-destructive AED 767/1024 grid and cursor constraint.
// snapStep is a power of two from 1 through 128. One permits movement
// by a single pixel. Grid visibility does not change captured pixels.
#define GESC_AED_SET_GRID (-43)
typedef struct Gaedgrid
{
    Gint visible;
    Gint snapStep;
} Gaedgrid;

// Alternate one palette index between its base color and a second RGB
// color on AED terminals. Durations are fields in the range 1 through 255.
// Use zero for both durations to restore steady presentation. Indexed
// captures and color inquiries report the base palette.
#define GESC_AED_SET_PALETTE_BLINK (-42)
typedef struct Gaedblink
{
    Gint index;
    Gcobundl alternate;
    Gint baseFields;
    Gint alternateFields;
} Gaedblink;

// Reserve 16 consecutive palette entries on an AED 767 or 1024.
// Start on a cleared framebuffer with backgroundIndex as its color.
// The application reserves those entries while antialiased pixels use them.
// Set firstRampIndex to zero to disable antialiasing.
#define GESC_AED_SET_ANTIALIASING (-19)
typedef struct Gaedantialias
{
    Gint baseIndex;       // 0 through 7
    Gint backgroundIndex;
    Gint firstRampIndex;  // 128 through 240, or zero to disable
} Gaedantialias;

// Prefix the connection with color=1338a-file: for file-controlled color
// on either model, or color=1338a-aux: for auxiliary-controlled color on the
// HP 1351A. Configure the monitor and generator for the selected source.

// Route subsequent HP 1350A or 1351A picture data to selected CRT outputs.
// Bits 0 through 3 select outputs 1 through 4, and 15 restores all outputs.
// A restricted mask requires a configuration with independent CRT routing.
// Set blink to 1 only for outputs whose hardware switches are enabled.
// The connection prefix blink=1: through blink=7: declares those outputs.
// Output 4 cannot blink. Use blink=1: and mask 1 with Binary Z.
// Auxiliary color and auxiliary speed share the control bits with blink.
// Control HP 1350A/1351A beam blanking and switch resident frames. Use
// -1 to leave blanking or a frame slot alone. Frame names are GKS segment
// names. The switch affects this device until visibility is edited or the
// picture is regenerated.
#define GESC_HP135X_SET_PICTURE (-40)
typedef struct Ghp135xpicture
{
    Gint blanked;
    Gint hideFrame;
    Gint showFrame;
} Ghp135xpicture;

#define GESC_HP135X_SET_PRESENTATION (-22)
typedef struct Ghp135xpresentation
{
    Gint displayMask;
    Gint blink;  // 0 for steady output, 1 for hardware blink
} Ghp135xpresentation;

// Blink writes made after this setting on a GIGI. The terminal shares
// color and blink within 12-pixel groups. Turning this off makes future
// writes steady. Pixel inquiries return the stored color index.
#define GESC_GIGI_SET_WRITE_BLINK (-33)
typedef struct Ggigiblink
{
    Gint enabled;
} Ggigiblink;

// Set persistent ReGIS writing controls on VT125, VT240 and VT241.
// Bits 0 and 1 select the writable planes. The custom table is available
// on the VT125. Its entries are indexed by the old pixel value and apply
// to set and clear bits of the writing pattern. Regeneration uses the
// current controls. An ordinary screen clear still clears both planes.
#define GESC_REGIS_SET_WRITE_CONTROLS (-32)
typedef enum Gregiswritemode
{
    GREGIS_REPLACE,
    GREGIS_ERASE,
    GREGIS_COMPLEMENT,
    GREGIS_CUSTOM
} Gregiswritemode;

typedef struct Gregiswrite
{
    Gregiswritemode mode;
    Gint planeMask;
    Gint patternOne[4];
    Gint patternZero[4];
} Gregiswrite;

// Clip and repaint a Whizzard 1645 display list in a native viewport.
// Bounds are inclusive device pixels with upward Y. Disable to restore
// the full raster. Set repaint to 1 to repaint an unchanged viewport.
// Direct pixel writes are outside the resident display list.
#define GESC_WHIZZARD_SET_VIEWPORT (-34)
typedef struct Gwhizzardviewport
{
    Gipoint lowerLeft;
    Gipoint upperRight;
    Gint enabled;
    Gint repaint;
} Gwhizzardviewport;

// Use Wyse Special Point Plot for subsequent native dot markers. The
// firmware draws dots at 50 percent or above. Set percent to -1 to
// restore ordinary Point Plot. Palette colors are selected separately.
#define GESC_WY370_SET_POINT_INTENSITY (-35)
typedef struct Gwy370pointintensity
{
    Gint percent;
} Gwy370pointintensity;

// Copy the current device picture using Gescin.workstation. A zero origin
// and zero dimensions select the full picture. An explicit region uses
// native pixels with an upward Y origin at its upper left.
// An optional Gescout.extension holds Ghardcopyresult. The operation takes
// effect even when no result is supplied. It is never retained for replay.
#define GESC_DISPLAY_HARDCOPY (-25)

typedef enum Ghardcopytarget
{
    GHC_PRINTER = 1,
    GHC_STORAGE_COPIER, // Use copier: for a 4010-1 or 4014-1 with a copier.
    GHC_VIDEO_COPIER,
    GHC_COLOR_COPIER,
    GHC_CARTRIDGE
} Ghardcopytarget;

enum
{
    GHC_POSITIVE = 1,
    GHC_DIALOG_ONLY = 2,
    GHC_STORAGE_ONLY = 4,
    GHC_EXPANDED = 8,
    GHC_COMPRESSED = 16,
    GHC_GRAPHICS_ONLY = 32,
    GHC_INCLUDE_REFRESH = 64, // Fix refreshed marks on a 4114 or 4116.
    GHC_TEK_OPTION_09 = 128, // Declares a 4113 or 4115 color copier interface.
    GHC_SET_PAPER_OFFSET = 256 // Set a persistent ReGIS printer offset.
};

typedef struct Ghardcopy
{
    Gipoint upperLeft;
    Gipoint dimensions;
    Ghardcopytarget destination;
    Gint copies;
    Gint options;
    // Raster Tektronix printers use the SELECT HARDCOPY INTERFACE code.
    // HP 2623A and 2627A use 0 or 4 for the configured external printer.
    // HP 2623A also accepts 6 for the optional integral printer.
    // HP 2393A and 2397A use 0 (default external device) or 4 through 6
    // for the configured raster-capable printer.
    // Printer offsets and other unit numbers use the device's units.
    Gipoint paperOffset;
    Gint unit;
} Ghardcopy;

typedef enum Ghardcopycompletion
{
    GHC_SUBMITTED, // The route cannot confirm the copy itself.
    GHC_COMPLETED
} Ghardcopycompletion;

typedef struct Ghardcopyresult
{
    Ghardcopycompletion completion;
    Gint pictureChanged; // One if copying changed the device picture.
} Ghardcopyresult;

#endif
