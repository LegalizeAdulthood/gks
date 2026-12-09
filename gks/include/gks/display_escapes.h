#if !defined(GKS_DISPLAY_ESCAPES_H)
#define GKS_DISPLAY_ESCAPES_H

#include <gks/gks.h>

#define GREDRAW_EXPOSURE 0
#define GREDRAW_REGENERATION 1

typedef Gint Gredrawreason;

// Return normally. During a notification the handler can use the native
// drawing escape for wsId. Other GKS operations are reserved until it returns.
typedef void (*Gredrawhandler)(Gint wsId, Gredrawreason reason, void *context);

// The workstation calls the handler after presenting its backing image.
// A null handler unregisters the notification.
typedef struct Gdisplayredraw
{
    Gredrawhandler handler;
    void *context;
} Gdisplayredraw;

// Set a display's logical device width and height using a Gdisplayextent
// payload in Gescin.workstation. Both must be positive. Two zeros restore
// native coordinates. The mapping preserves aspect ratio at the lower left.
#define GESC_DISPLAY_SET_LOGICAL_EXTENT (-17)
typedef struct Gdisplayextent
{
    Gfloat width;
    Gfloat height;
} Gdisplayextent;

// Pass a Gdisplayretention in Gescin.workstation. The setting applies
// to subsequent nonsegment output. Discarded primitives remain available
// through their first successful presentation. Segment storage is retained.
#define GESC_DISPLAY_SET_NONSEGMENT_RETENTION (-18)
#define GDISPLAY_RETAIN_NONSEGMENT 0
#define GDISPLAY_DISCARD_NONSEGMENT 1

typedef Gint Gdisplayretention;

// Position a native framebuffer view using a Gdisplayview payload.
// upperLeft is a memory pixel with upward Y. zoom is an integer
// magnification for each axis. Drawing keeps its GKS transformation.
// VT125 views wrap in the 768 by 256 bitmap and support 1x or 2x per axis.
// The unscrolled top row is 255. The GKS raster still covers 240 rows.
#define GESC_DISPLAY_SET_VIEW (-20)
typedef struct Gdisplayview
{
    Gipoint upperLeft;
    Gipoint zoom;
} Gdisplayview;

// Shift the device bitmap by a signed pixel delta with rightward X and
// upward Y. The operation clips to the physical bitmap. It leaves
// retained GKS geometry in place for the next regeneration.
#define GESC_DISPLAY_SCROLL_BITMAP (-30)
typedef struct Gdisplayscroll
{
    Gipoint delta;
} Gdisplayscroll;

// Select VT330 or VT340 graphics pages on a single session configured
// with two graphics pages. Declare this setup with pages=2: before the
// workstation connection. The page numbers are 0 and 1.
// GKS drawing and shadow pixel inquiries use the drawing page. Device
// hardcopy captures the displayed page and regeneration redraws the GKS
// picture on the drawing page.
#define GESC_DISPLAY_SET_PAGES (-31)
typedef struct Gdisplaypages
{
    Gint drawing;
    Gint displayed;
} Gdisplaypages;

// Copy a device raster rectangle on the current surface. Coordinates
// identify the upper-left pixels with upward Y. Both rectangles must
// fit and must not overlap. GKS regeneration restores retained geometry.
#define GESC_DISPLAY_COPY_PIXELS (-41)
typedef struct Gpixelcopy
{
    Gipoint source;
    Gipoint destination;
    Gipoint dimensions;
} Gpixelcopy;

// Read a rectangular region of the workstation raster. Supply a Gpixelread
// in Gescin.workstation and a Gint array in Gescout.extension. The origin
// is a native pixel with upward Y. Samples are tightly packed in rows
// from top to bottom and left to right. The region must fit the raster.
// Pass no Gescout and zero capacity to query the required size in bytes.
// The escape reports unavailable formats as GERROR_WS_NO_PIXEL_READBACK.
#define GESC_DISPLAY_READ_PIXELS (-21)

typedef enum Gpixelformat
{
    GPIXEL_INDEX, // Native palette index
    GPIXEL_RGB,   // Packed 8-bit channels as 0xRRGGBB
    GPIXEL_MASK   // Zero or one
} Gpixelformat;

typedef struct Gpixelread
{
    Gipoint upperLeft;
    Gipoint dimensions;
    Gpixelformat format;
} Gpixelread;

#endif
