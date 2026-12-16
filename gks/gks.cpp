#include <gks/hp1350a.h>
#include <gks/hp2393a.h>
#include <gks/hp2397a.h>
#include <gks/hp2623a.h>
#include <gks/hp2627a.h>
#include <gks/aed1024.h>
#include <gks/wy370.h>
#include <gks/hpgl.h>
#include <gks/calcomp81.h>
#include <gks/calcomp1043gt.h>
#include <gks/calcomp_drum.h>
#include <gks/tek4661.h>
#include <gks/tek4662.h>
#include <gks/tek4663.h>
#include <gks/postscript.h>
#include <gks/pdf.h>
#include <gks/svg.h>
#include <gks/mx80.h>
#include <gks/raster_printer_workstation.h>
#include <gks/la34.h>
#include <gks/png_workstation.h>
#include <gks/wy370_palette.h>
#include <gks/aed512.h>
#include <gks/aed_color.h>
#include <gks/aed767.h>
#include <gks/hp2648a.h>
#include <gks/regis.h>
#include <gks/whizzard.h>
#include <gks/input_queue.h>
#include <gks/marker.h>
#include <gks/metafile.h>
#include <gks/request_input.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/workstation.h>
#ifdef GKS_OPENGL
#include <gks/opengl_workstation.h>
#endif
#include <gks/segment_motion.h>
#include <gks/resident_segment_edit.h>
#include <gks/tek4014.h>
#include <gks/tek402x.h>
#include <gks/tek4105.h>
#include <gks/tek4107.h>
#include <gks/tek4111.h>
#include <gks/tek4112.h>
#include <gks/tek4113.h>
#include <gks/tek4114.h>
#include <gks/tek4115.h>
#include <gks/tek4116.h>
#include <gks/tek4205.h>
#include <gks/tek4207.h>
#include <gks/tek_color_open.h>
#include <gks/display_escapes.h>
#include <gks/hardcopy.h>
#include <gks/terminal_control.h>
#include <gks/terminal_escapes.h>
#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
#include <gks/display_projection.h>
#include <gks/display_redraw.h>
#endif
#include <gks/polyline.h>

#include <gks/cgm.h>
#include <gks/cgm_input.h>
#include <gks/drawing_input.h>
#include <gks/outline_font.h>
#include <gks/outline_fonts.h>
#ifdef GKS_HAVE_X11
#include <gks/x11_workstation.h>
#endif
#ifdef GKS_HAVE_WIN32
#include <gks/win32_workstation.h>
#include <gks/wmf.h>
#endif

#ifdef GKS_HAVE_DIRECT2D
#include <gks/direct2d_workstation.h>
#endif

#include <gks/gks.h>
#include <gks/gkserror.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <locale>
#include <map>
#include <new>
#include <numeric>
#include <optional>
#include <set>
#include <variant>
#include <charconv>
#include <string>
#include <utility>
#include <type_traits>
#include <thread>

template <typename T, size_t N>
Gint numOf(T (&ary)[N])
{
    return static_cast<Gint>(N);
}
static Gfile *g_errFile = stderr;
static bool g_inErrorHandler = false;

static Gint reportError(Gint error, GFunction function, Gfile *file)
{
    if (error == GERROR_NONE)
    {
        return error;
    }
    if (!g_inErrorHandler)
    {
        struct ErrorState
        {
            ErrorState() { g_inErrorHandler = true; }
            ~ErrorState() { g_inErrorHandler = false; }
        } state;
        gerrorhand(error, function, file);
    }
    return error;
}
static Gopst g_opState = GGKCL;

enum
{
    MAX_WORKSTATIONS = 8,
    MAX_NUM_TRANSFORMS = 10
};

struct GGKSDescription
{
    Glevel level;
    Gwsmax wsmax;
    Gint numTrans;
};

static GGKSDescription g_gksDescription =
{
    GLMA,
    { MAX_WORKSTATIONS, MAX_WORKSTATIONS, MAX_WORKSTATIONS },
    MAX_NUM_TRANSFORMS
};

struct GGKSState
{
    Gint numOpenWs;
    Gint openWs[MAX_WORKSTATIONS];
    Gint numActiveWs;
    Gint activeWs[MAX_WORKSTATIONS];
    Gint currentTransform;
    Gint numTransforms;
    std::array<Gtran, MAX_NUM_TRANSFORMS> transforms;
    Gclip clipping;
    // polyline
    Gint currentLineType;
    Gfloat currentLineWidthScale;
    Gint currentLineColorIndex;
    Gint currentLineIndex;
    // polymarker
    Gint currentMarkerType;
    Gfloat currentMarkerSize;
    Gint currentMarkerColorIndex;
    Gint currentMarkerIndex;
    // text
    Gfloat currentCharHeight;
    Gpoint currentCharBase;
    Gpoint currentCharUp;
    Gint currentTextColorIndex;
    Gint currentTextIndex;
    Gtxalign currentTextAlign;
    Gtxpath currentTextPath;
    Gtxfp currentTextFontPrec;
    Gfloat currentCharExpandFactor;
    Gfloat currentCharSpacing;
    Gfloat currentCharWidth;
    // fill area
    Gflinter currentFillStyle;
    Gint currentFillStyleIndex;
    Gint currentFillColorIndex;
    Gint currentFillIndex;
    Gpoint currentPatternSize;
    Gpoint currentPatternRef;
    // attribute source flags
    Gasfs asfs;
    // segments
    gks::InputQueue inputQueue;
    std::optional<gks::InputReport> currentEvent;
    Gint pickIdentifier = 0;
    std::array<Gint, MAX_NUM_TRANSFORMS + 1> inputPriority = [] {
        std::array<Gint, MAX_NUM_TRANSFORMS + 1> numbers{};
        std::iota(numbers.begin(), numbers.end(), 0);
        return numbers;
    }();
};

static constexpr Gtran identityNormalization{
    {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}
};

static constexpr Gint defaultMarkerType = GMK_STAR;
static constexpr Gfloat defaultMarkerSize = 1.0f;
static constexpr Gint defaultMarkerColor = 1;

static GGKSState g_initialGksState =
{
    0,
    {},
    0,
    {},
    0,
    0,
    [] {
        std::array<Gtran, MAX_NUM_TRANSFORMS> transforms;
        transforms.fill(identityNormalization);
        return transforms;
    }(),
    GCLIP,
    // polyline
    GLN_SOLID,
    1.0f,
    1,
    1,
    // polymarker
    defaultMarkerType,
    defaultMarkerSize,
    defaultMarkerColor,
    1,
    // text
    0.01f,
    { 1.0f, 0.0f },
    { 0.0f, 1.0f },
    1,
    1,
    { GAH_NORMAL, GAV_NORMAL },
    GTP_RIGHT,
    { 1, GP_STRING },
    1.0f,
    0.0f,
    0.01f,
    // fill area
    GHOLLOW,
    1,
    1,
    1,
    {1.0f, 1.0f},
    {0.0f, 0.0f},
    // aspect source flags
    {
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL,
        GINDIVIDUAL
    }
};

static GGKSState g_gksState;

struct GWSDesc
{
    // type
    // category

    // device coordinate units
    Gdspsize displaySpaceSize;

    // raster or vector display
    // dynamic modifications accepted for
    //-line rep
    //-marker rep
    //-text rep
    //-fill area rep
    //-pattern rep
    //-color rep
    //-workstation transformation
    // default deferral mode
    // default implicit regeneration mode

    // num line bundles
    // num marker bundles
    // num text bundles
    // num fill area bundles
    // num pattern bundles
    // num color bundles
    Gwstables tableSizes;

    // num available line types
    // list of available line types
    // num available line widths
    // nominal line width
    // minimum line width
    // maximum line width
    // num predefined line bundles
    Glnfac lineFacilities;

    // line bundles
    //  - line type
    //  - line width scale factor
    //  - line color index

    // num available marker types
    // list of available marker types
    // num available marker sizes
    // nominal marker size
    // minimum marker size
    // maximum marker size
    // num predefined marker bundles
    Gmkfac markerFacilities;

    // marker bundles
    //  - marker type
    //  - marker size scale factor
    //  - marker color index

    // num text font/prec pairs
    // list of text font/prec pairs
    // num available character expansion factors
    // minimum character expansion factor
    // maximum character expansion factor
    // num available character heights
    // minimum character height
    // maximum character height
    // num predefined text bundles
    Gtxfac textFacilities;

    // text bundles
    //  - text font/prec
    //  - character expansion factor
    //  - character spacing
    //  - text color index

    // num available fill area interior styles
    // list of available fill area interior styles
    // num available hatch styles
    // list of available hatch styles
    // num predefined fill area bundles
    Gint numAvailFillAreaIntStyles;
    const Gflinter *availFillAreaIntStyles;
    Gintlist availFillAreaHatchStyles;
    Gint numFillAreaBundles;

    // fill area bundle
    //  - fill area interior style
    //  - fill area style index
    //  - fill area color index
    // num predefined pattern representations
    // pattern representation
    //  - pattern array dimensions
    //  - pattern array
    // num available colors

    // color available
    // num predefined color represetnations
    // color representations
    Gcofac colorFacilities;

    //  - red
    //  - green
    //  - blue
    // num available gdp
    // gdp description:
    //  - gdp id
    //  - number of sets of attributes used
    //  - list of sets of attributes used
    // max num line bundle table entries
    // max num marker bundle table entries
    // max num text bundle table entries
    // max num fill area table entries
    // max num pattern indices
    // max num color indices
    // num of segment priorities supported
    // dynamic modification accepted for:
    //  - segment transformation
    //  - visibility (visible -> invisible)
    //  - visibility (invisible -> visible)
    //  - highlighting
    //  - segment priority
    //  - adding primitives to open segment overlapping segment w/higher priority
    //  - delete segment
    // LOCATOR
    // STROKE
    // VALUATOR
    // CHOICE
    // PICK
    // STRING
};

static Gint g_standardLineTypes[] = {GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT};
static Gint g_hpLineTypes[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
    GLN_HP239X_PRESET_2, GLN_HP239X_PRESET_3, GLN_HP239X_PRESET_6, GLN_HP239X_PRESET_7};
static Gint g_availMarkerTypes[] = {GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS};

static constexpr Gint maxBundleIndex = 20;
static constexpr Gint maxPatternIndex = 256;

template<typename Bundle>
using BundleTable = std::array<std::optional<Bundle>, maxBundleIndex + 1>;

static constexpr Glnbundl g_lineBundles[] = {
    {GLN_SOLID, 1, 1}, {GLN_DASHED, 1, 1}, {GLN_DOTTED, 1, 1},
    {GLN_DASHDOT, 1, 1}, {GLN_SOLID, 5, 1}
};
static constexpr Gmkbundl g_markerBundles[] = {
    {GMK_STAR, 1, 1}, {GMK_DOT, 1, 1}, {GMK_PLUS, 1, 1},
    {GMK_CIRCLE, 1, 1}, {GMK_DIAGONAL_CROSS, 1, 1}
};
static constexpr Gtxbundl g_textBundles[] = {
    {{1, GP_STROKE}, 1, 0.15f, 1}, {{2, GP_STROKE}, 1, 0.15f, 1},
    {{3, GP_STROKE}, 1, 0.20f, 1}, {{4, GP_STROKE}, 1, 0.15f, 1},
    {{5, GP_STROKE}, 1, 0.10f, 1}, {{6, GP_STROKE}, 1, 0.10f, 1}
};
static constexpr Gflbundl g_fillBundles[] = {
    {GHOLLOW, 1, 1}, {GSOLID, 1, 1}, {GPATTERN, 1, 1},
    {GHATCH, -1, 1}, {GHATCH, -10, 1}
};
static constexpr Gcobundl g_defaultMonochromeColors[] = {{0, 0, 0}, {1, 1, 1}};

struct WorkstationType
{
    Gwstype id;
    GWSDesc description;
    gks::WorkstationFactory open;
    Glimit defaultViewport;
    const Gcobundl *defaultColors;
    Gcobundl (*realizeColor)(const Gcobundl &color) = nullptr;
    Gwscat category = GOUTPUT;
    Gdefer defaultDeferral{GASAP, GSUPPRESSED};
    Gwsclass classification = GRASTER;
    Gint predefinedPatterns = 0;
    void (*predefinedPattern)(Gint index, Gint buffSize, Gptbundl &value) = nullptr;
    Gnumdev inputDevices{};
    bool usesTekPanelPatterns = false;
    bool redrawOnColorChange = false;
    bool presentsColorChanges = false;
    Gint maxChoices = 9;
    std::array<Guint, 6> promptEchoTypes{1, 1, 1, 1, 1, 1};
    Gcobundl (*realizeOpenColor)(const gks::Workstation &backend, Gint index,
        const Gcobundl &color) = nullptr;
    gks::WorkstationFactory openPreserving{};
};

static gks::WorkstationFactory tekColorForModel(Gwstype type)
{
    return [type](const Gconn *connection) { return gks::openTekColorForModel(connection, type); };
}

static WorkstationType withPreservingOpen(WorkstationType type, gks::WorkstationFactory open)
{
    type.openPreserving = std::move(open);
    return type;
}

static WorkstationType withPreservingOpen(WorkstationType type,
    std::unique_ptr<gks::Workstation> (*open)(const Gconn *connection, Gwstype profile))
{
    const Gwstype profile = type.id;
    return withPreservingOpen(std::move(type),
        [open, profile](const Gconn *connection) { return open(connection, profile); });
}

static WorkstationType polylineWorkstation(Gwstype id, Gint width, Gint height,
    gks::WorkstationFactory open, Gcofac colors = {2, GMONOCHROME, 2},
    const Gcobundl *defaultColors = g_defaultMonochromeColors)
{
    WorkstationType type{
        id,
        {
            {GDC_OTHER, {width - 1.0f, height - 1.0f}, {width, height}},
            {maxBundleIndex, maxBundleIndex, maxBundleIndex, maxBundleIndex, 0, colors.colors},
            {{1, g_standardLineTypes}, 1, 1.0f, 1.0f, 1.0f, numOf(g_lineBundles)},
            {{numOf(g_availMarkerTypes), g_availMarkerTypes}, 0,
                2.0f * gks::nominalMarkerRadius, 2.0f, 2.0f * gks::maxMarkerRadius, numOf(g_markerBundles)},
            {},
            0, nullptr, {0, nullptr}, 0,
            colors
        },
        std::move(open),
        {0.0f, width - 1.0f, 0.0f, height - 1.0f},
        defaultColors
    };
    type.category = GOUTIN;
    type.inputDevices = {1, 1, 1, 1, 1, 1};
    return type;
}

bool keepsPolylineBeforeClipping(Gwstype type)
{
    return type == GWSTYPE_WMF || type == GWSTYPE_HP2393A || type == GWSTYPE_HP2397A
        || type == GWSTYPE_HP2623A || type == GWSTYPE_HP2627A;
}

void describeFill(WorkstationType &type, const gks::FillFacilities &fill)
{
    type.description.numAvailFillAreaIntStyles = fill.interiors;
    type.description.availFillAreaIntStyles = fill.styles;
    type.description.availFillAreaHatchStyles = fill.hatches;
    type.description.numFillAreaBundles = numOf(g_fillBundles);
    if (std::find(fill.styles, fill.styles + fill.interiors, GPATTERN) != fill.styles + fill.interiors)
    {
        type.description.tableSizes.pat = maxPatternIndex;
    }
}

#ifdef GKS_HAVE_X11
WorkstationType x11WorkstationType(bool numbered)
{
    WorkstationType type = polylineWorkstation(numbered ? GWSTYPE_X11_DIALS : GWSTYPE_X11,
        gks::x11Width, gks::x11Height, numbered ? gks::openX11Dials : gks::openX11);
    if (numbered)
    {
        type.inputDevices.valuator = gks::dialCount;
    }
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = gks::x11MaxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(gks::x11MaxLineWidth);
    type.description.textFacilities = gks::x11TextFacilities();
    describeFill(type, gks::x11FillFacilities());
    type.predefinedPatterns = gks::x11PredefinedPatterns();
    type.predefinedPattern = gks::x11PredefinedPattern;
    type.promptEchoTypes[0] = 0x3fu;
    type.promptEchoTypes[1] = 0x0fu;
    type.promptEchoTypes[2] = 0x07u;
    type.promptEchoTypes[3] = 0x1fu;
    type.promptEchoTypes[4] = 0x07u;
    return type;
}
#endif

#ifdef GKS_HAVE_WIN32
WorkstationType win32WorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_WIN32, gks::win32Width,
        gks::win32Height, gks::openWin32);
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = gks::win32MaxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(gks::win32MaxLineWidth);
    type.description.textFacilities = gks::win32TextFacilities();
    describeFill(type, gks::win32FillFacilities());
    type.predefinedPatterns = gks::win32PredefinedPatterns();
    type.predefinedPattern = gks::win32PredefinedPattern;
    type.promptEchoTypes[0] = 0x3fu;
    type.promptEchoTypes[1] = 0x0fu;
    type.promptEchoTypes[2] = 0x07u;
    type.promptEchoTypes[3] = 0x1fu;
    type.promptEchoTypes[4] = 0x07u;
    return type;
}
#endif

#ifdef GKS_HAVE_DIRECT2D
WorkstationType direct2dWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_DIRECT2D, gks::direct2dWidth,
        gks::direct2dHeight, gks::openDirect2d,
        {gks::direct2dColorCount, GCOLOR,
            static_cast<Gint>(gks::direct2dColors.size())}, gks::direct2dColors.data());
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11};
    describeFill(type, {4, interiors, {11, hatches}, 5});
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::postScriptPredefinedPattern;
    type.description.textFacilities = gks::terminalTextFacilities();
    type.description.lineFacilities.widths = gks::direct2dMaxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(gks::direct2dMaxLineWidth);
    type.promptEchoTypes[0] = 0x3fu;
    type.promptEchoTypes[1] = 0x0fu;
    type.promptEchoTypes[2] = 0x07u;
    type.promptEchoTypes[3] = 0x1fu;
    type.promptEchoTypes[4] = 0x07u;
    return type;
}
#endif

#ifdef GKS_OPENGL
WorkstationType openGlWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_OPENGL, gks::openGlWidth,
        gks::openGlHeight, gks::openGl,
        {gks::openGlColorCount, GCOLOR, static_cast<Gint>(gks::openGlColors.size())}, gks::openGlColors.data());
    type.description.lineFacilities.types = {4, g_standardLineTypes};
    type.description.lineFacilities.widths = 1024;
    type.description.lineFacilities.max_width = 1024;
    type.realizeColor = [](const Gcobundl &color) {
        return Gcobundl{std::round(color.red * 255) / 255, std::round(color.green * 255) / 255,
            std::round(color.blue * 255) / 255};
    };
    type.redrawOnColorChange = true;
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    const gks::FillFacilities vectorFill = gks::tek4014FillFacilities();
    describeFill(type, {numOf(interiors), interiors, vectorFill.hatches, 5});
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::postScriptPredefinedPattern;
    type.description.textFacilities = gks::terminalTextFacilities();
    type.category = GOUTIN;
    type.inputDevices = {1, 1, 1, 1, 1, 1};
    type.promptEchoTypes[0] = 0x3fu;
    type.promptEchoTypes[1] = 0x0fu;
    type.promptEchoTypes[2] = 0x07u;
    type.promptEchoTypes[3] = 0x1fu;
    type.promptEchoTypes[4] = 0x07u;
    return type;
}
#endif

WorkstationType tek402xWorkstationType(Gwstype id, Gint height, gks::WorkstationFactory open)
{
    WorkstationType type = polylineWorkstation(id, gks::tek402xWidth,
        height, std::move(open));
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    type.description.lineFacilities.types = {numOf(styles), styles};
    type.description.lineFacilities.widths = 32;
    type.description.lineFacilities.max_width = 32.0f;
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    type.description.textFacilities = gks::terminalTextFacilities();
    if (id == GWSTYPE_TEK4027)
    {
        constexpr Gint colors = static_cast<Gint>(gks::tek4027Colors.size());
        type.description.colorFacilities = {colors, GCOLOR, colors};
        type.description.tableSizes.color = colors;
        type.defaultColors = gks::tek4027Colors.data();
        type.presentsColorChanges = true;
    }
    const gks::FillFacilities vectorFill = gks::tek4014FillFacilities();
    describeFill(type, {numOf(interiors), interiors, vectorFill.hatches, 5});
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::postScriptPredefinedPattern;
    type.inputDevices = id == GWSTYPE_TEK4027 ? Gnumdev{1, 1, 1, 1, 1, 1}
        : Gnumdev{0, 0, 1, 1, 0, 1};
    return type;
}

WorkstationType tekStorageWorkstationType(Gwstype id, Gint width, Gint height,
    gks::WorkstationFactory open)
{
    WorkstationType type = polylineWorkstation(id, width, height, std::move(open));
    static Gint lineTypes[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    const Gint lineTypeCount = id == GWSTYPE_TEK4014_ENHANCED ? numOf(lineTypes)
        : numOf(lineTypes) - 1;
    type.description.lineFacilities.types = {lineTypeCount, lineTypes};
    type.description.textFacilities = gks::terminalTextFacilities();
    if (id == GWSTYPE_TEK4014 || id == GWSTYPE_TEK4014_ENHANCED)
    {
        type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    }
    if (id != GWSTYPE_WHIZZARD1645_TEK4014 && id != GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED)
    {
        type.classification = GVECTOR;
    }
    describeFill(type, gks::tek4014FillFacilities());
    return type;
}

WorkstationType tek4110StorageWorkstationType(Gwstype id, Gint width, Gint height)
{
    WorkstationType type = tekStorageWorkstationType(id, width, height,
        [id](const Gconn *connection) { return gks::openTekColorForModel(connection, id); });
    type.description.lineFacilities.widths = 2;
    type.description.lineFacilities.max_width = 2.0f;
    if (gks::tekSupportsNativeRubberBand(id))
    {
        type.promptEchoTypes[0] |= 1u << 3;
    }
    return type;
}

gks::FillFacilities tekColorFillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    return {4, interiors, {12, hatches}, 5};
}

template <std::size_t Count>
WorkstationType tekColorWorkstationType(Gwstype id, Gint width, Gint height,
    gks::WorkstationFactory open, const std::array<Gcobundl, Count> &palette,
    Gcobundl (*realizeColor)(const Gcobundl &color), Gint maxLineWidth = 1,
    Gint predefined = static_cast<Gint>(Count))
{
    constexpr Gint colorCount = static_cast<Gint>(Count);
    WorkstationType type = polylineWorkstation(id, width, height,
        std::move(open), {colorCount, GCOLOR, predefined}, palette.data());
    type.description.lineFacilities.types = gks::tekColorLineTypes(id);
    type.description.markerFacilities.types = gks::tekColorMarkerTypes(id);
    type.description.textFacilities = gks::tekColorTextFacilities(id);
    type.realizeColor = realizeColor;
    type.description.lineFacilities.widths = maxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(maxLineWidth);
    if (gks::tekSupportsNativeRubberBand(id))
    {
        type.promptEchoTypes[0] |= 1u << 3;
    }
    describeFill(type, tekColorFillFacilities());
    type.usesTekPanelPatterns = true;
    return type;
}

WorkstationType tek4111WorkstationType()
{
    return tekColorWorkstationType(GWSTYPE_TEK4111, gks::tek4111Width,
        gks::tek4111Height, [](const Gconn *connection) {
            return gks::openTekColorForModel(connection, GWSTYPE_TEK4111);
        },
        gks::tek4107Colors, gks::realizeTek4111Color);
}

template<std::size_t Count>
WorkstationType tek4113WorkstationType(Gwstype id, const std::array<Gcobundl, Count> &palette)
{
    return tekColorWorkstationType(id, gks::tek4113Width, gks::tek4113Height,
        [id](const Gconn *connection) { return gks::openTekColorForModel(connection, id); },
        palette, gks::realizeTek4113Color);
}

template<std::size_t Count>
WorkstationType tek4115WorkstationType(Gwstype id, const std::array<Gcobundl, Count> &palette)
{
    return tekColorWorkstationType(id, gks::tek4115Width, gks::tek4115Height,
        [id](const Gconn *connection) { return gks::openTekColorForModel(connection, id); },
        palette, gks::realizeTek4115Color);
}

WorkstationType tek4112WorkstationType()
{
    constexpr Gint colors = static_cast<Gint>(gks::tek4112Colors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_TEK4112, gks::tek4112Width,
        gks::tek4112Height, [](const Gconn *connection) {
            return gks::openTekColorForModel(connection, GWSTYPE_TEK4112);
        }, {colors, GMONOCHROME, colors}, gks::tek4112Colors.data());
    type.realizeColor = gks::realizeTek4112Color;
    if (gks::tekSupportsNativeRubberBand(type.id))
    {
        type.promptEchoTypes[0] |= 1u << 3;
    }
    type.description.textFacilities = gks::terminalTextFacilities();
    describeFill(type, tekColorFillFacilities());
    type.usesTekPanelPatterns = true;
    type.description.lineFacilities.types = gks::tekColorLineTypes(type.id);
    type.description.markerFacilities.types = gks::tekColorMarkerTypes(type.id);
    return type;
}

template<Gint font>
Gtxfac hpTextFacilities()
{
    Gtxfac facilities = gks::terminalTextFacilities();
    static std::vector<Gtxfp> fonts = [] {
        const Gtxfac standard = gks::terminalTextFacilities();
        std::vector<Gtxfp> result(standard.fp_list, standard.fp_list + standard.fps);
        result.push_back({font, GP_STRING});
        return result;
    }();
    facilities.fp_list = fonts.data();
    facilities.fps = static_cast<Gint>(fonts.size());
    return facilities;
}

gks::FillFacilities hp239xFillFacilities()
{
    gks::FillFacilities facilities = tekColorFillFacilities();
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11,
        1, 2, 3, 4, 5, 6, 7, 8};
    facilities.hatches = {numOf(hatches), hatches};
    return facilities;
}

WorkstationType hp2393aWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_HP2393A, gks::hp2393aWidth,
        gks::hp2393aHeight, gks::openHp2393a);
    type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    type.description.lineFacilities.types = {numOf(g_hpLineTypes), g_hpLineTypes};
    type.description.textFacilities = hpTextFacilities<GTXF_HP239X_SLANTED>();
    describeFill(type, hp239xFillFacilities());
    type.predefinedPatterns = 9;
    type.predefinedPattern = gks::hp2393aPredefinedPattern;
    return type;
}

WorkstationType hp2397aWorkstationType()
{
    constexpr Gint colors = static_cast<Gint>(gks::hp2397aColors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_HP2397A, gks::hp2393aWidth,
        gks::hp2393aHeight, gks::openHp2397a, {colors, GCOLOR, colors},
        gks::hp2397aColors.data());
    type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    type.description.lineFacilities.types = {numOf(g_hpLineTypes), g_hpLineTypes};
    type.description.textFacilities = hpTextFacilities<GTXF_HP239X_SLANTED>();
    describeFill(type, hp239xFillFacilities());
    type.predefinedPatterns = 9;
    type.predefinedPattern = gks::hp2393aPredefinedPattern;
    type.realizeColor = gks::realizeHp2397aColor;
    return type;
}

gks::FillFacilities hp2623aFillFacilities()
{
    gks::FillFacilities facilities = tekColorFillFacilities();
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11,
        1, 2, 3, 4, 5, 6};
    facilities.hatches = {numOf(hatches), hatches};
    return facilities;
}

WorkstationType hp2623aWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_HP2623A, gks::hp2623aWidth,
        gks::hp2623aHeight, gks::openHp2623a);
    type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    type.description.lineFacilities.types = {numOf(g_hpLineTypes), g_hpLineTypes};
    type.description.lineFacilities.widths = gks::hp2623aMaxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(gks::hp2623aMaxLineWidth);
    type.description.textFacilities = hpTextFacilities<GTXF_HP262X_SLANTED>();
    describeFill(type, hp2623aFillFacilities());
    type.predefinedPatterns = 6;
    type.predefinedPattern = gks::hp2623aPredefinedPattern;
    return type;
}

WorkstationType hp2627aWorkstationType()
{
    constexpr Gint colors = static_cast<Gint>(gks::hp2627a::colors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_HP2627A, gks::hp2623aWidth,
        gks::hp2623aHeight, gks::openHp2627a, {colors, GCOLOR, colors}, gks::hp2627a::colors.data());
    type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    type.description.lineFacilities.types = {numOf(g_hpLineTypes), g_hpLineTypes};
    type.description.lineFacilities.widths = gks::hp2623aMaxLineWidth;
    type.description.lineFacilities.max_width = static_cast<Gfloat>(gks::hp2623aMaxLineWidth);
    type.description.textFacilities = hpTextFacilities<GTXF_HP262X_SLANTED>();
    describeFill(type, hp239xFillFacilities());
    type.predefinedPatterns = 9;
    type.predefinedPattern = gks::hp2393aPredefinedPattern;
    type.realizeColor = gks::hp2627a::realizeColor;
    type.redrawOnColorChange = true;
    return type;
}

WorkstationType calcomp81WorkstationType()
{
    constexpr Gipoint size = gks::calcomp81Grid(gks::Calcomp81Media::SheetA4);
    constexpr Gint colors = static_cast<Gint>(gks::calcomp81Colors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_CALCOMP81, size.x, size.y,
        gks::openCalcomp81, {colors, GCOLOR, colors}, gks::calcomp81Colors.data());
    type.realizeColor = gks::realizeCalcomp81Ink;
    describeFill(type, gks::tek4014FillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    static Gint types[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    type.description.lineFacilities.types = {numOf(types), types};
    type.description.lineFacilities.widths = gks::calcomp81MaxWidth;
    type.description.lineFacilities.max_width = gks::calcomp81MaxWidth;
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType calcomp1043gtWorkstationType()
{
    constexpr Gipoint size = gks::calcomp1043gtDefaultSheet.raster();
    constexpr Gint colors = static_cast<Gint>(gks::calcomp1043gtInks.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_CALCOMP1043GT, size.x, size.y,
        gks::openCalcomp1043gt, {colors, GCOLOR, colors}, gks::calcomp1043gtInks.data());
    type.realizeColor = gks::realizeCalcomp1043gtInk;
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    describeFill(type, gks::tek4014FillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = 8;
    type.description.lineFacilities.max_width = 8;
    type.description.displaySpaceSize = {GDC_METERS, gks::calcomp1043gtDefaultSheet.meters(), size};
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType calcompDrumWorkstationType(Gwstype id, gks::CalcompDrumModel model)
{
    static const Gcobundl paperAndInk[]{{1, 1, 1}, {0, 0, 0}};
    const Gipoint size = model.raster();
    WorkstationType type = polylineWorkstation(id, size.x, size.y,
        [model](const Gconn *connection) { return gks::openCalcompDrum(connection, model); },
        {2, GMONOCHROME, 2}, paperAndInk);
    describeFill(type, gks::tek4014FillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = gks::calcompDrumMaximumWidth;
    type.description.lineFacilities.max_width = gks::calcompDrumMaximumWidth;
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    type.description.displaySpaceSize = {GDC_METERS, model.meters(), size};
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType hpglWorkstationType()
{
    constexpr Gipoint size = gks::hpglRaster(gks::HpglPaper::A);
    constexpr Gint colors = static_cast<Gint>(gks::hpglColors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_HPGL, size.x, size.y, gks::openHpgl,
        {colors, GCOLOR, colors}, gks::hpglColors.data());
    type.realizeColor = gks::realizeHpglInk;
    describeFill(type, gks::tek4014FillFacilities());
    type.description.textFacilities = gks::hpglTextFacilities();
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = gks::hpglMaxWidth;
    type.description.lineFacilities.max_width = gks::hpglMaxWidth;
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType hpglLocatorWorkstationType()
{
    WorkstationType type = hpglWorkstationType();
    type.id = GWSTYPE_HPGL_LOCATOR;
    type.open = gks::openHpglLocator;
    type.category = GOUTIN;
    type.inputDevices.locator = 1;
    return type;
}

WorkstationType ibmPlotterWorkstationType(Gwstype id, Gipoint size, gks::WorkstationFactory open)
{
    WorkstationType type = hpglWorkstationType();
    type.id = id;
    type.open = std::move(open);
    type.description.textFacilities = gks::terminalTextFacilities();
    type.defaultViewport = {0, size.x - 1.0f, 0, size.y - 1.0f};
    type.description.displaySpaceSize = {GDC_METERS,
        {(size.x - 1) * gks::hpglMetersPerStep, (size.y - 1) * gks::hpglMetersPerStep}, size};
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    type.description.lineFacilities.types = {numOf(styles), styles};
    type.category = GOUTIN;
    type.inputDevices.locator = 1;
    return type;
}

WorkstationType ibm7371WorkstationType()
{
    constexpr Gipoint size = gks::ibm7371Raster(gks::HpglPaper::A);
    WorkstationType type = ibmPlotterWorkstationType(GWSTYPE_IBM7371, size, gks::openIbm7371);
    constexpr Gint colors = static_cast<Gint>(gks::ibm7371Inks.size());
    type.description.colorFacilities = {colors, GCOLOR, colors};
    type.description.tableSizes.color = colors;
    type.defaultColors = gks::ibm7371Inks.data();
    type.realizeColor = gks::realizeIbm7371Ink;
    return type;
}

WorkstationType ibm7372WorkstationType()
{
    constexpr Gipoint size = gks::hpglRaster(gks::HpglPaper::A);
    WorkstationType type = ibmPlotterWorkstationType(GWSTYPE_IBM7372, size, gks::openIbm7372);
    describeFill(type, tekColorFillFacilities());
    return type;
}

WorkstationType tek4661WorkstationType()
{
    constexpr Gipoint size = gks::tek4661Raster;
    WorkstationType type = polylineWorkstation(GWSTYPE_TEK4661, size.x, size.y, gks::openTek4661,
        {2, GMONOCHROME, 2}, gks::tek4661Inks);
    describeFill(type, tekColorFillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    Glnfac &lines = type.description.lineFacilities;
    lines.types = {numOf(styles), styles};
    lines.widths = gks::tek4661MaxLineWidth;
    lines.max_width = gks::tek4661MaxLineWidth;
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    type.description.displaySpaceSize = {GDC_METERS,
        {(size.x - 1) * gks::tek4661MetersPerStep, (size.y - 1) * gks::tek4661MetersPerStep}, size};
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType tek4662WorkstationType()
{
    constexpr Gipoint size = gks::tek4662Raster;
    WorkstationType type = polylineWorkstation(GWSTYPE_TEK4662, size.x, size.y, gks::openTek4662,
        {9, GCOLOR, 9}, gks::tek4662TurretInks.data());
    describeFill(type, tekColorFillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    Glnfac &lines = type.description.lineFacilities;
    lines.types = {numOf(styles), styles};
    lines.widths = gks::tek4662MaxLineWidth;
    lines.max_width = gks::tek4662MaxLineWidth;
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    type.description.displaySpaceSize = {GDC_METERS, gks::tek4662PageMeters, size};
    type.category = GOUTIN;
    type.classification = GVECTOR;
    type.inputDevices.locator = 1;
    return type;
}

WorkstationType postScriptWorkstationType(Gwstype id = GWSTYPE_POSTSCRIPT,
    gks::WorkstationFactory open = gks::openPostScript)
{
    const Gipoint page = id == GWSTYPE_EPS ? gks::epsRaster(false) : gks::postScriptRaster(false);
    WorkstationType type = polylineWorkstation(id, page.x, page.y, std::move(open),
        {gks::postScriptColorCount, GCOLOR, static_cast<Gint>(gks::postScriptColors.size())},
        gks::postScriptColors.data());
    static Gint lineTypes[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    Glnfac &lines = type.description.lineFacilities;
    lines.types = {numOf(lineTypes), lineTypes};
    lines.widths = 64;
    lines.max_width = 64;
    type.description.textFacilities = gks::terminalTextFacilities();
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    describeFill(type, {numOf(interiors), interiors, {numOf(hatches), hatches}, 1});
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::postScriptPredefinedPattern;
    if (id == GWSTYPE_EPS || id == GWSTYPE_PDF || id == GWSTYPE_SVG || id == GWSTYPE_WMF)
    {
        type.realizeColor = [](const Gcobundl &color) { return color; };
        type.redrawOnColorChange = true;
    }
    type.description.displaySpaceSize = {GDC_METERS,
        {(page.x - 1) * gks::metersPerPostScriptPoint,
            (page.y - 1) * gks::metersPerPostScriptPoint}, page};
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    return type;
}

WorkstationType svgWorkstationType()
{
    WorkstationType type = postScriptWorkstationType(GWSTYPE_SVG, gks::openSvg);
    type.defaultViewport = {0, gks::svgCanvasSize, 0, gks::svgCanvasSize};
    type.description.displaySpaceSize = {GDC_OTHER,
        {gks::svgCanvasSize, gks::svgCanvasSize}, gks::svgRaster};
    return type;
}

#ifdef GKS_HAVE_SVG_PNG
WorkstationType pngWorkstationType()
{
    const Gipoint size = gks::pngDefaultRaster;
    const Gpoint extent{size.x - 1.0f, size.y - 1.0f};
    WorkstationType type = postScriptWorkstationType(GWSTYPE_PNG, gks::openPng);
    type.defaultViewport = {0, extent.x, 0, extent.y};
    type.description.displaySpaceSize = {GDC_OTHER, extent, size};
    type.classification = GRASTER;
    return type;
}
#endif

WorkstationType mx80WorkstationType()
{
    const Gipoint drawing = gks::mx80DrawingRaster;
    WorkstationType type = postScriptWorkstationType(GWSTYPE_MX80, gks::openMx80);
    type.defaultViewport = {0, drawing.x - 1.0f, 0, drawing.y - 1.0f};
    type.description.displaySpaceSize = {GDC_METERS, gks::mx80PageMeters,
        gks::mx80Profile(gks::Mx80Density::Normal).dots};
    type.description.colorFacilities.coavail = GMONOCHROME;
    type.classification = GRASTER;
    return type;
}

WorkstationType la34WorkstationType()
{
    const Gipoint drawing = gks::la34DrawingRaster;
    WorkstationType type = postScriptWorkstationType(GWSTYPE_LA34, gks::openLa34);
    type.defaultViewport = {0, drawing.x - 1.0f, 0, drawing.y - 1.0f};
    type.description.displaySpaceSize = {GDC_METERS, gks::la34PageMeters, gks::la34Dots};
    type.description.colorFacilities.coavail = GMONOCHROME;
    type.classification = GRASTER;
    return type;
}

#ifdef GKS_HAVE_WIN32
WorkstationType wmfWorkstationType()
{
    WorkstationType type = postScriptWorkstationType(GWSTYPE_WMF, gks::openWmf);
    type.description.textFacilities = gks::win32TextFacilities();
    constexpr Gfloat extent = gks::wmfExtent;
    type.defaultViewport = {0, extent, 0, extent};
    type.description.displaySpaceSize = {GDC_METERS,
        {extent * gks::wmfMetersPerUnit, extent * gks::wmfMetersPerUnit}, gks::wmfRaster};
    return type;
}
#endif

WorkstationType hpVectorWorkstationType(Gwstype id, Gipoint size, gks::WorkstationFactory open)
{
    WorkstationType type = polylineWorkstation(id, size.x, size.y, std::move(open));
    type.category = GOUTPUT;
    type.classification = GVECTOR;
    type.inputDevices = {};
    Glnfac &lines = type.description.lineFacilities;
    lines.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    lines.widths = gks::hp1350aMaxLineWidth;
    lines.max_width = gks::hp1350aMaxLineWidth;
    static Gint markers[]{GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS,
        GMK_HP135X_HORIZONTAL_TICK, GMK_HP135X_VERTICAL_TICK,
        GMK_HP135X_RECTANGLE, GMK_HP135X_DIAMOND, GMK_HP135X_LEFT_POINTER};
    const Gint markerCount = id == GWSTYPE_HP1351A ? numOf(markers) : numOf(markers) - 1;
    type.description.markerFacilities.types = {markerCount, markers};
    type.realizeColor = gks::realizeHp1350aColor;
    type.realizeOpenColor = gks::realizeHp135xOpenColor;
    type.redrawOnColorChange = true;
    type.description.textFacilities = id == GWSTYPE_HP1351A
        ? gks::hp1351aTextFacilities() : gks::terminalTextFacilities();
    describeFill(type, tekColorFillFacilities());
    return type;
}

WorkstationType tek4663WorkstationType()
{
    constexpr Gipoint size = gks::tek4663Raster;
    WorkstationType type = polylineWorkstation(GWSTYPE_TEK4663, size.x, size.y, gks::openTek4663,
        {3, GCOLOR, 3}, gks::tek4663Inks.data());
    type.description.displaySpaceSize = {GDC_METERS, gks::tek4663PageMeters, size};
    type.defaultDeferral = {GASTI, GSUPPRESSED};
    describeFill(type, tekColorFillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    Glnfac &lines = type.description.lineFacilities;
    lines.types = {numOf(styles), styles};
    lines.widths = 8;
    lines.max_width = 8;
    type.classification = GVECTOR;
    type.inputDevices = {};
    type.inputDevices.locator = 1;
    type.inputDevices.stroke = 1;
    return type;
}

WorkstationType wy370WorkstationType()
{
    constexpr Gipoint raster = gks::wy370Profile(false).raster;
    constexpr Gint colors = static_cast<Gint>(gks::wyse::colors.size());
    WorkstationType type = polylineWorkstation(GWSTYPE_WY370, raster.x, raster.y,
        gks::openWy370, {colors, GCOLOR, colors}, gks::wyse::colors.data());
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.textFacilities = gks::terminalTextFacilities();
    describeFill(type, gks::tek4014FillFacilities());
    static Gint styles[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    type.description.lineFacilities.types = {numOf(styles), styles};
    type.realizeColor = gks::wyse::realizeColor;
    type.redrawOnColorChange = true;
    type.description.lineFacilities.widths = gks::wy370MaxLineWidth;
    type.description.lineFacilities.max_width = gks::wy370MaxLineWidth;
    return type;
}

WorkstationType aedWorkstationType(Gwstype id, Gipoint raster, gks::WorkstationFactory open)
{
    const Gint colors = id == GWSTYPE_AED512_SUPEROAM ? 4 : 256;
    WorkstationType type = polylineWorkstation(id, raster.x, raster.y, std::move(open),
        {colors, GCOLOR, colors}, gks::aedPalette.data());
    type.realizeColor = gks::realizeAedColor;
    type.presentsColorChanges = id == GWSTYPE_AED767 || id == GWSTYPE_AED1024;
    type.description.textFacilities = gks::terminalTextFacilities();
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.lineFacilities.widths = gks::aed512MaxLineWidth;
    type.description.lineFacilities.max_width = gks::aed512MaxLineWidth;
    type.promptEchoTypes[0] |= 1u << (3 - 1);
    describeFill(type, tekColorFillFacilities());
    return type;
}

WorkstationType hp2648aWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_HP2648A, gks::hp2648aWidth,
        gks::hp2648aHeight, gks::openHp2648a);
    type.promptEchoTypes[0] |= (1u << 3) | (1u << 4);
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN};
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::hp2393aPredefinedPattern;
    type.description.lineFacilities.types = {numOf(g_hpLineTypes), g_hpLineTypes};
    type.description.textFacilities = hpTextFacilities<GTXF_HP262X_SLANTED>();
    describeFill(type, {numOf(interiors), interiors, {0, nullptr}, 1});
    return type;
}

WorkstationType metafileWorkstationType(Gwstype wsType, Gwscat category, gks::WorkstationFactory open)
{
    WorkstationType type = polylineWorkstation(wsType, 1024, 1024, std::move(open),
        {gks::tek4205ColorCount, GCOLOR, gks::tek4205ColorCount}, gks::tek4205Colors.data());
    type.realizeColor = [](const Gcobundl &color) { return color; };
    type.category = category;
    type.inputDevices = {};
    type.classification = GOTHER;
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    type.description.textFacilities = gks::terminalTextFacilities();
    describeFill(type, tekColorFillFacilities());
    return type;
}

WorkstationType cgmWorkstationType(Gwstype id, gks::WorkstationFactory open)
{
    WorkstationType type = metafileWorkstationType(id, GMO, std::move(open));
    constexpr Gint extent = gks::cgmExtent;
    type.defaultViewport = {0, extent, 0, extent};
    type.description.displaySpaceSize = {GDC_OTHER, {extent, extent}, {extent + 1, extent + 1}};
    type.description.colorFacilities = {gks::cgmColorCount, GCOLOR,
        static_cast<Gint>(gks::postScriptColors.size())};
    type.description.tableSizes.color = gks::cgmColorCount;
    type.defaultColors = gks::postScriptColors.data();
    type.realizeColor = gks::realizeCgmColor;
    type.redrawOnColorChange = true;
    static Gint lineTypes[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT, GLN_LONG_DASHED};
    type.description.lineFacilities.types = {numOf(lineTypes), lineTypes};
    type.description.lineFacilities.max_width = 64;
    type.description.lineFacilities.widths = 64;
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GPATTERN, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    describeFill(type, {numOf(interiors), interiors, {numOf(hatches), hatches}, 1});
    type.predefinedPatterns = 1;
    type.predefinedPattern = gks::postScriptPredefinedPattern;
    type.classification = GVECTOR;
    return type;
}

WorkstationType wissWorkstationType()
{
    WorkstationType type = polylineWorkstation(GWSTYPE_WISS, 2, 2,
        []([[maybe_unused]] const Gconn *connection) {
            return std::make_unique<gks::Workstation>();
        });
    type.category = GWISS;
    type.inputDevices = {};
    type.classification = GOTHER;
    static constexpr Gflinter styles[]{GHOLLOW};
    describeFill(type, {1, styles, {0, nullptr}, 1});
    return type;
}

WorkstationType regisWorkstationType(Gwstype id, Gint width, Gint height,
    gks::WorkstationFactory open, Gcobundl (*realizeColor)(const Gcobundl &color),
    const Gcobundl *colorDefaults = nullptr, Gint colorCount = 4, bool redrawOnColorChange = false)
{
    static constexpr Gcobundl colors[]{{0, 0, 0}, {1, 1, 1},
        {1.0f / 3, 1.0f / 3, 1.0f / 3}, {2.0f / 3, 2.0f / 3, 2.0f / 3}};
    WorkstationType type = polylineWorkstation(id, width, height, std::move(open),
        {colorCount, colorDefaults ? GCOLOR : GMONOCHROME, colorCount}, colorDefaults ? colorDefaults : colors);
    describeFill(type, tekColorFillFacilities());
    type.realizeColor = realizeColor;
    type.redrawOnColorChange = redrawOnColorChange;
    type.promptEchoTypes[0] |= (1u << (4 - 1)) | (1u << (5 - 1));
    if (id == GWSTYPE_VT125 || id == GWSTYPE_VT125_COLOR)
    {
        type.description.textFacilities = gks::vt125TextFacilities();
    }
    else
    {
        type.description.textFacilities = id == GWSTYPE_VT240 || id == GWSTYPE_VT241
            || id == GWSTYPE_VT330 || id == GWSTYPE_VT340 ? gks::extendedRegisTextFacilities() : gks::terminalTextFacilities();
    }
    type.description.lineFacilities.types = {numOf(g_standardLineTypes), g_standardLineTypes};
    return type;
}

WorkstationType whizzardWorkstationType(Gwstype id, gks::WhizzardGeometry geometry,
    gks::WorkstationFactory open)
{
    WorkstationType type = polylineWorkstation(id, geometry.width, geometry.height, std::move(open));
    describeFill(type, tekColorFillFacilities());
    type.description.textFacilities = gks::terminalTextFacilities();
    type.description.lineFacilities.types = gks::whizzardLineTypes();
    type.realizeColor = gks::realizeWhizzardColor;
    type.maxChoices = 16;
    type.redrawOnColorChange = true;
    return type;
}

static const WorkstationType g_workstationTypes[] =
{
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4105, gks::tek4105Width, gks::tek4105Height,
        gks::openTek4105, gks::tek4105Colors, gks::realizeTek4105Color), gks::openTekColorPreserving),
    withPreservingOpen(tekStorageWorkstationType(GWSTYPE_TEK4014, gks::tek4014Width,
        gks::tek4014Height, gks::openTek4014), gks::openTekStoragePreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4205, gks::tek4205Width, gks::tek4205Height,
        gks::openTek4205, gks::tek4205Colors, gks::realizeTek4205Color), gks::openTekColorPreserving),
    withPreservingOpen(tekStorageWorkstationType(GWSTYPE_TEK4014_ENHANCED, gks::tek4014EnhancedWidth,
        gks::tek4014EnhancedHeight, gks::openTek4014Enhanced), gks::openTekStoragePreserving),
    withPreservingOpen(tekStorageWorkstationType(GWSTYPE_TEK4010, gks::tek4010Width,
        gks::tek4010Height, gks::openTek4010), gks::openTekStoragePreserving),
    withPreservingOpen(hp2648aWorkstationType(), gks::openHp2648aPreserving),
    withPreservingOpen(hp2393aWorkstationType(), gks::openHp2393aPreserving),
    withPreservingOpen(hp2397aWorkstationType(), gks::openHp2397aPreserving),
    withPreservingOpen(hp2623aWorkstationType(), gks::openHp2623aPreserving),
    withPreservingOpen(hp2627aWorkstationType(), gks::openHp2627aPreserving),
    withPreservingOpen(aedWorkstationType(GWSTYPE_AED512, {gks::aed512Width, gks::aed512NtscHeight}, gks::openAed512),
        gks::openAed512Preserving),
    aedWorkstationType(GWSTYPE_AED512_SUPEROAM, {gks::aed512Width, gks::aed512NtscHeight},
        gks::openAed512Superoam),
    withPreservingOpen(aedWorkstationType(GWSTYPE_AED767, gks::aed767StandardRaster, gks::openAed767),
        gks::openAed767Preserving),
    withPreservingOpen(aedWorkstationType(GWSTYPE_AED1024, gks::aed1024StandardRaster, gks::openAed1024),
        gks::openAed1024Preserving),
    withPreservingOpen(wy370WorkstationType(), gks::openWy370Preserving),
    hpglWorkstationType(),
    hpglLocatorWorkstationType(),
    calcomp81WorkstationType(),
    calcomp1043gtWorkstationType(),
    calcompDrumWorkstationType(GWSTYPE_CALCOMP563, gks::calcomp563Standard),
    calcompDrumWorkstationType(GWSTYPE_CALCOMP564, gks::calcomp564Standard),
    calcompDrumWorkstationType(GWSTYPE_CALCOMP565, gks::calcomp565Amsterdam),
    calcompDrumWorkstationType(GWSTYPE_CALCOMP566, gks::calcomp566Standard),
    ibm7371WorkstationType(),
    ibm7372WorkstationType(),
    tek4661WorkstationType(),
    tek4662WorkstationType(),
    tek4663WorkstationType(),
    postScriptWorkstationType(),
    postScriptWorkstationType(GWSTYPE_EPS, gks::openEps),
    postScriptWorkstationType(GWSTYPE_PDF, gks::openPdf),
    svgWorkstationType(),
#ifdef GKS_HAVE_SVG_PNG
    pngWorkstationType(),
#endif
    mx80WorkstationType(),
    la34WorkstationType(),
    hpVectorWorkstationType(GWSTYPE_HP1350A, gks::hp1350aRaster, gks::openHp1350a),
    hpVectorWorkstationType(GWSTYPE_HP1351A, gks::hp1351aRaster, gks::openHp1351a),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4107, gks::tek4107Width, gks::tek4107Height,
        gks::openTek4107, gks::tek4107Colors, gks::realizeTek4205Color), gks::openTekColorPreserving),
    withPreservingOpen(tek4111WorkstationType(), gks::openTekColorPreserving),
    withPreservingOpen(tek4112WorkstationType(), gks::openTekColorPreserving),
    withPreservingOpen(tek4113WorkstationType(GWSTYPE_TEK4113, gks::tek4113Colors),
        gks::openTekColorPreserving),
    withPreservingOpen(tek4113WorkstationType(GWSTYPE_TEK4113_OPTION21, gks::tek4113Option21Colors),
        gks::openTekColorPreserving),
    withPreservingOpen(tek4110StorageWorkstationType(GWSTYPE_TEK4114,
        gks::tek4114Width, gks::tek4114Height), gks::openTekColorPreserving),
    withPreservingOpen(tek4115WorkstationType(GWSTYPE_TEK4115, gks::tek4115Colors),
        gks::openTekColorPreserving),
    withPreservingOpen(tek4115WorkstationType(GWSTYPE_TEK4115_OPTION22, gks::tek4115Option22Colors),
        gks::openTekColorPreserving),
    withPreservingOpen(tek4115WorkstationType(GWSTYPE_TEK4115_OPTION23, gks::tek4115Option23Colors),
        gks::openTekColorPreserving),
    withPreservingOpen(tek4110StorageWorkstationType(GWSTYPE_TEK4116,
        gks::tek4116Width, gks::tek4116Height), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4207, gks::tek4207Width, gks::tek4207Height,
        gks::openTek4207, gks::tek4205Colors, gks::realizeTek4205Color), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4208, gks::tek4207Width, gks::tek4207Height,
        tekColorForModel(GWSTYPE_TEK4208), gks::tek4205Colors, gks::realizeTek4205Color), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4209, gks::tek4207Width, gks::tek4207Height,
        tekColorForModel(GWSTYPE_TEK4209), gks::tek4205Colors, gks::realizeTek4205Color), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4224, gks::tek4224Width, gks::tek4224Height,
        gks::openTek4224, gks::tek4224Colors, gks::realizeTek4205Color, gks::tek4224MaxLineWidth),
        gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4225, gks::tek4225Width, gks::tek4225Height,
        gks::openTek4225, gks::tek4225Colors, gks::realizeTek4205Color, gks::tek4225MaxLineWidth),
        gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4235, gks::tek4225Width, gks::tek4225Height,
        gks::openTek4235, gks::tek4235Colors, gks::realizeTek4205Color,
        gks::tek4225MaxLineWidth), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4235_8PLANE, gks::tek4225Width, gks::tek4225Height,
        tekColorForModel(GWSTYPE_TEK4235_8PLANE), gks::tek4225Colors, gks::realizeTek4205Color,
        gks::tek4225MaxLineWidth), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4236, gks::tek4225Width, gks::tek4225Height,
        tekColorForModel(GWSTYPE_TEK4236), gks::tek4225Colors, gks::realizeTek4205Color,
        gks::tek4225MaxLineWidth), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4237, gks::tek4225Width, gks::tek4225Height,
        gks::openTek4237, gks::tek4237Colors, gks::realizeTek4205Color,
        gks::tek4225MaxLineWidth, gks::tek4237PredefinedColors), gks::openTekColorPreserving),
    withPreservingOpen(tekColorWorkstationType(GWSTYPE_TEK4237_8PLANE, gks::tek4225Width, gks::tek4225Height,
        tekColorForModel(GWSTYPE_TEK4237_8PLANE), gks::tek4225Colors, gks::realizeTek4205Color,
        gks::tek4225MaxLineWidth), gks::openTekColorPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT125, gks::vt125Width, gks::vt125Height,
        gks::openVT125, gks::realizeVT125Color), gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT125_COLOR, gks::vt125Width, gks::vt125Height,
        gks::openVT125ExternalColor, gks::realizeVT125ExternalColor, gks::vt125ExternalColors.data()),
        gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT240, gks::vt240Width, gks::vt240Height,
        gks::openVT240, gks::realizeVT240Color), gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT241, gks::vt240Width, gks::vt240Height,
        gks::openVT241, gks::realizeVT241Color, gks::vt241Colors.data()), gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT330, gks::vt330Width, gks::vt330Height,
        gks::openVT330, gks::realizeVT330Color), gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_VT340, gks::vt330Width, gks::vt330Height,
        gks::openVT340, gks::realizeVT340Color, gks::vt340Colors.data(),
        static_cast<Gint>(gks::vt340Colors.size())), gks::openRegisPreserving),
    withPreservingOpen(regisWorkstationType(GWSTYPE_GIGI, gks::gigiWidth, gks::gigiHeight,
        gks::openGigi, gks::realizeGigiColor, gks::gigiColors.data(),
        static_cast<Gint>(gks::gigiColors.size()), true), gks::openRegisPreserving),
    withPreservingOpen(whizzardWorkstationType(GWSTYPE_WHIZZARD1645, gks::whizzard1024,
        gks::openWhizzard), gks::openWhizzardPreserving),
    withPreservingOpen(whizzardWorkstationType(GWSTYPE_WHIZZARD1645_1280, gks::whizzard1280,
        gks::openWhizzard1280), gks::openWhizzardPreserving),
    withPreservingOpen(tekStorageWorkstationType(GWSTYPE_WHIZZARD1645_TEK4014, gks::tek4014Width,
        gks::tek4014Height, gks::openWhizzardTek4014), gks::openWhizzardTekPreserving),
    withPreservingOpen(tekStorageWorkstationType(GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED,
        gks::tek4014EnhancedWidth, gks::tek4014EnhancedHeight, gks::openWhizzardTek4014Enhanced),
        gks::openWhizzardTekPreserving),
    metafileWorkstationType(GWSTYPE_GKSM_INPUT, GMI, gks::openMetafileInput),
    metafileWorkstationType(GWSTYPE_GKSM_OUTPUT, GMO, gks::openMetafileOutput),
    wissWorkstationType(),
#ifdef GKS_HAVE_X11
    x11WorkstationType(false),
    x11WorkstationType(true),
#endif
#ifdef GKS_HAVE_WIN32
    win32WorkstationType(),
    wmfWorkstationType(),
#endif
#ifdef GKS_HAVE_DIRECT2D
    direct2dWorkstationType(),
#endif
    cgmWorkstationType(GWSTYPE_CGM_BINARY, gks::openCgmBinary),
    cgmWorkstationType(GWSTYPE_CGM_CLEAR_TEXT, gks::openCgmClearText),
    metafileWorkstationType(GWSTYPE_CGM_BINARY_INPUT, GMI, gks::openCgmBinaryInput),
    metafileWorkstationType(GWSTYPE_CGM_CLEAR_TEXT_INPUT, GMI, gks::openCgmClearTextInput),
    metafileWorkstationType(GWSTYPE_DXF_INPUT, GMI, gks::openDxfInput),
    metafileWorkstationType(GWSTYPE_SVG_INPUT, GMI, gks::openSvgInput),
    tek402xWorkstationType(GWSTYPE_TEK4025, gks::tek4025Height, gks::openTek4025),
    tek402xWorkstationType(GWSTYPE_TEK4027, gks::tek4027Height, gks::openTek4027),
#ifdef GKS_OPENGL
    openGlWorkstationType(),
#endif
};

using gks::RetainedPolyline;
using gks::RetainedPolymarker;
using gks::RetainedPrimitive;

struct Segment;

using gks::PrimitiveBinding;

using gks::PrimitiveTransform;

struct PictureEntry
{
    RetainedPrimitive primitive;
    std::shared_ptr<Segment> segment;
    std::optional<PrimitiveBinding> binding;
    std::optional<PrimitiveTransform> placement;
    Gint pickIdentifier = 0;
    gks::FileStrokeStyle fileStroke{};
    std::optional<Ghp135xpresentation> hpPresentation;
    bool discardAfterPresentation = false;
};

struct ChoicePrompts
{
    std::vector<Gint> enabled;
    std::vector<std::string> strings;
    std::vector<const Gchar *> addresses;
    std::size_t maximumLength = 0;
    std::vector<PictureEntry> menu;
    std::vector<Gint> pickIdentifiers;
};

struct ChoiceMeasure
{
    Gint choice = 0;
    std::string text;
};

template<typename Setup, typename Measure>
struct InputDevice
{
    Setup setup;
    Measure initial;
    Glnbundl echoLine{};
    Gflbundl echoFill{};
    Gmkbundl echoMarker{};
    std::shared_ptr<const ChoicePrompts> choicePrompts;
};

struct InitialStroke
{
    Gint transform;
    std::vector<Gpoint> points;
    std::size_t editingIndex = 0;
    std::optional<std::chrono::steady_clock::time_point> previousPointTime;
};

struct ValuatorMeasure
{
    Gfloat value;
    std::string digits;
    std::optional<double> preciseDialValue;
};

struct InputControl
{
    Gimode mode = GREQUEST;
    Gesw echo = GECHO;
};

constexpr Gint Gnumdev::*inputCounts[]{
    &Gnumdev::locator,
    &Gnumdev::stroke,
    &Gnumdev::valuator,
    &Gnumdev::choice,
    &Gnumdev::pick,
    &Gnumdev::string
};

struct ValuatorDevice
{
    std::optional<InputDevice<Gdefval, Gfloat>> setup;
    std::optional<ValuatorMeasure> current;
    InputControl control;
};

struct LogicalInput
{
    std::array<InputControl, std::size(inputCounts)> controls{};
    std::optional<InputDevice<Gdefloc, Gloc>> locator;
    std::optional<Gpoint> currentLocatorPosition;
    std::vector<ValuatorDevice> valuators;
    std::optional<InputDevice<Gdefchoice, Gint>> choice;
    std::optional<ChoiceMeasure> currentChoice;
    std::optional<InputDevice<Gdefpick, Gpick>> pick;
    std::optional<Gpoint> currentPickPosition;
    std::optional<gks::ResidentPick> currentResidentPick;
    std::optional<InputDevice<Gdefstroke, InitialStroke>> stroke;
    std::optional<InitialStroke> currentStroke;
    std::optional<InputDevice<Gdefstring, std::string>> string;
    std::optional<gks::StringMeasure> currentString;
};

class ResidentSegmentIds
{
public:
    bool reserve(Gint name, gks::ResidentSegmentIdRange range)
    {
        if (ids.find(name) != ids.end())
        {
            return true;
        }
        if (!released.empty())
        {
            ids.emplace(name, released.back());
            released.pop_back();
            return true;
        }
        next = std::max(next, static_cast<std::int64_t>(range.first));
        if (next > range.last)
        {
            return false;
        }
        ids.emplace(name, static_cast<Gint>(next));
        ++next;
        return true;
    }

    Gint at(Gint name) const { return ids.at(name); }

    std::optional<Gint> find(Gint name) const
    {
        const std::map<Gint, Gint>::const_iterator entry = ids.find(name);
        if (entry == ids.end())
        {
            return std::nullopt;
        }
        return entry->second;
    }

    void rename(Gint oldName, Gint newName)
    {
        std::map<Gint, Gint>::node_type entry = ids.extract(oldName);
        if (entry)
        {
            entry.key() = newName;
            ids.insert(std::move(entry));
        }
    }

    void release(Gint name)
    {
        const std::map<Gint, Gint>::iterator entry = ids.find(name);
        if (entry != ids.end())
        {
            released.push_back(entry->second);
            ids.erase(entry);
        }
    }

private:
    std::map<Gint, Gint> ids;
    std::vector<Gint> released;
    std::int64_t next = 0;
};

struct ResidentPickIds
{
    std::optional<Gint> assign(Gint identifier, Gint limit)
    {
        const std::map<Gint, Gint>::const_iterator assigned = wireIds.find(identifier);
        if (assigned != wireIds.end())
        {
            return assigned->second;
        }
        if (identifiers.size() >= static_cast<std::size_t>(limit))
        {
            return std::nullopt;
        }
        identifiers.push_back(identifier);
        const Gint id = static_cast<Gint>(identifiers.size());
        wireIds.emplace(identifier, id);
        return id;
    }

    std::optional<Gint> resolve(Gint id) const
    {
        return id > 0 && static_cast<std::size_t>(id) <= identifiers.size()
            ? std::optional<Gint>{identifiers[id - 1]} : std::nullopt;
    }

    std::map<Gint, Gint> wireIds;
    std::vector<Gint> identifiers;
};

struct GWSState
{
    Gint id;
    std::string connection;
    bool hasConnection;
    Gwstype type;
    //- category OUTPUT, OUTIN, MO, WISS
    // workstation state
    // set of stored segments
    //- category OUTPUT, OUTIN, MO
    //-- polyline
    //-- polymarker
    //-- text
    //-- fill area
    //-- color table
    std::vector<Gcobundl> colorTable;
    //-- deferral mode
    Gwsti transform;
    std::unique_ptr<gks::Workstation> backend;
    std::vector<PictureEntry> primitives;
    ResidentSegmentIds residentSegmentIds;
    std::map<Gint, PrimitiveTransform> residentDefinitions;
    std::map<Gint, ResidentPickIds> residentPickIds;
    bool residentSegmentRecovery = false;
    bool residentPictureCurrent = false;
    Glimit deviceViewport{};
    bool useDefaultViewport = true;
    bool redrawNeeded = false;
    Gdefer deferral{GASAP, GSUPPRESSED};
    BundleTable<Glnbundl> lineBundles{};
    BundleTable<Gmkbundl> markerBundles{};
    BundleTable<Gtxbundl> textBundles{};
    BundleTable<Gflbundl> fillBundles{};
    std::array<std::shared_ptr<const gks::IndexedPattern>, maxPatternIndex + 1> patterns{};
    Gint colorCount = 0;
    LogicalInput input;
    gks::FileStrokeStyle fileStroke{};
    Glimit nativeDisplayViewport{};
    std::optional<Gpoint> logicalDisplayExtent;
    bool retainNonsegment = true;
    bool pendingUnretainedOutput = false;
    bool presentedUnretainedOutput = false;
};

static bool pictureIsEmpty(const GWSState &state)
{
    return state.primitives.empty() && !state.presentedUnretainedOutput;
}

static void retainPictureEntry(GWSState &state, PictureEntry entry)
{
    state.residentPictureCurrent = false;
    entry.fileStroke = state.fileStroke;
    if (state.type == GWSTYPE_HP1350A || state.type == GWSTYPE_HP1351A)
    {
        entry.hpPresentation = gks::hp135xPresentation(*state.backend);
    }
    entry.discardAfterPresentation = !state.retainNonsegment && !entry.segment;
    state.pendingUnretainedOutput = state.pendingUnretainedOutput || entry.discardAfterPresentation;
    state.primitives.push_back(std::move(entry));
}

#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
static double displayScale(const GWSState &state)
{
    if (!state.logicalDisplayExtent)
    {
        return 1;
    }
    return std::min(
        std::max(1.0, static_cast<double>(state.nativeDisplayViewport.xmax))
            / state.logicalDisplayExtent->x,
        std::max(1.0, static_cast<double>(state.nativeDisplayViewport.ymax))
            / state.logicalDisplayExtent->y);
}

static void setBackendDisplayScale(GWSState &state)
{
#if defined(GKS_X11)
    if (state.type == GWSTYPE_X11 || state.type == GWSTYPE_X11_DIALS)
    {
        gks::setX11DisplayScale(*state.backend, displayScale(state));
    }
#endif
#if defined(GKS_WIN32)
    if (state.type == GWSTYPE_WIN32)
    {
        gks::setWin32DisplayScale(*state.backend, displayScale(state));
    }
#endif
#if defined(GKS_DIRECT2D)
    if (state.type == GWSTYPE_DIRECT2D)
    {
        gks::setDirect2dDisplayScale(*state.backend, displayScale(state));
    }
#endif
}
#endif

static Gtran nativeWorkstationTransform([[maybe_unused]] const GWSState &state, const Gtran &transform)
{
#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
    if (state.logicalDisplayExtent)
    {
        const double scale = displayScale(state);
        return {transform.w, gks::scaleDisplayLimits(transform.v, scale, scale)};
    }
#endif
    return transform;
}

static GWSState initialWsState()
{
    return {
        0,
        {},
        false,
        0,
        {},
        {
            GNOTPENDING,
            {
                { 0.0f, 1.0f, 0.0f, 1.0f },
                { 0.0f, 1.0f, 0.0f, 1.0f },
            },
            {
                { 0.0f, 1.0f, 0.0f, 1.0f },
                { 0.0f, 1.0f, 0.0f, 1.0f },
            }
        }
    };
}

struct Segment
{
    Gsegattr attributes;
    std::vector<Gint> workstations;
};

static std::map<Gint, std::shared_ptr<Segment>> g_segments;
static std::shared_ptr<Segment> g_openSegment;

static void removeSegmentAssociation(Segment &segment, Gint wsId)
{
    std::vector<Gint> &ids = segment.workstations;
    ids.erase(std::remove(ids.begin(), ids.end(), wsId), ids.end());
}

static void removeWorkstationSegments(Gint wsId)
{
    for (std::map<Gint, std::shared_ptr<Segment>>::iterator entry = g_segments.begin();
        entry != g_segments.end();)
    {
        removeSegmentAssociation(*entry->second, wsId);
        if (entry->second->workstations.empty())
        {
            entry = g_segments.erase(entry);
        }
        else
        {
            ++entry;
        }
    }
}

static GWSState g_wsState[MAX_WORKSTATIONS];
static gks::WorkstationFactory g_testWorkstationFactory;

std::vector<Gcobundl> gks::makeWorkstationColorTable(Gint capacity,
    const Gcobundl *defaults, Gint predefined)
{
    std::vector<Gcobundl> table(static_cast<std::size_t>(capacity));
    if (defaults)
    {
        std::copy_n(defaults, std::min(capacity, predefined), table.begin());
    }
    return table;
}

void gks::setWorkstationFactoryForTest(WorkstationFactory factory)
{
    g_testWorkstationFactory = std::move(factory);
}

namespace
{

const std::function<GError()> noError = [] { return GERROR_NONE; };

template <typename T>
GError inquireGKSValue(T *dest, const T &source, const std::function<GError()> &check = noError)
{
    if (g_opState == GGKCL)
    {
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (const GError error = check())
    {
        return error;
    }

    *dest = source;
    return GERROR_NONE;
}

template <typename T>
GError inquireGKSValue(const T &body, const std::function<GError()> &check = noError)
{
    if (g_opState == GGKCL)
    {
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (const GError error = check())
    {
        return error;
    }

    body();
    return GERROR_NONE;
}

template <typename T>
Gint setGksValue(T &dest, T source, GFunction fn, const std::function<GError()> &check = noError)
{
    if (g_opState == GGKCL)
    {
        reportError(GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP, fn, g_errFile);
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (const GError error = check())
    {
        reportError(error, fn, g_errFile);
        return error;
    }

    dest = source;
    return GERROR_NONE;
}

template <typename T>
Gint setGksValue(T &dest, T *source, GFunction fn, const std::function<GError()> &check = noError)
{
    if (g_opState == GGKCL)
    {
        reportError(GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP, fn, g_errFile);
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (!source)
    {
        reportError(GERROR_C_NULLPTR, fn, g_errFile);
        return GERROR_C_NULLPTR;
    }
    if (const GError error = check())
    {
        reportError(error, fn, g_errFile);
        return error;
    }

    dest = *source;
    return GERROR_NONE;
}

template <typename T>
Gint getWorkstationValue(T *dest, const std::function<T()> &source, const std::function<GError()> &check)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (const GError error = check())
    {
        return error;
    }

    *dest = source();
    return GERROR_NONE;
}

template <typename T>
Gint setWorkstationValue(const std::function<T &()> &dest, const T *source, GFunction fn, const std::function<GError()> &check = noError)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, fn, g_errFile);
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (const Gint error = check())
    {
        reportError(error, fn, g_errFile);
        return error;
    }

    dest() = *source;
    return GERROR_NONE;
}

template<typename T, std::size_t Count>
const T &selectBundle(const T (&bundles)[Count], Gint index)
{
    return bundles[index >= 1 && index <= numOf(bundles) ? index - 1 : 0];
}

Glnbundl realizeLineBundle(const WorkstationType &type, Glnbundl bundle)
{
    if (type.id == GWSTYPE_GKSM_OUTPUT)
    {
        return bundle;
    }
    const Glnfac &facility = type.description.lineFacilities;
    bundle.width = std::clamp(std::round(bundle.width), facility.min_width, facility.max_width);
    return bundle;
}

Glnbundl lineBundle(const WorkstationType &type, Gint index)
{
    return realizeLineBundle(type, selectBundle(g_lineBundles, index));
}

template<typename Bundle>
const Bundle &bundleForDrawing(const BundleTable<Bundle> &table, Gint index)
{
    if (index >= 1 && index <= maxBundleIndex && table[index])
    {
        return *table[index];
    }
    return *table[1];
}

bool supportsFillInterior(const WorkstationType &type, Gflinter interior)
{
    const Gflinter *styles = type.description.availFillAreaIntStyles;
    const Gflinter *end = styles + type.description.numAvailFillAreaIntStyles;
    return std::find(styles, end, interior) != end;
}

Gflbundl realizeFillBundle(const WorkstationType &type, Gflbundl bundle)
{
    if (!supportsFillInterior(type, bundle.interior))
    {
        bundle.interior = GHOLLOW;
        bundle.style = 1;
    }
    return bundle;
}

Gflbundl fillBundle(const WorkstationType &type, Gint index)
{
    return realizeFillBundle(type, selectBundle(g_fillBundles, index));
}

const WorkstationType *findWorkstationType(Gwstype wsType)
{
    const WorkstationType *const end = std::cend(g_workstationTypes);
    const WorkstationType *const entry = std::find_if(std::cbegin(g_workstationTypes), end,
        [wsType](const WorkstationType &type) { return type.id == wsType; });
    return entry == end ? nullptr : entry;
}

GError missingWorkstationTypeError(Gwstype wsType)
{
    // These public workstation types can be omitted by the build.
    return wsType == GWSTYPE_X11 || wsType == GWSTYPE_X11_DIALS || wsType == GWSTYPE_WIN32 || wsType == GWSTYPE_PNG
        || wsType == GWSTYPE_DIRECT2D || wsType == GWSTYPE_OPENGL
        ? GERROR_WSTYPE_DOES_NOT_EXIST : GERROR_INVALID_WSTYPE;
}

template <typename Body>
Gint inquireWorkstationType(Gwstype wsType, const Body &body)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { body(type->description); },
        [type, wsType] {
            if (!type)
            {
                return missingWorkstationTypeError(wsType);
            }
            return type->category == GWISS ? GERROR_WS_IS_WISS : GERROR_NONE;
        });
}

template <typename Count, typename Body>
Gint inquirePredefined(Gwstype wsType, Gint index, Gint first,
    GError invalid, GError undefined, const Count &count, const Body &body)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { body(*type); }, [&] {
        if (!type)
        {
            return missingWorkstationTypeError(wsType);
        }
        if (type->category == GWISS)
        {
            return GERROR_WS_IS_WISS;
        }
        if (index < first)
        {
            return invalid;
        }
        return index - first < count(*type) ? GERROR_NONE : undefined;
    });
}

GWSState *findWorkstation(Gint wsId)
{
    GWSState *const end = std::end(g_wsState);
    GWSState *const entry = std::find_if(std::begin(g_wsState), end,
        [wsId](const GWSState &state) { return state.backend && state.id == wsId; });
    return entry == end ? nullptr : entry;
}

bool wsIsOpen(Gint wsId)
{
    return findWorkstation(wsId) != nullptr;
}

static bool isWiss(const GWSState &state)
{
    return state.type == GWSTYPE_WISS;
}

bool recordsGksm(const GWSState &state)
{
    return state.type == GWSTYPE_GKSM_OUTPUT;
}

template<typename... Values>
bool recordMetafile(GWSState &state, gks::MetafileItem type, Values... values)
{
    return !recordsGksm(state) || gks::writeMetafileValues(*state.backend, type, values...);
}

template<typename... Values>
void recordSegment(const Segment &segment, gks::MetafileItem type, Values... values)
{
    for (Gint wsId : segment.workstations)
    {
        recordMetafile(*findWorkstation(wsId), type, values...);
    }
}

inline bool wsIsActive(Gint wsId)
{
    const Gint *const last = g_gksState.activeWs + g_gksState.numActiveWs;
    return std::find(std::cbegin(g_gksState.activeWs), last, wsId) != last;
}

void removeWorkstationId(Gint *ids, Gint &count, Gint wsId)
{
    Gint *const end = ids + count;
    Gint *const entry = std::find(ids, end, wsId);
    std::move(entry + 1, end, entry);
    --count;
}

inline bool rectIsValid(const Glimit *rect)
{
    return rect->xmin < rect->xmax
        && rect->ymin < rect->ymax;
}

inline bool rectIsWithinUnitSquare(const Glimit *rect)
{
    return rect->xmin >= 0.0f && rect->xmax <= 1.0f
        && rect->ymin >= 0.0f && rect->ymax <= 1.0f;
}

}

////////////////////////////////////////////////////////////////

Gint gerrorlog(Gint errNum, Gint funcName, Gfile *errFile)
{
    fprintf(errFile, "GKS error %d in function %d\n", errNum, funcName);
    return GERROR_NONE;
}

static GError exchangeIbm7371Pen(const Gibm7371penexchange &exchange);
static Gint openWorkstation(Gint wsId, const Gconn *connId, Gwstype wsType,
    bool preserve, GFunction function);
static void commitWorkstationTransform(GWSState &state);

static GError findEscapeWorkstation(Gint wsId, GWSState *&workstation,
    std::optional<Gwstype> type = std::nullopt)
{
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    workstation = findWorkstation(wsId);
    if (!workstation)
    {
        return GERROR_WS_NOT_OPEN;
    }
    return !type || workstation->type == *type
        || (*type == GWSTYPE_X11 && workstation->type == GWSTYPE_X11_DIALS)
        ? GERROR_NONE : GERROR_ESCAPE_NOT_SUPPORTED;
}

template<typename Record>
static const Record *escapePayload(const Gescin *input)
{
    return input && input->workstation.size == sizeof(Record)
        ? static_cast<const Record *>(input->workstation.data) : nullptr;
}

template<typename Record>
static Gint setWorkstationEscape(const Gescin *input, Gint *outputSize,
    GError (*apply)(gks::Workstation &workstation, const Record &record))
{
    const Record *record = escapePayload<Record>(input);
    if (!record)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *state = nullptr;
    const GError lookup = findEscapeWorkstation(input->workstation.wsId, state);
    if (lookup != GERROR_NONE)
    {
        return reportError(lookup, GFN_ESCAPE, g_errFile);
    }
    const GError error = apply(*state->backend, *record);
    if (error != GERROR_NONE)
    {
        return reportError(error, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static GError findFileWorkstation(Gint wsId, GWSState *&workstation)
{
    const GError status = findEscapeWorkstation(wsId, workstation);
    if (status != GERROR_NONE)
    {
        return status;
    }
    if (workstation->type != GWSTYPE_POSTSCRIPT && workstation->type != GWSTYPE_EPS
        && workstation->type != GWSTYPE_PDF)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return GERROR_NONE;
}

static GError findEmptyFilePicture(Gint wsId, GWSState *&workstation)
{
    const GError status = findFileWorkstation(wsId, workstation);
    if (status != GERROR_NONE)
    {
        return status;
    }
    return workstation->primitives.empty() ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
}

template<typename Attribute, typename Validate>
static Gint setFileStrokeAttribute(const Gescin *input, Gint *outputSize,
    Attribute gks::FileStrokeStyle::*property, Validate valid)
{
    const Attribute *value = escapePayload<Attribute>(input);
    if (!value || !valid(*value))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = nullptr;
    const GError status = findFileWorkstation(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }

    workstation->fileStroke.*property = *value;
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

template<typename Payload>
using FileGeometrySetter = std::optional<Glimit> (*)(gks::Workstation &workstation,
    const Payload &value, const Glimit *viewport);

template<typename Payload>
static Gint setPrinterGeometry(const Payload &request, GWSState &state, Gint *outputSize)
{
    gks::RasterPrinterWorkstation &printer = static_cast<gks::RasterPrinterWorkstation &>(*state.backend);
    GError status = GERROR_INVALID_ESCAPE_DATA;
    if (pictureIsEmpty(state))
    {
        if constexpr (std::is_same_v<Payload, Gpagesize>)
        {
            status = printer.setPageSize(request);
        }
        else
        {
            status = printer.setPagePlacement(request);
        }
    }
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

template<typename Payload>
static Gint setFileGeometry(const Gescin *input, Gint *outputSize,
    FileGeometrySetter<Payload> postScript, FileGeometrySetter<Payload> pdf)
{
    const Payload *value = escapePayload<Payload>(input);
    if (!value)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = findWorkstation(input->workstation.wsId);
    if constexpr (std::is_same_v<Payload, Gpagesize> || std::is_same_v<Payload, Gpageplacement>)
    {
        if (workstation && (workstation->type == GWSTYPE_MX80 || workstation->type == GWSTYPE_LA34))
        {
            return setPrinterGeometry(*value, *workstation, outputSize);
        }
    }
    const GError status = findEmptyFilePicture(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }

    const Glimit *viewport =
        workstation->useDefaultViewport ? nullptr : &workstation->transform.request.v;
    const std::optional<Glimit> drawable = workstation->type == GWSTYPE_PDF
        ? pdf(*workstation->backend, *value, viewport)
        : postScript(*workstation->backend, *value, viewport);
    if (!drawable)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    workstation->deviceViewport = *drawable;
    if (workstation->useDefaultViewport)
    {
        workstation->transform.request.v = *drawable;
    }
    commitWorkstationTransform(*workstation);
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static Gint setFileBackground(const Gescin *input, Gint *outputSize)
{
    const Gpagebackground *background = escapePayload<Gpagebackground>(input);
    if (!background || *background < GPAGE_BACKGROUND_AUTO || *background > GPAGE_BACKGROUND_FULL)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = nullptr;
    const GError status = findEmptyFilePicture(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }

    const bool accepted = workstation->type == GWSTYPE_PDF
        ? gks::setPdfBackground(*workstation->backend, *background)
        : gks::setPostScriptBackground(*workstation->backend, *background);
    if (!accepted)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static Gint nameNextCgmPicture(const Gescin *input, Gint *outputSize)
{
    const Gcgmpicturename *name = escapePayload<Gcgmpicturename>(input);
    if (!name || !name->name)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = nullptr;
    const GError status = findEscapeWorkstation(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (workstation->type != GWSTYPE_CGM_BINARY && workstation->type != GWSTYPE_CGM_CLEAR_TEXT)
    {
        return reportError(GERROR_ESCAPE_NOT_SUPPORTED, GFN_ESCAPE, g_errFile);
    }
    if (!gks::nameNextCgmPicture(*workstation->backend, name->name))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

namespace
{
Gint presentPendingOutput(GWSState &state, GFunction function);
Gint updateWorkstation(GWSState &state, bool perform, GFunction function, bool segmentsOnly);
}

#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
template<typename Record, typename Read>
static Gint inquireWindowHandles(const Gescin *input, Gint capacity, Gescout *output,
    Gint *outputSize, std::optional<Gwstype> type, Read readHandles)
{
    if (!input || input->workstation.data || input->workstation.size != 0
        || !output || !output->extension || capacity < static_cast<Gint>(sizeof(Record)))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = nullptr;
    const GError status = findEscapeWorkstation(input->workstation.wsId, workstation, type);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }

    const std::optional<Record> native = readHandles(*workstation->backend);
    if (!native)
    {
        return reportError(GERROR_ESCAPE_NOT_SUPPORTED, GFN_ESCAPE, g_errFile);
    }
    *static_cast<Record *>(output->extension) = *native;
    if (outputSize)
    {
        *outputSize = sizeof(Record);
    }
    return GERROR_NONE;
}

static GError findEscapeDisplay(Gint wsId, GWSState *&workstation)
{
    const GError status = findEscapeWorkstation(wsId, workstation);
    if (status != GERROR_NONE)
    {
        return status;
    }
#if defined(GKS_DIRECT2D)
    if (workstation->type == GWSTYPE_DIRECT2D)
    {
        return gks::direct2dWindow(*workstation->backend).window
            ? GERROR_NONE : GERROR_ESCAPE_NOT_SUPPORTED;
    }
#endif
    return workstation->type == GWSTYPE_X11 || workstation->type == GWSTYPE_X11_DIALS
        || workstation->type == GWSTYPE_WIN32
        ? GERROR_NONE : GERROR_ESCAPE_NOT_SUPPORTED;
}

static Gint setDisplayRetention(const Gescin *input, Gint *outputSize)
{
    const Gdisplayretention *retention = escapePayload<Gdisplayretention>(input);
    if (!retention || (*retention != GDISPLAY_RETAIN_NONSEGMENT
            && *retention != GDISPLAY_DISCARD_NONSEGMENT))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    GWSState *workstation = nullptr;
    const GError status = findEscapeDisplay(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    workstation->retainNonsegment = *retention == GDISPLAY_RETAIN_NONSEGMENT;
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static Gint setDisplayExtent(const Gescin *input, Gint *outputSize)
{
    const Gdisplayextent *extent = escapePayload<Gdisplayextent>(input);
    if (!extent)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    const bool reset = extent->width == 0 && extent->height == 0;
    if (!reset && (!std::isfinite(extent->width) || !std::isfinite(extent->height)
            || !(extent->width > 0) || !(extent->height > 0)))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    GWSState *workstation = nullptr;
    const GError status = findEscapeDisplay(input->workstation.wsId, workstation);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }

    const std::optional<Gpoint> previousExtent = workstation->logicalDisplayExtent;
    const bool sameExtent = reset ? !previousExtent
        : previousExtent && previousExtent->x == extent->width && previousExtent->y == extent->height;
    if (!sameExtent)
    {
        const Glimit previousViewport = workstation->deviceViewport;
        const Gwsti previousTransform = workstation->transform;
        workstation->logicalDisplayExtent = reset ? std::nullopt
            : std::optional<Gpoint>{{extent->width, extent->height}};
        workstation->deviceViewport = reset ? workstation->nativeDisplayViewport
            : Glimit{0, extent->width, 0, extent->height};
        if (workstation->useDefaultViewport)
        {
            workstation->transform.request.v = workstation->deviceViewport;
        }
        else
        {
            const double width = previousViewport.xmax > 0 ? previousViewport.xmax : 1;
            const double height = previousViewport.ymax > 0 ? previousViewport.ymax : 1;
            workstation->transform.request.v = gks::scaleDisplayLimits(previousTransform.request.v,
                workstation->deviceViewport.xmax / width, workstation->deviceViewport.ymax / height);
        }
        workstation->redrawNeeded = true;
        if (const Gint error = updateWorkstation(*workstation, true, GFN_ESCAPE, false))
        {
            workstation->logicalDisplayExtent = previousExtent;
            workstation->deviceViewport = previousExtent ? previousViewport : workstation->nativeDisplayViewport;
            workstation->transform = previousTransform;
            setBackendDisplayScale(*workstation);
            return error;
        }
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static Gint setWindowRedraw(const Gescin *input, Gint *outputSize, std::optional<Gwstype> type,
    bool (*set)(gks::Workstation &workstation, Gint wsId, const Gdisplayredraw &registration))
{
    const Gdisplayredraw *registration = escapePayload<Gdisplayredraw>(input);
    if (!registration)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *workstation = nullptr;
    const GError status = findEscapeWorkstation(input->workstation.wsId, workstation, type);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (!set(*workstation->backend, workstation->id, *registration))
    {
        return reportError(GERROR_ESCAPE_NOT_SUPPORTED, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

template<typename Drawing>
static Gint drawOnWindow(const Gescin *input, Gint *outputSize, Gwstype type,
    bool (*draw)(gks::Workstation &workstation, const Drawing &drawing))
{
    const Drawing *drawing = escapePayload<Drawing>(input);
    if (!drawing || !drawing->draw)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    GWSState *workstation = nullptr;
    const GError status = findEscapeWorkstation(input->workstation.wsId, workstation, type);
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (gks::notifyingDisplay != workstation->backend.get())
    {
        const Gint pending = presentPendingOutput(*workstation, GFN_ESCAPE);
        if (pending != GERROR_NONE)
        {
            return pending;
        }
    }
    if (!draw(*workstation->backend, *drawing) || !workstation->backend->update())
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}
#endif

#if defined(GKS_WIN32) || defined(GKS_DIRECT2D)
static std::optional<Gwin32window> windowsDisplayHandles(const gks::Workstation &backend)
{
#if defined(GKS_DIRECT2D)
    if (const Gwin32window handles = gks::direct2dWindow(backend); handles.window)
    {
        return handles;
    }
#endif
#if defined(GKS_WIN32)
    if (const Gwin32window handles = gks::win32Window(backend); handles.window)
    {
        return handles;
    }
#endif
    return std::nullopt;
}

static bool setWindowsDisplayRedraw(gks::Workstation &backend, Gint wsId,
    const Gdisplayredraw &registration)
{
#if defined(GKS_DIRECT2D)
    if (gks::setDirect2dRedraw(backend, wsId, registration))
    {
        return true;
    }
#endif
#if defined(GKS_WIN32)
    return gks::setWin32Redraw(backend, wsId, registration);
#else
    return false;
#endif
}
#endif

static bool fitsDeviceRaster(const GWSState &ws, Gipoint origin, Gipoint size)
{
    const Glimit &raster = ws.nativeDisplayViewport;
    return origin.x >= 0 && origin.y >= size.y - 1
        && static_cast<double>(origin.x) + size.x - 1 <= raster.xmax
        && origin.y <= static_cast<double>(raster.ymax);
}

static Gint readDeviceRaster(const Gescin *input, Gint capacity, Gescout *output, Gint *outputSize)
{
    const Gpixelread *request = escapePayload<Gpixelread>(input);
    constexpr Gint maxSamples = std::numeric_limits<Gint>::max() / sizeof(Gint);
    if (!request || request->dimensions.x <= 0 || request->dimensions.y <= 0
        || request->dimensions.x > maxSamples / request->dimensions.y
        || !(request->format == GPIXEL_INDEX || request->format == GPIXEL_RGB
            || request->format == GPIXEL_MASK))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    GWSState *ws = nullptr;
    if (const GError status = findEscapeWorkstation(input->workstation.wsId, ws))
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (!ws->backend->supportsDevicePixelReadback(request->format))
    {
        return reportError(GERROR_WS_NO_PIXEL_READBACK, GFN_ESCAPE, g_errFile);
    }
    if (!fitsDeviceRaster(*ws, request->upperLeft, request->dimensions))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    const Gint size = request->dimensions.x * request->dimensions.y * sizeof(Gint);
    if (!output && capacity == 0 && outputSize)
    {
        *outputSize = size;
        return GERROR_NONE;
    }
    if (outputSize)
    {
        *outputSize = size;
    }
    if (!output || !output->extension || capacity < size)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    if (const Gint status = updateWorkstation(*ws, false, GFN_ESCAPE, false))
    {
        return status;
    }
    if (!fitsDeviceRaster(*ws, request->upperLeft, request->dimensions))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    return ws->backend->readDevicePixels(*request, static_cast<Gint *>(output->extension))
        ? GERROR_NONE : reportError(GERROR_IO_ERROR_WHILE_READING_WS, GFN_ESCAPE, g_errFile);
}

static Gint copyDevicePicture(const Gescin *input, Gint capacity, Gescout *output, Gint *outputSize)
{
    const Ghardcopy *request = escapePayload<Ghardcopy>(input);
    const bool resultFits = output ? output->extension && capacity >= static_cast<Gint>(sizeof(Ghardcopyresult))
        : capacity == 0;
    if (!request || !resultFits || capacity < 0 || request->copies < 1
        || request->destination < GHC_PRINTER || request->destination > GHC_CARTRIDGE)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }

    GWSState *state = nullptr;
    if (const GError status = findEscapeWorkstation(input->workstation.wsId, state))
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    const bool fullPicture = request->upperLeft.x == 0 && request->upperLeft.y == 0
        && request->dimensions.x == 0 && request->dimensions.y == 0;
    if (!fullPicture && (request->dimensions.x <= 0 || request->dimensions.y <= 0
        || !fitsDeviceRaster(*state, request->upperLeft, request->dimensions)))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    gks::PhysicalHardcopy *backend = dynamic_cast<gks::PhysicalHardcopy *>(state->backend.get());
    const GError supported = backend ? backend->validateHardcopy(*request) : GERROR_ESCAPE_NOT_SUPPORTED;
    if (supported != GERROR_NONE)
    {
        return reportError(supported, GFN_ESCAPE, g_errFile);
    }
    if (const Gint status = updateWorkstation(*state, false, GFN_ESCAPE, false))
    {
        return status;
    }
    Ghardcopyresult result{};
    if (const GError status = backend->hardcopy(*request, result))
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (result.pictureChanged)
    {
        state->redrawNeeded = true;
        state->residentPictureCurrent = false;
    }
    if (output)
    {
        *static_cast<Ghardcopyresult *>(output->extension) = result;
    }
    if (outputSize)
    {
        *outputSize = output ? sizeof(result) : 0;
    }
    return GERROR_NONE;
}

static GError copyDevicePixels(gks::Workstation &backend, const Gpixelcopy &request, bool &changed)
{
    const GError status = gks::copyAedPixels(backend, request, changed);
    return status == GERROR_ESCAPE_NOT_SUPPORTED ? gks::copyTekPixels(backend, request, changed)
        : status;
}

template<typename Request>
static Gint editDeviceBitmap(const Gescin *input, Gint *outputSize,
    GError (*edit)(gks::Workstation &backend, const Request &request, bool &changed))
{
    const Request *request = escapePayload<Request>(input);
    if (!request)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *state = nullptr;
    if (const GError status = findEscapeWorkstation(input->workstation.wsId, state))
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    bool changed = false;
    const GError status = edit(*state->backend, *request, changed);
    if (changed)
    {
        state->redrawNeeded = true;
        state->residentPictureCurrent = false;
    }
    if (status != GERROR_NONE)
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = 0;
    }
    return GERROR_NONE;
}

static Gint transferHp2648aSnapshot(Gint function, const Gescin *input, Gint capacity,
    Gescout *output, Gint *outputSize)
{
    const Ghp2648asnapshot *request = escapePayload<Ghp2648asnapshot>(input);
    const bool reading = function == GESC_HP2648A_READ_SNAPSHOT;
    const Gint size = reading ? gks::hp2648aWidth * gks::hp2648aHeight * sizeof(Gint) : 0;
    const bool sizeOnly = reading && !output && capacity == 0 && outputSize;
    const bool validOutput = reading
        ? sizeOnly || (output && output->extension && capacity >= size) : !output && capacity == 0;
    if (!request || !validOutput || (request->drive != 1 && request->drive != 2)
        || (request->clearBeforeRestore != 0 && (reading || request->clearBeforeRestore != 1)))
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    GWSState *state = nullptr;
    if (const GError status = findEscapeWorkstation(input->workstation.wsId, state, GWSTYPE_HP2648A))
    {
        return reportError(status, GFN_ESCAPE, g_errFile);
    }
    if (outputSize)
    {
        *outputSize = size;
    }
    if (sizeOnly)
    {
        return GERROR_NONE;
    }
    if (const Gint status = updateWorkstation(*state, false, GFN_ESCAPE, false))
    {
        return status;
    }
    bool changed = false;
    const GError status = reading
        ? gks::readHp2648aSnapshot(*state->backend, request->drive, static_cast<Gint *>(output->extension))
        : gks::restoreHp2648aSnapshot(*state->backend, *request, changed);
    if (changed)
    {
        state->redrawNeeded = true;
        state->residentPictureCurrent = false;
    }
    return status == GERROR_NONE ? GERROR_NONE : reportError(status, GFN_ESCAPE, g_errFile);
}

static GError loadOutlineFontEscape(const Gescin *input, Gint capacity,
    Gescout *output, Gint *outputSize)
{
#if defined(GKS_OUTLINE_FONTS)
    if (!input || input->workstation.wsId != 0 || !input->workstation.data
        || input->workstation.size != sizeof(Goutlinefontload) || !output
        || !output->extension || capacity < static_cast<Gint>(sizeof(Gint)))
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    const Goutlinefontload &request = *static_cast<const Goutlinefontload *>(input->workstation.data);
    if (!request.path || !*request.path || request.faceIndex < 0 || request.faceIndex > 0xffff)
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    try
    {
        std::unique_ptr<gks::OutlineFace> face =
            gks::loadOutlineFace(std::filesystem::u8path(request.path), request.faceIndex);
        if (!face)
        {
            return GERROR_INVALID_INPUT_DATA;
        }
        const Gint id = gks::registerOutlineFont(std::move(face));
        if (id == 0)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        *static_cast<Gint *>(output->extension) = id;
        if (outputSize)
        {
            *outputSize = static_cast<Gint>(sizeof(id));
        }
        return GERROR_NONE;
    }
    catch (const std::bad_alloc &)
    {
        return GERROR_GKS_STORAGE_OVERFLOW;
    }
    catch (const std::filesystem::filesystem_error &)
    {
        return GERROR_INVALID_INPUT_DATA;
    }
#else
    static_cast<void>(input);
    static_cast<void>(capacity);
    static_cast<void>(output);
    static_cast<void>(outputSize);
    return GERROR_ESCAPE_NOT_SUPPORTED;
#endif
}

Gint gescape(Gint function, Gescin *inData, Gint bufSize, Gescout *outData, Gint *escOutSize)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    // A typed exchange returns the existing pen exchange status codes.
    if (function == GESC_IBM7371_EXCHANGE_PEN && inData)
    {
        const GError status = exchangeIbm7371Pen(inData->ibm7371PenExchange);
        if (status == GERROR_NONE && escOutSize)
        {
            *escOutSize = 0;
        }
        return status;
    }
    if (g_opState == GGKCL)
    {
        return reportError(GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP, GFN_ESCAPE, g_errFile);
    }
    if (function == GESC_LOAD_OUTLINE_FONT)
    {
        return reportError(loadOutlineFontEscape(inData, bufSize, outData, escOutSize), GFN_ESCAPE, g_errFile);
    }
#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
    if (function == GESC_DISPLAY_SET_LOGICAL_EXTENT)
    {
        return setDisplayExtent(inData, escOutSize);
    }
    if (function == GESC_DISPLAY_SET_NONSEGMENT_RETENTION)
    {
        return setDisplayRetention(inData, escOutSize);
    }
#endif
#if defined(GKS_X11)
    if (function == GESC_X11_INQUIRE_HANDLES)
    {
        return inquireWindowHandles<Gx11handles>(
            inData, bufSize, outData, escOutSize, GWSTYPE_X11, gks::x11Handles);
    }
    if (function == GESC_X11_DRAW)
    {
        return drawOnWindow(inData, escOutSize, GWSTYPE_X11, gks::drawX11Native);
    }
    if (function == GESC_X11_NOTIFY_REDRAW)
    {
        return setWindowRedraw(inData, escOutSize, GWSTYPE_X11, gks::setX11Redraw);
    }
#endif
#if defined(GKS_WIN32) || defined(GKS_DIRECT2D)
    if (function == GESC_WIN32_INQUIRE_WINDOW)
    {
        return inquireWindowHandles<Gwin32window>(
            inData, bufSize, outData, escOutSize, std::nullopt, windowsDisplayHandles);
    }
    if (function == GESC_WIN32_NOTIFY_REDRAW)
    {
        return setWindowRedraw(inData, escOutSize, std::nullopt, setWindowsDisplayRedraw);
    }
#endif
#if defined(GKS_WIN32)
    if (function == GESC_WIN32_DRAW)
    {
        return drawOnWindow(inData, escOutSize, GWSTYPE_WIN32, gks::drawWin32Native);
    }
#endif
    if (function == GESC_HP2648A_READ_SNAPSHOT || function == GESC_HP2648A_RESTORE_SNAPSHOT)
    {
        return transferHp2648aSnapshot(function, inData, bufSize, outData, escOutSize);
    }
    if (function == GESC_DISPLAY_HARDCOPY)
    {
        return copyDevicePicture(inData, bufSize, outData, escOutSize);
    }
#if defined(GKS_DIRECT2D)
    if (function == GESC_DIRECT2D_DRAW)
    {
        return drawOnWindow<Gdirect2ddrawing>(inData, escOutSize, GWSTYPE_DIRECT2D,
            [](gks::Workstation &workstation, const Gdirect2ddrawing &drawing) {
                struct CallbackGuard
                {
                    CallbackGuard() { g_inErrorHandler = true; }
                    ~CallbackGuard() { g_inErrorHandler = false; }
                } scoped;
                return gks::drawDirect2dNative(workstation, drawing);
            });
    }
#endif
    if (function == GESC_DISPLAY_READ_PIXELS)
    {
        return readDeviceRaster(inData, bufSize, outData, escOutSize);
    }
    if (function == GESC_SET_PAGE_SIZE)
    {
        return setFileGeometry(inData, escOutSize, gks::setPostScriptPageSize, gks::setPdfPageSize);
    }
    if (function == GESC_SET_PAGE_ORIENTATION)
    {
        return setFileGeometry(
            inData, escOutSize, gks::setPostScriptOrientation, gks::setPdfOrientation);
    }
    if (function == GESC_SET_PAGE_PLACEMENT)
    {
        return setFileGeometry(
            inData, escOutSize, gks::setPostScriptPlacement, gks::setPdfPlacement);
    }
    if (function == GESC_SET_PAGE_BACKGROUND)
    {
        return setFileBackground(inData, escOutSize);
    }
    if (function == GESC_SET_LINE_CAP)
    {
        return setFileStrokeAttribute(inData, escOutSize, &gks::FileStrokeStyle::cap,
            [](Gfilelinecap cap) { return cap >= GFILE_CAP_FLAT && cap <= GFILE_CAP_SQUARE; });
    }
    if (function == GESC_SET_LINE_JOIN)
    {
        return setFileStrokeAttribute(inData, escOutSize, &gks::FileStrokeStyle::join,
            [](Gfilelinejoin join) { return join >= GFILE_JOIN_MITER && join <= GFILE_JOIN_BEVEL; });
    }
    if (function == GESC_SET_MITER_LIMIT)
    {
        return setFileStrokeAttribute(inData, escOutSize, &gks::FileStrokeStyle::miterLimit,
            [](Gfilemiterlimit limit) { return std::isfinite(limit) && limit >= 1; });
    }
    if (function == GESC_CGM_NAME_NEXT_PICTURE)
    {
        return nameNextCgmPicture(inData, escOutSize);
    }
    if (function == GESC_PLOTTER_SET_PEN_VELOCITY)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setPlotterVelocity);
    }
    if (function == GESC_AED_SET_PLANES)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setAedPlanes);
    }
    if (function == GESC_AED_SET_GRID)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setAedGrid);
    }
    if (function == GESC_AED_SET_PALETTE_BLINK)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setAedPaletteBlink);
    }
    if (function == GESC_AED_SET_ANTIALIASING)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setAedAntialiasing);
    }
    if (function == GESC_HP2397A_SELECT_PALETTE)
    {
        const Ghp2397apalette *request = escapePayload<Ghp2397apalette>(inData);
        if (!request)
        {
            return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
        }
        GWSState *state = nullptr;
        GError status = findEscapeWorkstation(inData->workstation.wsId, state, GWSTYPE_HP2397A);
        if (status == GERROR_NONE)
        {
            status = gks::selectHp2397aPalette(*state->backend, *request, state->colorTable.data());
        }
        if (status != GERROR_NONE)
        {
            return reportError(status, GFN_ESCAPE, g_errFile);
        }
        if (escOutSize)
        {
            *escOutSize = 0;
        }
        return GERROR_NONE;
    }
    if (function == GESC_HP239X_SET_LAYERS)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setHp239xLayers);
    }
    if (function == GESC_HP239X_SET_LINE_PATTERN)
    {
        const Ghp239xlinepattern *pattern = escapePayload<Ghp239xlinepattern>(inData);
        if (!pattern)
        {
            return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
        }
        GWSState *state = nullptr;
        const GError lookup = findEscapeWorkstation(inData->workstation.wsId, state);
        if (lookup != GERROR_NONE)
        {
            return reportError(lookup, GFN_ESCAPE, g_errFile);
        }
        bool changed = false;
        GError error = GERROR_NONE;
        switch (state->type)
        {
        case GWSTYPE_HP2648A:
            error = gks::setHp2648aLinePattern(*state->backend, *pattern, changed);
            break;
        case GWSTYPE_HP2623A:
        case GWSTYPE_HP2627A:
            error = gks::setHp262xLinePattern(*state->backend, *pattern, changed);
            break;
        default:
            error = gks::setHp239xLinePattern(*state->backend, *pattern, changed);
            break;
        }
        if (error != GERROR_NONE)
        {
            return reportError(error, GFN_ESCAPE, g_errFile);
        }
        state->redrawNeeded = state->redrawNeeded || changed;
        if (escOutSize)
        {
            *escOutSize = 0;
        }
        return GERROR_NONE;
    }
    if (function == GESC_TEK_SET_GIN_CONTROLS)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setTekGinControls);
    }
    if (function == GESC_TEK_SET_NATIVE_VIEW)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setTekNativeView);
    }
    if (function == GESC_HP2648A_SET_ZOOM)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setHp2648aZoom);
    }
    if (function == GESC_HP135X_SET_PICTURE)
    {
        const Ghp135xpicture *request = escapePayload<Ghp135xpicture>(inData);
        if (!request)
        {
            return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
        }
        GWSState *state = nullptr;
        const GError lookup = findEscapeWorkstation(inData->workstation.wsId, state);
        if (lookup != GERROR_NONE)
        {
            return reportError(lookup, GFN_ESCAPE, g_errFile);
        }
        if (state->type != GWSTYPE_HP1350A && state->type != GWSTYPE_HP1351A)
        {
            return reportError(GERROR_ESCAPE_NOT_SUPPORTED, GFN_ESCAPE, g_errFile);
        }

        const auto resident = [&](Gint name) -> std::optional<Gint> {
            if (name == -1)
            {
                return -1;
            }
            return state->residentPictureCurrent ? state->residentSegmentIds.find(name) : std::nullopt;
        };
        const std::optional<Gint> hide = resident(request->hideFrame);
        const std::optional<Gint> show = resident(request->showFrame);
        if (!hide || !show)
        {
            return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
        }
        const GError status =
            gks::setHp135xPicture(*state->backend, {request->blanked, *hide, *show});
        if (status != GERROR_NONE)
        {
            return reportError(status, GFN_ESCAPE, g_errFile);
        }
        if (escOutSize)
        {
            *escOutSize = 0;
        }
        return GERROR_NONE;
    }
    if (function == GESC_HP135X_SET_PRESENTATION)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setHp135xPresentation);
    }
    if (function == GESC_WHIZZARD_SET_VIEWPORT)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setWhizzardViewport);
    }
    if (function == GESC_WY370_SET_POINT_INTENSITY)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setWy370PointIntensity);
    }
    if (function == GESC_GIGI_SET_WRITE_BLINK)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setGigiWriteBlink);
    }
    if (function == GESC_REGIS_SET_WRITE_CONTROLS)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setRegisWriteControls);
    }
    if (function == GESC_DISPLAY_SET_PAGES)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setRegisPages);
    }
    if (function == GESC_DISPLAY_SCROLL_BITMAP)
    {
        return editDeviceBitmap(inData, escOutSize, gks::scrollRegisBitmap);
    }
    if (function == GESC_DISPLAY_COPY_PIXELS)
    {
        return editDeviceBitmap(inData, escOutSize, copyDevicePixels);
    }
    if (function == GESC_HP239X_WRITE_RASTER)
    {
        return editDeviceBitmap(inData, escOutSize, gks::writeHp239xRaster);
    }
    if (function == GESC_HP262X_RASTER_OPERATION)
    {
        return editDeviceBitmap(inData, escOutSize, gks::editHp262xRaster);
    }
    if (function == GESC_DISPLAY_SET_VIEW)
    {
        return setWorkstationEscape(inData, escOutSize, gks::setCharacterTerminalDisplayView);
    }
    if (function == GESC_TERMINAL_OPEN_PRESERVING)
    {
        const Gpreserveopen *request = escapePayload<Gpreserveopen>(inData);
        if (!request)
        {
            return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
        }
        const Gint status = openWorkstation(inData->workstation.wsId, request->connection,
            request->type, true, GFN_ESCAPE);
        if (status == GERROR_NONE && escOutSize)
        {
            *escOutSize = 0;
        }
        return status;
    }
    if (function == GESC_IBM7371_EXCHANGE_PEN)
    {
        return reportError(GERROR_INVALID_ESCAPE_DATA, GFN_ESCAPE, g_errFile);
    }
    return reportError(function == 0 ? GERROR_INVALID_ESCAPE_ID : GERROR_ESCAPE_NOT_SUPPORTED,
        GFN_ESCAPE, g_errFile);
}

////////////////////////////////////////////////////////////////

Gint gopengks(Gfile *errfile, Glong memory)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    // Validate errfile first before we use it to report state errors
    if (errfile == nullptr)
    {
        reportError(GERROR_INVALID_ERROR_FILE, GFN_OPEN_GKS, stderr);
        return GERROR_INVALID_ERROR_FILE;
    }
    if (g_opState != GGKCL)
    {
        reportError(GERROR_NOT_STATE_GKCL, GFN_OPEN_GKS, errfile);
        return GERROR_NOT_STATE_GKCL;
    }

    g_errFile = errfile;
    g_opState = GGKOP;
    g_gksState = g_initialGksState;
    return GERROR_NONE;
}

Gint gclosegks()
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GGKOP)
    {
        reportError(GERROR_NOT_STATE_GKOP, GFN_CLOSE_GKS, g_errFile);
        return GERROR_NOT_STATE_GKOP;
    }

    g_segments.clear();
    gks::clearOutlineFonts();
    g_opState = GGKCL;
    g_errFile = stderr;
    return GERROR_NONE;
}

////////////////////////////////////////////////////////////////

Gint gemergencyclosegks(void)
{
    GError result = GERROR_NONE;
    for (GWSState &state : g_wsState)
    {
        if (!state.backend)
        {
            continue;
        }
        if (gks::RequestInput *input = state.backend->requestInput())
        {
            input->stopContinuousInput();
        }
        if (!state.backend->close())
        {
            result = GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        state = {};
    }
    g_gksState = g_initialGksState;
    g_openSegment.reset();
    g_segments.clear();
    gks::clearOutlineFonts();
    g_opState = GGKCL;
    Gfile *const file = g_errFile;
    g_errFile = stderr;
    return reportError(result, GFN_EMERGENCY_CLOSE_GKS, file);
}

namespace
{
constexpr std::array<Gint, 8> supportedGdps{
    GGDP_ARC, GGDP_CHORD, GGDP_SECTOR, GGDP_CIRCLE, GGDP_ELLIPSE, GGDP_OPEN_CURVE,
    GGDP_CLOSED_CURVE, GGDP_RING};

bool aedBoundaryFillWorkstation(Gwstype type)
{
    return type == GWSTYPE_AED512 || type == GWSTYPE_AED512_SUPEROAM
        || type == GWSTYPE_AED767 || type == GWSTYPE_AED1024;
}

bool extensionGdpWorkstation(Gint id, Gwstype type)
{
    return (id == GGDP_AED_BOUNDARY_FILL && aedBoundaryFillWorkstation(type))
        || (id == GGDP_TEK4014_INTENSITY_POINT && type == GWSTYPE_TEK4014_ENHANCED);
}

GError checkExtensionGdp(Gint id, Gint operand)
{
    if (id == GGDP_AED_BOUNDARY_FILL && g_gksState.clipping == GCLIP)
    {
        return GERROR_ACTIVE_WS_CANT_GENERATE_GDP_TRANS_CLIP;
    }
    for (Gint index = 0; index < g_gksState.numActiveWs; ++index)
    {
        const GWSState &state = *findWorkstation(g_gksState.activeWs[index]);
        if (isWiss(state))
        {
            continue;
        }
        if (!extensionGdpWorkstation(id, state.type))
        {
            return GERROR_ACTIVE_WS_CANT_GENERATE_GDP;
        }
        if (id == GGDP_AED_BOUNDARY_FILL && operand >= state.colorCount)
        {
            return GERROR_INVALID_GDP_DATA;
        }
    }
    return GERROR_NONE;
}

bool isOpenGdp(Gint id)
{
    return id == GGDP_ARC || id == GGDP_OPEN_CURVE || id == GGDP_TEK4014_INTENSITY_POINT;
}

GError inquireGdpWorkstation(Gwstype wsType)
{
    if (g_opState == GGKCL)
    {
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    const WorkstationType *type = findWorkstationType(wsType);
    if (!type)
    {
        return missingWorkstationTypeError(wsType);
    }
    return type->category == GOUTPUT || type->category == GOUTIN || type->category == GMO
        ? GERROR_NONE : GERROR_WS_NOT_OUTPUT_OUTIN;
}
}

Gint ginqavailgdp(Gwstype wsType, Gintlist *identifiers)
{
    if (const GError status = inquireGdpWorkstation(wsType))
    {
        return status;
    }
    if (!identifiers)
    {
        return GERROR_C_NULLPTR;
    }
    static thread_local std::array<Gint, supportedGdps.size() + 1> ids;
    std::copy(supportedGdps.begin(), supportedGdps.end(), ids.begin());
    Gint count = static_cast<Gint>(supportedGdps.size());
    for (Gint id : {GGDP_AED_BOUNDARY_FILL, GGDP_TEK4014_INTENSITY_POINT})
    {
        if (extensionGdpWorkstation(id, wsType))
        {
            ids[count++] = id;
        }
    }
    *identifiers = {count, ids.data()};
    return GERROR_NONE;
}

Gint ginqgdp(Gwstype wsType, Gint function, Ggdpfac *value)
{
    if (const GError status = inquireGdpWorkstation(wsType))
    {
        return status;
    }
    if (std::find(supportedGdps.begin(), supportedGdps.end(), function) == supportedGdps.end()
        && !extensionGdpWorkstation(function, wsType))
    {
        return GERROR_WSTYPE_INVALID_GDP;
    }
    if (!value)
    {
        return GERROR_C_NULLPTR;
    }
    if (function == GGDP_TEK4014_INTENSITY_POINT)
    {
        value->attributes = {0, nullptr};
        return GERROR_NONE;
    }
    static thread_local Gint attribute;
    attribute = isOpenGdp(function) ? GGDP_POLYLINE_ATTRIBUTES : GGDP_FILL_AREA_ATTRIBUTES;
    value->attributes = {1, &attribute};
    return GERROR_NONE;
}

static GError checkMetafileInput(Gint wsId)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    const GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return GERROR_WS_NOT_OPEN;
    }
    return findWorkstationType(state->type)->category == GMI ? GERROR_NONE : GERROR_WS_NOT_MI;
}

Gint gwritegksm(Gint wsId, Gint type, Gint length, const Gchar *data)
{
    constexpr GFunction function = GFN_WRITE_METAFILE_ITEM;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        return reportError(GERROR_NOT_STATE_WSAC_SGOP, function, g_errFile);
    }
    if (wsId < 0)
    {
        return reportError(GERROR_INVALID_WSID, function, g_errFile);
    }
    if (!wsIsActive(wsId))
    {
        return reportError(GERROR_WS_NOT_ACTIVE, function, g_errFile);
    }
    GWSState &state = *findWorkstation(wsId);
    if (!recordsGksm(state))
    {
        return reportError(GERROR_WS_NOT_MO, function, g_errFile);
    }
    if (type <= 100)
    {
        return reportError(GERROR_INVALID_ITEM_TYPE_FOR_USER_ITEM, function, g_errFile);
    }
    if (length < 0)
    {
        return reportError(GERROR_INVALID_ITEM_LENGTH, function, g_errFile);
    }
    if (length && !data)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    const std::string_view payload(data ? data : "", static_cast<std::size_t>(length));
    return state.backend->writeMetafileItem(type, payload) ? GERROR_NONE
        : reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
}

Gint ggetgksm(Gint wsId, Ggksmit *item)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    constexpr GFunction function = GFN_GET_METAFILE_ITEM_TYPE;
    if (const GError error = checkMetafileInput(wsId))
    {
        return reportError(error, function, g_errFile);
    }
    if (!item)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    const GError result = findWorkstation(wsId)->backend->inspectMetafileItem(*item);
    return reportError(result, function, g_errFile);
}

Gint greadgksm(Gint wsId, Gint length, Gchar *data)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    constexpr GFunction function = GFN_READ_METAFILE_ITEM;
    if (const GError error = checkMetafileInput(wsId))
    {
        return reportError(error, function, g_errFile);
    }
    if (length < 0)
    {
        return reportError(GERROR_INVALID_MAX_ITEM_DATA_LENGTH, function, g_errFile);
    }
    if (length && !data)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    const GError result = findWorkstation(wsId)->backend->readMetafileItem(length, data);
    return reportError(result, function, g_errFile);
}

Gint ginqasf(Gasfs *value)
{
    return inquireGKSValue(value, g_gksState.asfs);
}

Gint ginqavailwstypes(Gint bufSize, Gint start, Gintlist *wsTypes, Gint *numTypes)
{
    return inquireGKSValue(
        [=]
        {
            *numTypes = numOf(g_workstationTypes);
            const Gint offset = std::clamp(start, 0, *numTypes);
            wsTypes->number = std::clamp(bufSize, 0, *numTypes - offset);
            for (Gint i = 0; i < wsTypes->number; ++i)
            {
                wsTypes->integers[i] = g_workstationTypes[offset + i].id;
            }
        });
}

Gint ginqcharexpan(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentCharExpandFactor);
}

Gint ginqcharbase(Gpoint *value)
{
    return inquireGKSValue(value, g_gksState.currentCharBase);
}

Gint ginqcharheight(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentCharHeight);
}

Gint ginqcharspace(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentCharSpacing);
}

Gint ginqcharwidth(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentCharWidth);
}

Gint ginqcharup(Gpoint *value)
{
    return inquireGKSValue(value, g_gksState.currentCharUp);
}

Gint ginqclip(Gcliprect *value)
{
    return inquireGKSValue(
        [=]
        {
            value->ind = g_gksState.clipping;
            const Glimit identity = {0.0f, 1.0f, 0.0f, 1.0f};
            value->rec = identity;
        });
}

Gint ginqcurrntrannum(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentTransform);
}

Gint ginqfillcolorind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentFillColorIndex);
}

Gint ginqfillind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentFillIndex);
}

Gint ginqfillstyle(Gflinter *value)
{
    return inquireGKSValue(value, g_gksState.currentFillStyle);
}

Gint ginqfillstyleind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentFillStyleIndex);
}

Gint ginqlevelgks(Glevel *value)
{
    return inquireGKSValue(value, g_gksDescription.level);
}

Gint ginqlinecolorind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentLineColorIndex);
}

Gint ginqlineind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentLineIndex);
}

Gint ginqlinetype(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentLineType);
}

Gint ginqlinewidth(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentLineWidthScale);
}

Gint ginqmarkercolorind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentMarkerColorIndex);
}

Gint ginqmarkerind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentMarkerIndex);
}

Gint ginqmarkersize(Gfloat *value)
{
    return inquireGKSValue(value, g_gksState.currentMarkerSize);
}

Gint ginqmarkertype(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentMarkerType);
}

Gint ginqmaxntrannum(Gint *value)
{
    return inquireGKSValue(value, g_gksDescription.numTrans);
}

Gint ginqntrannum(Gint bufSize, Gint start, Gintlist *numbers, Gint *count)
{
    return inquireGKSValue([&] {
        *count = g_gksDescription.numTrans + 1;
        const Gint offset = std::clamp(start, 0, *count);
        numbers->number = std::clamp(bufSize, 0, *count - offset);
        for (Gint i = 0; i < numbers->number; ++i)
        {
            numbers->integers[i] = offset + i;
        }
    }, [&] {
        return !numbers || !count || (bufSize > 0 && !numbers->integers)
            ? GERROR_C_NULLPTR : GERROR_NONE;
    });
}

Gint gsetviewportinputpri(Gint transform, Gint reference, Gvpri priority)
{
    constexpr GFunction function = GFN_SET_VIEWPORT_INPUT_PRIORITY;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL)
    {
        return reportError(GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (transform < 0 || transform > g_gksDescription.numTrans
        || reference < 0 || reference > g_gksDescription.numTrans)
    {
        return reportError(GERROR_INVALID_TRAN_NUM, function, g_errFile);
    }
    if (priority != GHIGHER && priority != GLOWER)
    {
        return reportError(GERROR_INVALID_ENUM, function, g_errFile);
    }
    if (transform != reference)
    {
        std::array<Gint, MAX_NUM_TRANSFORMS + 1> &order = g_gksState.inputPriority;
        const auto last = std::remove(order.begin(), order.end(), transform);
        const auto insertion = std::find(order.begin(), last, reference)
            + (priority == GLOWER ? 1 : 0);
        std::move_backward(insertion, last, order.end());
        *insertion = transform;
    }
    return GERROR_NONE;
}

static const Gtran &normalizationTransform(Gint number)
{
    return number == 0 ? identityNormalization : g_gksState.transforms[number - 1];
}

Gint ginqntran(Gint num, Gtran *value)
{
    return inquireGKSValue([&] { *value = normalizationTransform(num); },
        [&] {
            if (num < 0 || num > g_gksDescription.numTrans)
            {
                return GERROR_INVALID_TRAN_NUM;
            }
            return value ? GERROR_NONE : GERROR_C_NULLPTR;
        });
}

static Gint inquireWorkstationIds(const Gint *source, Gint total, Gint maxIds,
    Gint start, Gintlist *wsids, Gint *actualIds)
{
    return inquireGKSValue([&] {
        *actualIds = total;
        const Gint offset = std::clamp(start, 0, total);
        wsids->number = std::clamp(maxIds, 0, total - offset);
        if (wsids->number > 0)
        {
            std::copy_n(source + offset, wsids->number, wsids->integers);
        }
    }, [&] {
        return !wsids || !actualIds || (maxIds > 0 && start < total && !wsids->integers)
            ? GERROR_C_NULLPTR : GERROR_NONE;
    });
}

Gint ginqopenws(Gint maxIds, Gint start, Gintlist *wsids, Gint *actualIds)
{
    return inquireWorkstationIds(g_gksState.openWs, g_gksState.numOpenWs,
        maxIds, start, wsids, actualIds);
}

Gint ginqactivews(Gint maxIds, Gint start, Gintlist *wsids, Gint *actualIds)
{
    return inquireWorkstationIds(g_gksState.activeWs, g_gksState.numActiveWs,
        maxIds, start, wsids, actualIds);
}

Gint gcreateseg(Gint name)
{
    constexpr GFunction function = GFN_CREATE_SEGMENT;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC)
    {
        return reportError(GERROR_NOT_STATE_WSAC, function, g_errFile);
    }
    if (name < 1)
    {
        return reportError(GERROR_INVALID_SEGMENT_NAME, function, g_errFile);
    }
    if (g_segments.find(name) != g_segments.end())
    {
        return reportError(GERROR_SEGMENT_IN_USE, function, g_errFile);
    }
    try
    {
        const Gsegattr defaults{name, {{1, 0, 0}, {0, 1, 0}},
            GVISIBLE, GNORMAL, 0.0f, GUNDETECTABLE};
        const Gint *start = g_gksState.activeWs;
        std::shared_ptr<Segment> segment = std::make_shared<Segment>(
            Segment{defaults, std::vector<Gint>(start, start + g_gksState.numActiveWs)});
        g_segments.emplace(name, segment);
        g_openSegment = std::move(segment);
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_SEGMENT_STORAGE_OVERFLOW, function, g_errFile);
    }
    g_opState = GSGOP;
    recordSegment(*g_openSegment, gks::MetafileItem::CreateSegment, name);
    return GERROR_NONE;
}

Gint gcloseseg(void)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GSGOP)
    {
        return reportError(GERROR_NOT_STATE_SGOP, GFN_CLOSE_SEGMENT, g_errFile);
    }
    for (Gint wsId : g_openSegment->workstations)
    {
        if (GWSState *state = findWorkstation(wsId))
        {
            gks::flushTerminalSegmentMotion(*state->backend);
        }
    }
    recordSegment(*g_openSegment, gks::MetafileItem::CloseSegment);
    g_openSegment.reset();
    g_opState = GWSAC;
    return GERROR_NONE;
}

Gint ginqnameopenseg(Gint *name)
{
    if (g_opState != GSGOP)
    {
        return GERROR_NOT_STATE_SGOP;
    }
    if (!name)
    {
        return GERROR_C_NULLPTR;
    }
    *name = g_openSegment->attributes.seg;
    return GERROR_NONE;
}

static GError checkSegmentInquiry(Gint name)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (name < 1)
    {
        return GERROR_INVALID_SEGMENT_NAME;
    }
    return g_segments.find(name) != g_segments.end() ? GERROR_NONE : GERROR_SEGMENT_NOT_EXIST;
}

Gint ginqsegattr(Gint name, Gsegattr *value)
{
    if (const GError error = checkSegmentInquiry(name))
    {
        return error;
    }
    if (!value)
    {
        return GERROR_C_NULLPTR;
    }
    *value = g_segments.at(name)->attributes;
    return GERROR_NONE;
}

Gint ginqassocws(Gint name, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    if (const GError error = checkSegmentInquiry(name))
    {
        return error;
    }
    const std::vector<Gint> &workstations = g_segments.at(name)->workstations;
    return inquireWorkstationIds(workstations.data(), static_cast<Gint>(workstations.size()),
        maxIds, start, ids, count);
}

Gint ginqopst(Gopst *value)
{
    *value = g_opState;
    return GERROR_NONE;
}

Gint ginqpatheight(Gpoint *value)
{
    return inquireGKSValue(value, Gpoint{0, g_gksState.currentPatternSize.y});
}

Gint ginqpatrefpt(Gpoint *value)
{
    return inquireGKSValue(value, g_gksState.currentPatternRef);
}

Gint ginqpatwidth(Gpoint *value)
{
    return inquireGKSValue(value, Gpoint{g_gksState.currentPatternSize.x, 0});
}

Gint ginqtextpath(Gtxpath *value)
{
    return inquireGKSValue(value, g_gksState.currentTextPath);
}

Gint ginqtextalign(Gtxalign *value)
{
    return inquireGKSValue(value, g_gksState.currentTextAlign);
}

Gint ginqtextcolorind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentTextColorIndex);
}

Gint ginqtextfontprec(Gtxfp *value)
{
    return inquireGKSValue(value, g_gksState.currentTextFontPrec);
}

Gint ginqtextind(Gint *value)
{
    return inquireGKSValue(value, g_gksState.currentTextIndex);
}

Gint ginqwsmaxnum(Gwsmax *value)
{
    return inquireGKSValue(value, g_gksDescription.wsmax);
}

////////////////////////////////////////////////////////////////

Gint ginqcolorfacil(Gwstype wsType, Gint buffSize, Gint *numColorIndices, Gcofac *value)
{
    return inquireWorkstationType(wsType,
        [numColorIndices, value](const GWSDesc &desc)
        {
            *numColorIndices = desc.colorFacilities.colors;
            *value = desc.colorFacilities;
        });
}

Gint ginqdisplaysize(Gwstype wsType, Gdspsize *value)
{
    return inquireWorkstationType(wsType,
        [value](const GWSDesc &desc) { *value = desc.displaySpaceSize; });
}

Gint ginqfillfacil(Gwstype wsType, Gint buffSize, Gint *facilSize, Gflfac *value)
{
    return inquireWorkstationType(wsType,
        [buffSize, facilSize, value](const GWSDesc &desc)
        {
            value->n_interiors = desc.numAvailFillAreaIntStyles;
            std::copy_n(desc.availFillAreaIntStyles, desc.numAvailFillAreaIntStyles, value->interiors);
            *facilSize = desc.availFillAreaHatchStyles.number;
            std::copy_n(desc.availFillAreaHatchStyles.integers,
                std::max(0, std::min(buffSize, *facilSize)), value->hatches);
            value->predefined = desc.numFillAreaBundles;
        });
}

Gint ginqpredlinerep(Gwstype wsType, Gint index, Glnbundl *value)
{
    return inquirePredefined(wsType, index, 1,
        GERROR_INVALID_LINE_INDEX, GERROR_LINE_REP_NOT_PREDEFINED,
        [](const WorkstationType &) { return numOf(g_lineBundles); },
        [&](const WorkstationType &type) {
            *value = lineBundle(type, index);
        });
}

Gint ginqpredmarkerrep(Gwstype wsType, Gint index, Gmkbundl *value)
{
    return inquirePredefined(wsType, index, 1,
        GERROR_INVALID_MARKER_INDEX, GERROR_MARKER_REP_NOT_PREDEFINED,
        [](const WorkstationType &) { return numOf(g_markerBundles); },
        [&](const WorkstationType &) {
            *value = g_markerBundles[index - 1];
        });
}

Gint ginqpredtextrep(Gwstype wsType, Gint index, Gtxbundl *value)
{
    return inquirePredefined(wsType, index, 1,
        GERROR_INVALID_TEXT_INDEX, GERROR_TEXT_REP_NOT_PREDEFINED,
        [](const WorkstationType &) { return numOf(g_textBundles); },
        [&](const WorkstationType &) {
            *value = g_textBundles[index - 1];
        });
}

Gint ginqpredfillrep(Gwstype wsType, Gint index, Gflbundl *value)
{
    return inquirePredefined(wsType, index, 1,
        GERROR_INVALID_FILL_INDEX, GERROR_FILL_REP_NOT_PREDEFINED,
        [](const WorkstationType &) { return numOf(g_fillBundles); },
        [&](const WorkstationType &type) {
            *value = fillBundle(type, index);
        });
}

Gint ginqsegfacil(Gwstype wsType, Gint *priorities)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] {
        // Raster workstations retain the complete ordered scene and can
        // regenerate at every distinct priority value.
        *priorities = type->classification == GRASTER ? 0 : 1;
    }, [&] {
        if (!type)
        {
            return missingWorkstationTypeError(wsType);
        }
        if (type->category != GOUTPUT && type->category != GOUTIN)
        {
            return priorities ? GERROR_WS_NOT_OUTPUT_OUTIN : GERROR_C_NULLPTR;
        }
        return priorities ? GERROR_NONE : GERROR_C_NULLPTR;
    });
}

Gint ginqpatfacil(Gwstype wsType, Gint *predefined)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *predefined = type->predefinedPatterns; },
        [&] {
            if (!type)
            {
                return missingWorkstationTypeError(wsType);
            }
            return type->category == GWISS ? GERROR_WS_IS_WISS : GERROR_NONE;
        });
}

Gint ginqpredpatrep(Gwstype wsType, Gint index, Gint buffSize, Gptbundl *value)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { type->predefinedPattern(index, buffSize, *value); },
        [&] {
            if (!type)
            {
                return missingWorkstationTypeError(wsType);
            }
            if (type->category == GWISS)
            {
                return GERROR_WS_IS_WISS;
            }
            if (index < 1)
            {
                return static_cast<GError>(GERROR_INVALID_PATTERN_INDEX);
            }
            if (type->usesTekPanelPatterns && !gks::isTekColorPanelPattern(index))
            {
                return static_cast<GError>(GERROR_PATTERN_REP_NOT_PREDEFINED);
            }
            if (!type->predefinedPattern)
            {
                return static_cast<GError>(GERROR_PATTERN_NOT_SUPPORTED);
            }
            return static_cast<GError>(index <= type->predefinedPatterns
                ? GERROR_NONE : GERROR_PATTERN_REP_NOT_PREDEFINED);
        });
}

Gint ginqpredcolorrep(Gwstype wsType, Gint index, Gcobundl *value)
{
    return inquirePredefined(wsType, index, 0,
        GERROR_NEGATIVE_COLOR_INDEX, GERROR_COLOR_REP_NOT_PREDEFINED,
        [](const WorkstationType &type) { return type.description.colorFacilities.predefined; },
        [&](const WorkstationType &type) {
            *value = type.defaultColors[index];
        });
}

Gint ginqlinefacil(Gwstype wsType, Gint buffSize, Gint *numLineTypes, Glnfac *value)
{
    return inquireWorkstationType(wsType,
        [buffSize, numLineTypes, value](const GWSDesc &desc)
        {
            const Glnfac &facil = desc.lineFacilities;
            *numLineTypes = facil.types.number;
            const int numToCopy = std::min(buffSize, facil.types.number);
            std::copy_n(facil.types.integers, numToCopy, value->types.integers);
            value->widths = facil.widths;
            value->nom_width = facil.nom_width;
            value->min_width = facil.min_width;
            value->max_width = facil.max_width;
            value->predefined = facil.predefined;
        });
}

Gint ginqmarkerfacil(Gwstype wsType, Gint buffSize, Gint *numMarkerTypes, Gmkfac *value)
{
    return inquireWorkstationType(wsType,
        [buffSize, numMarkerTypes, value](const GWSDesc &desc)
        {
            const Gmkfac &facil = desc.markerFacilities;
            *numMarkerTypes = facil.types.number;
            const int numToCopy = std::min(buffSize, facil.types.number);
            value->types.number = numToCopy;
            std::copy_n(facil.types.integers, numToCopy, value->types.integers);
            value->sizes = facil.sizes;
            value->nom_size = facil.nom_size;
            value->min_size = facil.min_size;
            value->max_size = facil.max_size;
            value->predefined = facil.predefined;
        });
}

Gint ginqtextfacil(Gwstype wsType, Gint buffSize, Gint *numFontPrecs, Gtxfac *value)
{
    return inquireWorkstationType(wsType,
        [buffSize, numFontPrecs, value](const GWSDesc &desc)
        {
            const Gtxfac &facil = desc.textFacilities;
            const std::vector<Gtxfp> &hershey = gks::hersheyStrokeFacilities(facil);
            const Gint additional = static_cast<Gint>(hershey.size());
            const Gint nativeCount = std::clamp(buffSize, 0, facil.fps);
            const Gint hersheyCount = std::clamp(buffSize - nativeCount, 0, additional);
            value->fps = nativeCount + hersheyCount;
            std::copy_n(facil.fp_list, nativeCount, value->fp_list);
            if (hersheyCount > 0)
            {
                std::copy_n(hershey.begin(), hersheyCount, value->fp_list + nativeCount);
            }
            Gint outlineCount = 0;
            if (gks::hasStrokePrecision(facil))
            {
                const Gint remaining = std::max(0, buffSize) - value->fps;
                outlineCount = gks::listOutlineFonts(remaining,
                    remaining > 0 ? value->fp_list + value->fps : nullptr);
                value->fps += std::min(remaining, outlineCount);
            }
            *numFontPrecs = facil.fps + additional + outlineCount;
            value->heights = facil.heights;
            value->min_ht = facil.min_ht;
            value->max_ht = facil.max_ht;
            value->expansions = facil.expansions;
            value->min_exp = facil.min_exp;
            value->max_exp = facil.max_exp;
            value->predefined = facil.predefined;
        });
}

Gint ginqmaxwssttables(Gwstype wsType, Gwstables *value)
{
    return inquireWorkstationType(wsType,
        [value](const GWSDesc &desc) { *value = desc.tableSizes; });
}

////////////////////////////////////////////////////////////////

Gint gselntran(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentTransform, value, GFN_SELECT_NORMALIZATION_TRANSFORMATION,
        [value] { return value < 0 || value > g_gksDescription.numTrans ? GERROR_INVALID_TRAN_NUM : GERROR_NONE; });
}

Gint gsetasf(Gasfs *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.asfs, value, GFN_SET_ASPECT_SOURCE_FLAGS, [value]
    {
        const Gasfs &flags = *value;
        const Gasf aspects[]{flags.ln_type, flags.ln_width, flags.ln_color,
            flags.mk_type, flags.mk_size, flags.mk_color,
            flags.tx_fp, flags.tx_exp, flags.tx_space, flags.tx_color,
            flags.fl_inter, flags.fl_style, flags.fl_color};
        return std::all_of(std::begin(aspects), std::end(aspects),
            [](Gasf flag) { return flag == GBUNDLED || flag == GINDIVIDUAL; })
            ? GERROR_NONE : GERROR_INVALID_ENUM;
    });
}

Gint gsetcharexpan(Gfloat value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentCharExpandFactor, value, GFN_SET_CHARACTER_EXPANSION_FACTOR,
        [value] { return value > 0.0f && std::isfinite(value) ? GERROR_NONE : GERROR_CHAR_EXPANSION_NOT_POSITIVE; });
}

Gint gsetcharheight(Gfloat value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    const Gint status = setGksValue(g_gksState.currentCharHeight, value, GFN_SET_CHARACTER_HEIGHT,
        [value] { return value > 0.0f && std::isfinite(value)
            ? GERROR_NONE : GERROR_CHAR_HEIGHT_NOT_POSITIVE; });
    if (status == GERROR_NONE)
    {
        g_gksState.currentCharWidth = value;
    }
    return status;
}

Gint gsetcharspace(Gfloat value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentCharSpacing, value, GFN_SET_CHARACTER_SPACING,
        [value] { return std::isfinite(value) ? GERROR_NONE : GERROR_MATH_ERROR; });
}

Gint gsetcharup(Gpoint *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    const double length = value ? std::hypot(static_cast<double>(value->x), value->y) : 0;
    const Gint status = setGksValue(g_gksState.currentCharUp, value, GFN_SET_CHARACTER_UP_VECTOR,
        [value, length]
        {
            if (!value)
            {
                return GERROR_C_NULLPTR;
            }
            return length > 0.0 && std::isfinite(length)
                ? GERROR_NONE : GERROR_CHAR_UP_LENGTH_ZERO;
        });
    if (status == GERROR_NONE)
    {
        g_gksState.currentCharBase = {static_cast<Gfloat>(value->y / length),
            static_cast<Gfloat>(-value->x / length)};
    }
    return status;
}

Gint gsetclip(Gclip value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.clipping, value, GFN_SET_CLIPPING_INDICATOR);
}

static Gint setPrimitiveColorIndex(Gint &current, Gint value, GFunction function)
{
    return setGksValue(current, value, function,
        [value] { return value < 0 ? GERROR_NEGATIVE_COLOR_INDEX : GERROR_NONE; });
}

Gint gsetfillcolorind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setPrimitiveColorIndex(g_gksState.currentFillColorIndex, value, GFN_SET_FILL_AREA_COLOR_INDEX);
}

Gint gsetfillind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentFillIndex, value, GFN_SET_FILL_AREA_INDEX,
        [value] { return value < 1 ? GERROR_INVALID_FILL_INDEX : GERROR_NONE; });
}

Gint gsetfillstyle(Gflinter value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentFillStyle, value, GFN_SET_FILL_AREA_INTERIOR_STYLE,
        [value] { return value >= GHOLLOW && value <= GHATCH ? GERROR_NONE : GERROR_INVALID_ENUM; });
}

Gint gsetfillstyleind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentFillStyleIndex, value, GFN_SET_FILL_AREA_STYLE_INDEX,
        [value] { return value == 0 ? GERROR_FILL_STYLE_ZERO : GERROR_NONE; });
}

Gint gsetlinecolorind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setPrimitiveColorIndex(g_gksState.currentLineColorIndex, value, GFN_SET_POLYLINE_COLOR_INDEX);
}

Gint gsetlineind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentLineIndex, value, GFN_SET_POLYLINE_INDEX,
        [value] { return value < 1 ? GERROR_INVALID_LINE_INDEX : GERROR_NONE; });
}

Gint gsetlinetype(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentLineType, value, GFN_SET_LINETYPE,
        [value] { return value == 0 ? GERROR_LINE_TYPE_ZERO : GERROR_NONE; });
}

Gint gsetlinewidth(Gfloat value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentLineWidthScale, value, GFN_SET_LINE_WIDTH_SCALE_FACTOR,
        [value] { return value >= 0 && std::isfinite(value) ? GERROR_NONE : GERROR_NEGATIVE_LINE_WIDTH; });
}

Gint gsetpatsize(Gpoint *size)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentPatternSize, size, GFN_SET_PATTERN_SIZE,
        [size] { return size->x > 0 && size->y > 0 && std::isfinite(size->x) && std::isfinite(size->y)
            ? GERROR_NONE : GERROR_PATTERN_SIZE_NOT_POSITIVE; });
}

Gint gsetpatrefpt(Gpoint *reference)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentPatternRef, reference, GFN_SET_PATTERN_REFERENCE_POINT,
        [reference] { return std::isfinite(reference->x) && std::isfinite(reference->y)
            ? GERROR_NONE : GERROR_MATH_ERROR; });
}

Gint gsetmarkercolorind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setPrimitiveColorIndex(g_gksState.currentMarkerColorIndex, value, GFN_SET_POLYMARKER_COLOR_INDEX);
}

Gint gsetmarkerind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentMarkerIndex, value, GFN_SET_POLYMARKER_INDEX,
        [value] { return value < 1 ? GERROR_INVALID_MARKER_INDEX : GERROR_NONE; });
}

Gint gsetmarkersize(Gfloat value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentMarkerSize, value, GFN_SET_MARKER_SIZE_SCALE_FACTOR,
        [value] { return value >= 0 && std::isfinite(value) ? GERROR_NONE : GERROR_NEGATIVE_MARKER_SIZE; });
}

Gint gsetmarkertype(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentMarkerType, value, GFN_SET_MARKER_TYPE,
        [value] { return value == 0 ? GERROR_MARKER_TYPE_ZERO : GERROR_NONE; });
}

Gint gsettextpath(Gtxpath value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentTextPath, value, GFN_SET_TEXT_PATH,
        [value] { return value >= GTP_RIGHT && value <= GTP_DOWN
            ? GERROR_NONE : GERROR_INVALID_ENUM; });
}

Gint gsettextalign(Gtxalign *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentTextAlign, value, GFN_SET_TEXT_ALIGNMENT,
        [value] { return value->hor >= GAH_NORMAL && value->hor <= GAH_RIGHT
            && value->ver >= GAV_NORMAL && value->ver <= GAV_BOTTOM
            ? GERROR_NONE : GERROR_INVALID_ENUM; });
}

Gint gsettextcolorind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setPrimitiveColorIndex(g_gksState.currentTextColorIndex, value, GFN_SET_TEXT_COLOR_INDEX);
}

Gint gsettextfontprec(Gtxfp *fontPrec)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentTextFontPrec, fontPrec, GFN_SET_TEXT_FONT_AND_PRECISION,
        [fontPrec]
        {
            if (fontPrec->font == 0)
            {
                return GERROR_TEXT_FONT_ZERO;
            }
            if (fontPrec->prec < GP_STRING || fontPrec->prec > GP_STROKE)
            {
                return GERROR_INVALID_ENUM;
            }
            if (gks::isOutlineFontId(fontPrec->font)
                && (fontPrec->prec != GP_STROKE || !gks::findOutlineFont(fontPrec->font)))
            {
                return GERROR_FONT_PREC_NOT_SUPPORTED;
            }
            return GERROR_NONE;
        });
}

Gint gsettextind(Gint value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.currentTextIndex, value, GFN_SET_TEXT_INDEX,
        [value] { return value < 1 ? GERROR_INVALID_TEXT_INDEX : GERROR_NONE; });
}

static Gint setNormalizationLimits(Gint number, Glimit *value,
    Glimit Gtran::*limits, GFunction function)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Glimit checked{};
    const Gint status = setGksValue(checked, value, function, [&] {
        if (number < 1 || number > g_gksDescription.numTrans)
        {
            return GERROR_INVALID_TRAN_NUM;
        }
        if (!rectIsValid(value))
        {
            return GERROR_INVALID_RECT;
        }
        if (limits == &Gtran::v && !rectIsWithinUnitSquare(value))
        {
            return GERROR_VIEWPORT_NOT_IN_NDC;
        }
        return GERROR_NONE;
    });
    if (status == GERROR_NONE)
    {
        g_gksState.transforms[number - 1].*limits = checked;
    }
    return status;
}

Gint gsetviewport(Gint transform, Glimit *value)
{
    return setNormalizationLimits(transform, value, &Gtran::v, GFN_SET_VIEWPORT);
}

Gint gsetwindow(Gint tranId, Glimit *value)
{
    return setNormalizationLimits(tranId, value, &Gtran::w, GFN_SET_WINDOW);
}

////////////////////////////////////////////////////////////////

static Gint openWorkstation(Gint wsId, const Gconn *connId, Gwstype wsType,
    bool preserve, GFunction function)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL)
    {
        reportError(GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP, function, g_errFile);
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    const WorkstationType *type = findWorkstationType(wsType);
    if (!type)
    {
        const GError error = missingWorkstationTypeError(wsType);
        reportError(error, function, g_errFile);
        return error;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, function, g_errFile);
        return GERROR_INVALID_WSID;
    }
    if (wsIsOpen(wsId))
    {
        reportError(GERROR_WS_IS_OPEN, function, g_errFile);
        return GERROR_WS_IS_OPEN;
    }

    if (preserve && !type->openPreserving)
    {
        return reportError(GERROR_ESCAPE_NOT_SUPPORTED, function, g_errFile);
    }

    if (wsType == GWSTYPE_WISS
        && std::any_of(std::begin(g_wsState), std::end(g_wsState),
            [](const GWSState &ws) { return ws.backend && ws.type == GWSTYPE_WISS; }))
    {
        return reportError(GERROR_WISS_ALREADY_OPEN, function, g_errFile);
    }

    if (g_gksState.numOpenWs == g_gksDescription.wsmax.open)
    {
        reportError(GERROR_MAX_OPEN_WS_EXCEEDED, function, g_errFile);
        return GERROR_MAX_OPEN_WS_EXCEEDED;
    }

    GWSState *const slot = std::find_if(std::begin(g_wsState), std::end(g_wsState),
        [](const GWSState &ws) { return !ws.backend; });
    GWSState &state = *slot;
    state = initialWsState();
    state.id = wsId;
    state.hasConnection = connId != nullptr;
    state.connection = connId ? connId : "";
    state.type = wsType;
    state.deferral = type->defaultDeferral;
    if (wsType == GWSTYPE_HP2393A || wsType == GWSTYPE_HP2397A
        || wsType == GWSTYPE_HP2623A || wsType == GWSTYPE_HP2627A || wsType == GWSTYPE_HP2648A)
    {
        state.patterns[1] = gks::hp2393aDefaultPattern();
    }
    for (Gint index = 1; index <= numOf(g_fillBundles); ++index)
    {
        state.fillBundles[index] = fillBundle(*type, index);
    }
    for (Gint index = 1; index <= numOf(g_textBundles); ++index)
    {
        state.textBundles[index] = g_textBundles[index - 1];
    }
    for (Gint index = 1; index <= numOf(g_markerBundles); ++index)
    {
        state.markerBundles[index] = g_markerBundles[index - 1];
    }
    for (Gint index = 1; index <= numOf(g_lineBundles); ++index)
    {
        state.lineBundles[index] = lineBundle(*type, index);
    }
    const gks::WorkstationFactory &open = g_testWorkstationFactory && type->category != GWISS
        ? g_testWorkstationFactory : (preserve ? type->openPreserving : type->open);
    state.backend = open(state.hasConnection ? state.connection.c_str() : nullptr);
    if (!state.backend)
    {
        state = {};
        reportError(GERROR_WS_CANT_OPEN, function, g_errFile);
        return GERROR_WS_CANT_OPEN;
    }

    const Gint valuators = state.backend->valuatorCount(type->inputDevices.valuator);
    try
    {
        state.input.valuators.resize(std::max<Gint>(0, valuators));
    }
    catch (const std::bad_alloc &)
    {
        state = {};
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
    state.colorCount = state.backend->realizableColorCount().value_or(type->description.colorFacilities.colors);
    state.colorTable = gks::makeWorkstationColorTable(state.colorCount,
        type->defaultColors, type->description.colorFacilities.predefined);
    state.deviceViewport = type->defaultViewport;
    if (const std::optional<Gipoint> size = state.backend->rasterSize())
    {
        state.deviceViewport = {0, size->x - 1.0f, 0, size->y - 1.0f};
    }
    state.nativeDisplayViewport = state.deviceViewport;
    state.transform.request.v = state.deviceViewport;
    state.transform.current.v = state.deviceViewport;
    state.backend->setViewport(state.deviceViewport);

    g_gksState.openWs[g_gksState.numOpenWs++] = wsId;
    if (g_opState == GGKOP)
    {
        g_opState = GWSOP;
    }
    return GERROR_NONE;
}

Gint gopenws(Gint wsId, const Gconn *connId, Gwstype wsType)
{
    return openWorkstation(wsId, connId, wsType, false, GFN_OPEN_WORKSTATION);
}

Gint gclosews(Gint wsId)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, GFN_CLOSE_WORKSTATION, g_errFile);
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, GFN_CLOSE_WORKSTATION, g_errFile);
        return GERROR_INVALID_WSID;
    }
    if (wsIsActive(wsId))
    {
        reportError(GERROR_WS_IS_ACTIVE, GFN_CLOSE_WORKSTATION, g_errFile);
        return GERROR_WS_IS_ACTIVE;
    }
    if (!wsIsOpen(wsId))
    {
        reportError(GERROR_WS_NOT_OPEN, GFN_CLOSE_WORKSTATION, g_errFile);
        return GERROR_WS_NOT_OPEN;
    }

    GWSState &state = *findWorkstation(wsId);
    if (gks::RequestInput *input = state.backend->requestInput())
    {
        input->stopContinuousInput();
    }
    const bool closed = state.backend->close();
    g_gksState.inputQueue.closeWorkstation(wsId);
    const bool overflow = g_gksState.inputQueue.takeOverflowError();
    removeWorkstationSegments(wsId);
    state.backend.reset();
    state = {};
    removeWorkstationId(g_gksState.openWs, g_gksState.numOpenWs, wsId);
    if (g_gksState.numOpenWs == 0)
    {
        g_opState = GGKOP;
    }
    if (overflow)
    {
        reportError(GERROR_INPUT_QUEUE_OVERFLOW, GFN_CLOSE_WORKSTATION, g_errFile);
    }
    if (!closed)
    {
        reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_CLOSE_WORKSTATION, g_errFile);
        return GERROR_IO_ERROR_WHILE_WRITING_WS;
    }
    return overflow ? GERROR_INPUT_QUEUE_OVERFLOW : GERROR_NONE;
}

////////////////////////////////////////////////////////////////

Gint gactivatews(Gint wsId)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSOP && g_opState != GWSAC)
    {
        reportError(GERROR_NOT_STATE_WSOP_WSAC, GFN_ACTIVATE_WORKSTATION, g_errFile);
        return GERROR_NOT_STATE_WSOP_WSAC;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, GFN_ACTIVATE_WORKSTATION, g_errFile);
        return GERROR_INVALID_WSID;
    }
    if (!wsIsOpen(wsId))
    {
        reportError(GERROR_WS_NOT_OPEN, GFN_ACTIVATE_WORKSTATION, g_errFile);
        return GERROR_WS_NOT_OPEN;
    }
    if (wsIsActive(wsId))
    {
        reportError(GERROR_WS_IS_ACTIVE, GFN_ACTIVATE_WORKSTATION, g_errFile);
        return GERROR_WS_IS_ACTIVE;
    }

    if (findWorkstationType(findWorkstation(wsId)->type)->category == GMI)
    {
        return reportError(GERROR_WS_IS_MI, GFN_ACTIVATE_WORKSTATION, g_errFile);
    }
    if (g_gksState.numActiveWs >= g_gksDescription.wsmax.active)
    {
        return reportError(GERROR_MAX_ACTIVE_WS_EXCEEDED, GFN_ACTIVATE_WORKSTATION, g_errFile);
    }

    g_gksState.activeWs[g_gksState.numActiveWs] = wsId;
    ++g_gksState.numActiveWs;
    g_opState = GWSAC;
    return GERROR_NONE;
}

static bool workstationNeedsRegeneration(const GWSState &state)
{
    return state.redrawNeeded || state.transform.wstus == GPENDING;
}

static void commitWorkstationTransform(GWSState &state)
{
    state.transform.current = state.transform.request;
    state.backend->setViewport(nativeWorkstationTransform(state, state.transform.current).v);
    state.transform.wstus = GNOTPENDING;
    state.redrawNeeded = false;
}

static void markResidentPictureUnknown(GWSState &state)
{
    if (state.backend->supportsResidentSegments())
    {
        state.residentSegmentIds = {};
        state.residentDefinitions.clear();
        state.residentPickIds.clear();
        state.residentSegmentRecovery = true;
        state.residentPictureCurrent = false;
        state.redrawNeeded = true;
    }
}

Gint gclearws(Gint wsId, Gclrflag flag)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSOP && g_opState != GWSAC)
    {
        reportError(GERROR_NOT_STATE_WSOP_WSAC, GFN_CLEAR_WORKSTATION, g_errFile);
        return GERROR_NOT_STATE_WSOP_WSAC;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, GFN_CLEAR_WORKSTATION, g_errFile);
        return GERROR_INVALID_WSID;
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        reportError(GERROR_WS_NOT_OPEN, GFN_CLEAR_WORKSTATION, g_errFile);
        return GERROR_WS_NOT_OPEN;
    }
    if (findWorkstationType(state->type)->category == GMI)
    {
        return reportError(GERROR_WS_IS_MI, GFN_CLEAR_WORKSTATION, g_errFile);
    }
    if (!state->backend->clear(flag))
    {
        markResidentPictureUnknown(*state);
        reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_CLEAR_WORKSTATION, g_errFile);
        return GERROR_IO_ERROR_WHILE_WRITING_WS;
    }
    state->primitives.clear();
    state->residentSegmentIds = {};
    state->residentDefinitions.clear();
    state->residentPickIds.clear();
    state->residentSegmentRecovery = false;
    state->residentPictureCurrent = false;
    state->pendingUnretainedOutput = false;
    state->presentedUnretainedOutput = false;
    removeWorkstationSegments(wsId);
    commitWorkstationTransform(*state);
    return GERROR_NONE;
}

Gint gdeactivatews(Gint wsId)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC)
    {
        reportError(GERROR_NOT_STATE_WSAC, GFN_DEACTIVATE_WORKSTATION, g_errFile);
        return GERROR_NOT_STATE_WSAC;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, GFN_DEACTIVATE_WORKSTATION, g_errFile);
        return GERROR_INVALID_WSID;
    }
    if (!wsIsActive(wsId))
    {
        reportError(GERROR_WS_NOT_ACTIVE, GFN_DEACTIVATE_WORKSTATION, g_errFile);
        return GERROR_WS_NOT_ACTIVE;
    }

    removeWorkstationId(g_gksState.activeWs, g_gksState.numActiveWs, wsId);
    if (g_gksState.numActiveWs == 0)
    {
        g_opState = GWSOP;
    }
    return GERROR_NONE;
}

namespace
{
void drawPrimitive(gks::Workstation &backend, const RetainedPolyline &line,
    const Gtran &transform)
{
    const Gfloat width = line.widthInNdc
        ? line.widthScale * gks::workstationScale(transform) : line.widthScale;
    if (line.curve)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale) || !gks::finiteGdp(*line.curve))
        {
            return;
        }
        if (backend.drawGdp(*line.curve, transform, {line.lineType, line.colorIndex, width},
                line.clip ? &*line.clip : nullptr)
            || line.curve->identifier == GGDP_TEK4014_INTENSITY_POINT)
        {
            return;
        }
        const std::vector<Gpoint> points = gks::flattenGdp(*line.curve, scale);
        const Glimit &bounds = line.clip ? *line.clip : transform.w;
        gks::forEachClippedPolyline(points, bounds, [&](const std::vector<Gpoint> &path) {
            backend.polyline(path, transform, line.lineType, line.colorIndex, width,
                line.clip ? &*line.clip : nullptr);
        });
        return;
    }
    backend.polyline(line.points, transform, line.lineType, line.colorIndex,
        width, line.clip ? &*line.clip : nullptr);
}

void drawPrimitive(gks::Workstation &backend, const RetainedPolymarker &markers,
    const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    if (!(scale > 0.0f))
    {
        return;
    }

    const Gfloat nominalRadius = markers.type == GMK_DOT ? 0.5f : gks::nominalMarkerRadius;
    const Gfloat deviceRadius = std::max(1.0f, std::min(gks::maxMarkerRadius,
        markers.sizeInNdc ? markers.size * scale * 0.5f : nominalRadius * markers.size));
    const Gfloat radius = deviceRadius / scale;
    if (!std::isfinite(radius) || radius <= 0.0f)
    {
        return;
    }

    const gks::PolylineVisitor drawStroke = [&](const std::vector<Gpoint> &stroke)
    {
        backend.polyline(stroke, transform, GLN_SOLID, markers.colorIndex, 1.0f, nullptr);
    };
    gks::PolylineVisitor submitStroke = drawStroke;
    if (markers.clip)
    {
        submitStroke = [&](const std::vector<Gpoint> &stroke)
        {
            gks::forEachClippedPolyline(stroke, *markers.clip, drawStroke);
        };
    }
    const Glimit *clip = markers.clip ? &*markers.clip : nullptr;
    for (std::size_t index = 0; index < markers.centers.size();)
    {
        if (markers.type == GMK_DOT && !markers.sizeInNdc)
        {
            const std::size_t drawn = backend.drawDotBatch(markers.centers.data() + index,
                markers.centers.size() - index, transform, clip, markers.colorIndex);
            if (drawn != 0)
            {
                index += drawn;
                continue;
            }
        }
        const Gpoint &center = markers.centers[index++];
        if (!backend.drawOrientedMarker(center, transform, clip,
                markers.type, markers.sizeInNdc ? deviceRadius / nominalRadius : markers.size,
                markers.colorIndex, deviceRadius, markers.markerUp))
        {
            gks::forEachMarkerStroke(center, markers.type, radius, submitStroke, markers.markerUp);
        }
    }
}

void drawPrimitive(gks::Workstation &backend, const gks::Text &text, const Gtran &transform)
{
    if (!gks::drawOutlineText(backend, text, transform))
    {
        backend.drawText(text, transform);
    }
}

void drawPrimitive(gks::Workstation &backend, const gks::FillArea &area, const Gtran &transform)
{
    if (area.curve)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale) || !gks::finiteGdp(*area.curve))
        {
            return;
        }
        if (backend.fillGdp(*area.curve, transform, area)
            || area.curve->identifier == GGDP_AED_BOUNDARY_FILL)
        {
            return;
        }
        gks::FillArea flattened = area;
        flattened.curve.reset();
        if (area.curve->identifier == GGDP_RING)
        {
            std::array<std::vector<Gpoint>, 2> parts = area.interior == GHOLLOW
                ? gks::ringContours(*area.curve, scale) : gks::ringFillPolygons(*area.curve, scale);
            for (std::vector<Gpoint> &points : parts)
            {
                flattened.points = std::move(points);
                backend.fillArea(flattened, transform);
            }
            return;
        }
        flattened.points = gks::flattenGdp(*area.curve, scale);
        backend.fillArea(flattened, transform);
        return;
    }
    backend.fillArea(area, transform);
}

void drawPrimitive(gks::Workstation &backend, const gks::CellArray &array, const Gtran &transform)
{
    backend.cellArray(array, transform);
}

void drawRetainedPrimitive(gks::Workstation &backend, const RetainedPrimitive &primitive,
    const Gtran &transform)
{
    std::visit([&](const auto &value) { drawPrimitive(backend, value, transform); }, primitive);
}

void drawPictureEntry(GWSState &state, const PictureEntry &entry, const Gtran &transform);
void drawSegmentHighlights(GWSState &state, const Gtran &transform);
void drawPlacedPictureEntry(gks::Workstation &backend, const GWSState &state,
    const PictureEntry &entry, const Gtran &transform);

bool canScheduleMotion(const PictureEntry &entry)
{
    if (!entry.segment || entry.segment->attributes.vis != GVISIBLE
        || !entry.fileStroke.isDefault() || entry.hpPresentation)
    {
        return false;
    }
    const RetainedPolyline *line = std::get_if<RetainedPolyline>(&entry.primitive);
    return (line && !line->curve) || std::holds_alternative<RetainedPolymarker>(entry.primitive);
}

void drawHostSegments(GWSState &state, const std::vector<const PictureEntry *> &ordered,
    const Gtran &transform)
{
    const bool scheduling = state.backend->schedulesSegmentMotion();
    for (std::size_t index = 0; index < ordered.size();)
    {
        const PictureEntry &first = *ordered[index++];
        if (!scheduling || !canScheduleMotion(first))
        {
            drawPictureEntry(state, first, transform);
            continue;
        }

        const std::size_t begin = index - 1;
        while (index < ordered.size() && ordered[index]->segment == first.segment
            && canScheduleMotion(*ordered[index]))
        {
            ++index;
        }
        if (index - begin == 1)
        {
            drawPictureEntry(state, first, transform);
            continue;
        }

        std::vector<gks::SegmentMotionDraw> draws;
        draws.reserve(index - begin);
        for (std::size_t item = begin; item < index; ++item)
        {
            const PictureEntry *entry = ordered[item];
            draws.emplace_back([&state, entry, &transform](gks::Workstation &target) {
                drawPlacedPictureEntry(target, state, *entry, transform);
            });
        }
        state.backend->drawSegmentMotion(draws);
    }
}

bool reserveResidentSegmentIds(GWSState &state, const std::vector<const PictureEntry *> &ordered)
{
    if (state.residentSegmentRecovery || !state.backend->supportsResidentSegments())
    {
        return false;
    }
    const gks::ResidentSegmentIdRange range = state.backend->residentSegmentIdRange();
    ResidentSegmentIds reservation = state.residentSegmentIds;
    for (const PictureEntry *entry : ordered)
    {
        const Gsegattr &attributes = entry->segment->attributes;
        if (attributes.vis == GVISIBLE && !reservation.reserve(attributes.seg, range))
        {
            return false;
        }
    }
    state.residentSegmentIds = std::move(reservation);
    return true;
}

bool drawResidentSegments(GWSState &state, const std::vector<const PictureEntry *> &ordered,
    const Gtran &transform)
{
    const Segment *active = nullptr;
    const Gint pickIdLimit = gks::terminalResidentPickIdLimit(*state.backend);
    for (const PictureEntry *entry : ordered)
    {
        const Segment *segment = entry->segment.get();
        if (segment->attributes.vis == GINVISIBLE)
        {
            continue;
        }
        if (segment != active)
        {
            Gsegattr native = segment->attributes;
            native.seg = state.residentSegmentIds.at(native.seg);
            if ((active && !state.backend->endResidentSegment())
                || !state.backend->beginResidentSegment(native))
            {
                return false;
            }
            PrimitiveTransform basis{};
            std::copy_n(native.segtran[0], 3, basis.matrix[0]);
            std::copy_n(native.segtran[1], 3, basis.matrix[1]);
            state.residentDefinitions.emplace(native.seg, basis);
            active = segment;
        }
        if (pickIdLimit > 0)
        {
            const Gint residentId = state.residentSegmentIds.at(segment->attributes.seg);
            const std::optional<Gint> id = state.residentPickIds[residentId].assign(
                entry->pickIdentifier, pickIdLimit);
            if (!id)
            {
                return false;
            }
            gks::selectTerminalResidentPickId(*state.backend, *id);
        }
        drawPictureEntry(state, *entry, transform);
    }
    return !active || state.backend->endResidentSegment();
}

void drawNonsegmentPicture(GWSState &state, const Gtran &transform, bool segmentsOnly)
{
    if (segmentsOnly)
    {
        return;
    }
    for (const PictureEntry &entry : state.primitives)
    {
        if (!entry.segment)
        {
            drawPictureEntry(state, entry, transform);
        }
    }
}

bool regenerateWorkstation(GWSState &state, bool segmentsOnly, bool &regenerated)
{
    if (recordsGksm(state) || isWiss(state))
    {
        return true;
    }
    Gipoint size{};
    if (!state.backend->prepareRegeneration(size))
    {
        return false;
    }
    if (size.x > 0 && size.y > 0)
    {
        state.nativeDisplayViewport = {0.0f, size.x - 1.0f, 0.0f, size.y - 1.0f};
        if (!state.logicalDisplayExtent)
        {
            state.deviceViewport = state.nativeDisplayViewport;
        }
        if (state.useDefaultViewport)
        {
            state.transform.request.v = state.deviceViewport;
        }
        state.redrawNeeded = true;
    }

    if (!workstationNeedsRegeneration(state))
    {
        return true;
    }

    if (!state.backend->clearForRegeneration())
    {
        return false;
    }
#if defined(GKS_X11) || defined(GKS_WIN32) || defined(GKS_DIRECT2D)
    setBackendDisplayScale(state);
#endif
    const Gtran transform = nativeWorkstationTransform(state, state.transform.request);
    std::vector<const PictureEntry *> ordered;
    for (const PictureEntry &entry : state.primitives)
    {
        if (entry.segment)
        {
            ordered.push_back(&entry);
        }
    }
    std::stable_sort(ordered.begin(), ordered.end(),
        [](const PictureEntry *left, const PictureEntry *right) {
            return left->segment->attributes.pri < right->segment->attributes.pri;
        });
    state.residentDefinitions.clear();
    state.residentPickIds.clear();
    drawNonsegmentPicture(state, transform, segmentsOnly);
    const bool attemptResident = reserveResidentSegmentIds(state, ordered);
    const bool usedResident = attemptResident && drawResidentSegments(state, ordered, transform);
    if (attemptResident && !usedResident)
    {
        if (!state.backend->clearForRegeneration())
        {
            return false;
        }
        state.residentDefinitions.clear();
        state.residentPickIds.clear();
        drawNonsegmentPicture(state, transform, segmentsOnly);
    }
    if (!usedResident)
    {
        drawHostSegments(state, ordered, transform);
    }
    const bool nativeHighlighting = usedResident && gks::tekSupportsSegmentHighlighting(state.type);
    if (!nativeHighlighting)
    {
        drawSegmentHighlights(state, transform);
    }
    state.residentPictureCurrent = usedResident && !ordered.empty()
        && (nativeHighlighting || std::none_of(ordered.begin(), ordered.end(), [](const PictureEntry *entry) {
            return entry->segment->attributes.hilight == GHIGHLIGHTED;
        }))
        && (segmentsOnly || ordered.size() == state.primitives.size());
    regenerated = true;
    return true;
}

void discardPresentedOutput(GWSState &state, bool regenerated, bool segmentsOnly)
{
    if (regenerated)
    {
        state.presentedUnretainedOutput = false;
    }
    if (!std::exchange(state.pendingUnretainedOutput, false))
    {
        return;
    }
    const std::vector<PictureEntry>::iterator retained = std::remove_if(
        state.primitives.begin(), state.primitives.end(), [](const PictureEntry &entry)
        {
            return entry.discardAfterPresentation;
        });
    if (retained != state.primitives.end())
    {
        state.primitives.erase(retained, state.primitives.end());
        state.presentedUnretainedOutput = !regenerated || !segmentsOnly;
    }
}

Gint updateWorkstation(GWSState &state, bool perform, GFunction function,
    bool segmentsOnly = false)
{
    bool regenerated = false;
    bool updated = (!perform || regenerateWorkstation(state, segmentsOnly, regenerated))
        && state.backend->update();
#ifdef GKS_HAVE_DIRECT2D
    if (!updated && state.type == GWSTYPE_DIRECT2D && gks::direct2dNeedsRecovery(*state.backend))
    {
        updated = regenerateWorkstation(state, segmentsOnly, regenerated) && state.backend->update();
    }
#endif
    if (!updated)
    {
        markResidentPictureUnknown(state);
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
    }
    if (regenerated)
    {
        state.residentSegmentRecovery = false;
    }
    if (perform)
    {
        commitWorkstationTransform(state);
    }
    discardPresentedOutput(state, regenerated, segmentsOnly);
#if defined(GKS_X11)
    if (regenerated && (state.type == GWSTYPE_X11 || state.type == GWSTYPE_X11_DIALS))
    {
        gks::notifyX11Regeneration(*state.backend);
    }
#endif
#if defined(GKS_WIN32)
    if (regenerated && state.type == GWSTYPE_WIN32)
    {
        gks::notifyWin32Regeneration(*state.backend);
    }
#endif
#if defined(GKS_DIRECT2D)
    if (regenerated && state.type == GWSTYPE_DIRECT2D)
    {
        gks::notifyDirect2dRegeneration(*state.backend);
    }
#endif
    return GERROR_NONE;
}

Gint inputInteractionWs = -1;

bool presentBeforeInteraction(const GWSState &state, Gint wsId)
{
    return wsId >= 0 && (state.deferral.defmode == GBNIG
        || (state.deferral.defmode == GBNIL && state.id == wsId));
}

Gint presentPendingOutput(GWSState &state, GFunction function)
{
    const bool regenerate = state.deferral.irgmode == GALLOWED
        && workstationNeedsRegeneration(state);
    return updateWorkstation(state, regenerate, function);
}

Gint presentWorkstationOutput(GWSState &state, GFunction function)
{
    if (isWiss(state) || (state.deferral.defmode != GASAP
        && !presentBeforeInteraction(state, inputInteractionWs)))
    {
        return GERROR_NONE;
    }
    return presentPendingOutput(state, function);
}

Gint presentImmediateOutput(GFunction function)
{
    Gint result = GERROR_NONE;
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        const Gint error = presentWorkstationOutput(state, function);
        if (result == GERROR_NONE)
        {
            result = error;
        }
    }
    return result;
}
} // namespace

gks::InputInteraction::InputInteraction(Gint wsId, GFunction function)
    : previous(inputInteractionWs)
{
    for (Gint i = 0; i < g_gksState.numOpenWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.openWs[i]);
        if (presentBeforeInteraction(state, wsId))
        {
            result = presentPendingOutput(state, function);
            if (result != GERROR_NONE)
            {
                return;
            }
        }
    }
    inputInteractionWs = wsId;
}

gks::InputInteraction::~InputInteraction()
{
    if (result == GERROR_NONE)
    {
        inputInteractionWs = previous;
    }
}

Gint gmessage(Gint wsId, const Gchar *text)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, GFN_MESSAGE, g_errFile);
    }
    if (wsId < 0)
    {
        return reportError(GERROR_INVALID_WSID, GFN_MESSAGE, g_errFile);
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return reportError(GERROR_WS_NOT_OPEN, GFN_MESSAGE, g_errFile);
    }
    const Gwscat category = findWorkstationType(state->type)->category;
    if (category == GMI || category == GWISS)
    {
        return reportError(category == GMI ? GERROR_WS_IS_MI : GERROR_WS_IS_WISS,
            GFN_MESSAGE, g_errFile);
    }
    if (!text)
    {
        return reportError(GERROR_C_NULLPTR, GFN_MESSAGE, g_errFile);
    }
    return state->backend->message(text) ? GERROR_NONE
        : reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_MESSAGE, g_errFile);
}

Gint gupdatews(Gint wsId, Gregen flag)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, GFN_UPDATE_WORKSTATION, g_errFile);
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        reportError(GERROR_INVALID_WSID, GFN_UPDATE_WORKSTATION, g_errFile);
        return GERROR_INVALID_WSID;
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        reportError(GERROR_WS_NOT_OPEN, GFN_UPDATE_WORKSTATION, g_errFile);
        return GERROR_WS_NOT_OPEN;
    }
    if (findWorkstationType(state->type)->category == GMI)
    {
        return reportError(GERROR_WS_IS_MI, GFN_UPDATE_WORKSTATION, g_errFile);
    }
    if (isWiss(*state))
    {
        return reportError(GERROR_WS_IS_WISS, GFN_UPDATE_WORKSTATION, g_errFile);
    }
    if (!recordMetafile(*state, gks::MetafileItem::Update, flag))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_UPDATE_WORKSTATION, g_errFile);
    }
    return updateWorkstation(*state, flag == GPERFORM, GFN_UPDATE_WORKSTATION);
}

////////////////////////////////////////////////////////////////

static bool segmentOnWorkstation(const Segment &segment, Gint wsId)
{
    return std::find(segment.workstations.begin(), segment.workstations.end(), wsId)
        != segment.workstations.end();
}

static std::vector<Gint> residentPriorityOrder(const GWSState &state)
{
    std::set<const Segment *> seen;
    std::vector<const Segment *> ordered;
    for (const PictureEntry &entry : state.primitives)
    {
        if (entry.segment && seen.insert(entry.segment.get()).second)
        {
            ordered.push_back(entry.segment.get());
        }
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const Segment *left, const Segment *right)
    {
        return left->attributes.pri < right->attributes.pri;
    });
    std::vector<Gint> identifiers;
    identifiers.reserve(ordered.size());
    for (const Segment *segment : ordered)
    {
        const std::optional<Gint> id = state.residentSegmentIds.find(segment->attributes.seg);
        if (!id)
        {
            return {};
        }
        identifiers.push_back(*id);
    }
    return identifiers;
}

namespace
{
std::optional<gks::ResidentImageTransform> residentImageTransform(
    const GWSState &state, const Segment &segment, Gint nativeId);
bool patchHpResidentPicture(GWSState &state, const Segment &segment, Gint id);
}

static bool editResidentPicture(GWSState &state, const Segment &segment,
    gks::ResidentSegmentEditKind kind)
{
    if (state.deferral.irgmode != GALLOWED || !state.residentPictureCurrent
        || workstationNeedsRegeneration(state))
    {
        return false;
    }
    const Gsegattr &attributes = segment.attributes;
    const std::optional<Gint> id = state.residentSegmentIds.find(attributes.seg);
    if (!id)
    {
        return false;
    }
    gks::ResidentSegmentEdit edit{kind, *id, attributes.vis, attributes.det, {}};
    edit.highlighting = attributes.hilight;
    if (kind == gks::ResidentSegmentEditKind::Priority)
    {
        edit.priorityOrder = residentPriorityOrder(state);
        if (edit.priorityOrder.empty())
        {
            return false;
        }
    }
    if (kind == gks::ResidentSegmentEditKind::Transform)
    {
        if (state.type == GWSTYPE_HP1350A || state.type == GWSTYPE_HP1351A)
        {
            return patchHpResidentPicture(state, segment, *id);
        }
        const std::optional<gks::ResidentImageTransform> transform =
            residentImageTransform(state, segment, *id);
        if (!transform)
        {
            return false;
        }
        edit.imageTransform = *transform;
    }
    return state.backend->editResidentSegment(edit);
}

static bool removeSegmentEntries(GWSState &state, const Segment &segment)
{
    const std::vector<PictureEntry>::iterator removed = std::remove_if(
        state.primitives.begin(), state.primitives.end(), [&](const PictureEntry &entry) {
            return entry.segment.get() == &segment;
        });
    if (removed == state.primitives.end())
    {
        return false;
    }
    state.primitives.erase(removed, state.primitives.end());
    if (!editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Delete))
    {
        state.redrawNeeded = true;
    }
    state.residentSegmentIds.release(segment.attributes.seg);
    return true;
}

Gint grenameseg(Gint oldName, Gint newName)
{
    constexpr GFunction function = GFN_RENAME_SEGMENT;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkSegmentInquiry(oldName))
    {
        return reportError(error, function, g_errFile);
    }
    if (newName < 1)
    {
        return reportError(GERROR_INVALID_SEGMENT_NAME, function, g_errFile);
    }
    if (g_segments.find(newName) != g_segments.end())
    {
        return reportError(GERROR_SEGMENT_IN_USE, function, g_errFile);
    }
    std::map<Gint, std::shared_ptr<Segment>>::node_type entry = g_segments.extract(oldName);
    recordSegment(*entry.mapped(), gks::MetafileItem::RenameSegment, oldName, newName);
    for (Gint wsId : entry.mapped()->workstations)
    {
        findWorkstation(wsId)->residentSegmentIds.rename(oldName, newName);
    }
    entry.key() = newName;
    entry.mapped()->attributes.seg = newName;
    g_segments.insert(std::move(entry));
    return GERROR_NONE;
}

Gint gdelseg(Gint name)
{
    constexpr GFunction function = GFN_DELETE_SEGMENT;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkSegmentInquiry(name))
    {
        return reportError(error, function, g_errFile);
    }
    const std::shared_ptr<Segment> segment = g_segments.at(name);
    if (segment == g_openSegment)
    {
        return reportError(GERROR_SEGMENT_IS_OPEN, function, g_errFile);
    }

    recordSegment(*segment, gks::MetafileItem::DeleteSegment, name);
    g_segments.erase(name);
    std::vector<GWSState *> updates;
    for (Gint wsId : segment->workstations)
    {
        GWSState &state = *findWorkstation(wsId);
        const bool removed = removeSegmentEntries(state, *segment);
        if ((removed || state.redrawNeeded) && state.deferral.irgmode == GALLOWED)
        {
            updates.push_back(&state);
        }
    }
    Gint result = GERROR_NONE;
    for (GWSState *state : updates)
    {
        const Gint error = updateWorkstation(*state, true, function);
        if (result == GERROR_NONE)
        {
            result = error;
        }
    }
    return result;
}

Gint gdelsegws(Gint wsId, Gint name)
{
    constexpr GFunction function = GFN_DELETE_SEGMENT_FROM_WORKSTATION;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (wsId < 0)
    {
        return reportError(GERROR_INVALID_WSID, function, g_errFile);
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return reportError(GERROR_WS_NOT_OPEN, function, g_errFile);
    }
    const Gwscat category = findWorkstationType(state->type)->category;
    if (category == GMI || category == GINPUT)
    {
        return reportError(category == GMI ? GERROR_WS_IS_MI : GERROR_WS_IS_INPUT, function, g_errFile);
    }
    if (name < 1)
    {
        return reportError(GERROR_INVALID_SEGMENT_NAME, function, g_errFile);
    }
    const std::map<Gint, std::shared_ptr<Segment>>::iterator entry = g_segments.find(name);
    if (entry == g_segments.end() || !segmentOnWorkstation(*entry->second, wsId))
    {
        return reportError(GERROR_SEGMENT_NOT_EXIST_ON_WS, function, g_errFile);
    }
    const std::shared_ptr<Segment> segment = entry->second;
    if (segment == g_openSegment)
    {
        return reportError(GERROR_SEGMENT_IS_OPEN, function, g_errFile);
    }

    recordMetafile(*state, gks::MetafileItem::DeleteSegment, name);
    removeSegmentAssociation(*segment, wsId);
    if (segment->workstations.empty())
    {
        g_segments.erase(entry);
    }
    return removeSegmentEntries(*state, *segment) && state->deferral.irgmode == GALLOWED
        ? updateWorkstation(*state, true, function) : GERROR_NONE;
}

static Gint regenerateAssociatedWorkstations(const Segment &segment, GFunction function)
{
    for (Gint wsId : segment.workstations)
    {
        GWSState &state = *findWorkstation(wsId);
        const bool edited = (function == GFN_SET_SEGMENT_VISIBILITY
                && editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Visibility))
            || (function == GFN_SET_SEGMENT_PRIORITY
                && editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Priority))
            || (function == GFN_SET_SEGMENT_TRANSFORMATION
                && editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Transform))
            || (function == GFN_SET_SEGMENT_HIGHLIGHTING
                && editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Highlighting));
        state.redrawNeeded = state.redrawNeeded || !edited;
    }
    for (Gint wsId : segment.workstations)
    {
        GWSState &state = *findWorkstation(wsId);
        if (state.deferral.irgmode == GALLOWED)
        {
            if (const Gint error = updateWorkstation(state, true, function))
            {
                return error;
            }
        }
    }
    return GERROR_NONE;
}

template<typename Attribute>
Gint setSegmentAttribute(Gint name, Attribute value, Attribute Gsegattr::*member,
    bool valid, GFunction function, GError invalid = GERROR_INVALID_ENUM)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkSegmentInquiry(name))
    {
        return reportError(error, function, g_errFile);
    }
    if (!valid)
    {
        return reportError(invalid, function, g_errFile);
    }
    const std::shared_ptr<Segment> segment = g_segments.at(name);
    Attribute &current = segment->attributes.*member;
    if (current == value)
    {
        return GERROR_NONE;
    }
    current = value;
    const gks::MetafileItem item = function == GFN_SET_SEGMENT_VISIBILITY
        ? gks::MetafileItem::Visibility : function == GFN_SET_SEGMENT_HIGHLIGHTING
        ? gks::MetafileItem::Highlight : gks::MetafileItem::Priority;
    recordSegment(*segment, item, name, value);
    return regenerateAssociatedWorkstations(*segment, function);
}

Gint gsetdet(Gint name, Gsegdet detectability)
{
    constexpr GFunction function = GFN_SET_DETECTABILITY;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkSegmentInquiry(name))
    {
        return reportError(error, function, g_errFile);
    }
    if (detectability != GDETECTABLE && detectability != GUNDETECTABLE)
    {
        return reportError(GERROR_INVALID_ENUM, function, g_errFile);
    }
    Segment &segment = *g_segments.at(name);
    const bool changed = segment.attributes.det != detectability;
    segment.attributes.det = detectability;
    recordSegment(segment, gks::MetafileItem::Detectability, name, detectability);
    if (!changed)
    {
        return GERROR_NONE;
    }
    Gint result = GERROR_NONE;
    for (Gint wsId : segment.workstations)
    {
        GWSState &state = *findWorkstation(wsId);
        if (editResidentPicture(state, segment, gks::ResidentSegmentEditKind::Detectability))
        {
            const Gint error = updateWorkstation(state, false, function);
            if (result == GERROR_NONE)
            {
                result = error;
            }
        }
    }
    return result;
}

Gint gsetpickid(Gint identifier)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    return setGksValue(g_gksState.pickIdentifier, identifier, GFN_SET_PICK_IDENTIFIER,
        [identifier] { return identifier < 0 ? GERROR_INVALID_PICK_ID : GERROR_NONE; });
}

Gint ginqcurpickid(Gint *identifier)
{
    return inquireGKSValue(identifier, g_gksState.pickIdentifier);
}

Gint gsetvis(Gint name, Gsegvis visibility)
{
    return setSegmentAttribute(name, visibility, &Gsegattr::vis,
        visibility == GVISIBLE || visibility == GINVISIBLE, GFN_SET_SEGMENT_VISIBILITY);
}

Gint gsetsegpri(Gint name, Gfloat priority)
{
    return setSegmentAttribute(name, priority, &Gsegattr::pri,
        priority >= 0.0f && priority <= 1.0f, GFN_SET_SEGMENT_PRIORITY,
        GERROR_INVALID_SEGMENT_PRIORITY_RANGE);
}

Gint gsethighlight(Gint name, Gseghi highlighting)
{
    return setSegmentAttribute(name, highlighting, &Gsegattr::hilight,
        highlighting == GNORMAL || highlighting == GHIGHLIGHTED, GFN_SET_SEGMENT_HIGHLIGHTING);
}

static bool isFiniteTransform(const Gfloat matrix[2][3])
{
    const auto finite = [](Gfloat value) { return std::isfinite(value); };
    return std::all_of(matrix[0], matrix[0] + 3, finite)
        && std::all_of(matrix[1], matrix[1] + 3, finite);
}

Gint gsetsegtran(Gint name, const Gfloat matrix[2][3])
{
    constexpr GFunction function = GFN_SET_SEGMENT_TRANSFORMATION;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkSegmentInquiry(name))
    {
        return reportError(error, function, g_errFile);
    }
    if (!matrix)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    if (!isFiniteTransform(matrix))
    {
        return reportError(GERROR_MATH_ERROR, function, g_errFile);
    }
    const std::shared_ptr<Segment> segment = g_segments.at(name);
    std::copy_n(matrix[0], 3, segment->attributes.segtran[0]);
    std::copy_n(matrix[1], 3, segment->attributes.segtran[1]);
    recordSegment(*segment, gks::MetafileItem::SegmentTransform, name,
        matrix[0][0], matrix[0][1], matrix[0][2], matrix[1][0], matrix[1][1], matrix[1][2]);
    return regenerateAssociatedWorkstations(*segment, function);
}

static Gint inquireSegmentNames(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    if (g_opState == GGKCL || (wsId >= 0 && g_opState == GGKOP))
    {
        return wsId >= 0 ? GERROR_NOT_STATE_WSOP_WSAC_SGOP : GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (wsId >= 0 && !findWorkstation(wsId))
    {
        return GERROR_WS_NOT_OPEN;
    }
    if (!ids || !count || (maxIds > 0 && !ids->integers))
    {
        return GERROR_C_NULLPTR;
    }
    *count = 0;
    ids->number = 0;
    for (const auto &[name, segment] : g_segments)
    {
        if (wsId >= 0 && !segmentOnWorkstation(*segment, wsId))
        {
            continue;
        }
        if ((*count)++ >= start && ids->number < maxIds)
        {
            ids->integers[ids->number++] = name;
        }
    }
    return GERROR_NONE;
}

Gint ginqsegnames(Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    return inquireSegmentNames(-1, maxIds, start, ids, count);
}

Gint ginqsegnamesws(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    return inquireSegmentNames(wsId, maxIds, start, ids, count);
}

Gint gredrawsegws(Gint wsId)
{
    constexpr GFunction function = GFN_REDRAW_ALL_SEGMENTS;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (wsId < 0)
    {
        return reportError(GERROR_INVALID_WSID, function, g_errFile);
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return reportError(GERROR_WS_NOT_OPEN, function, g_errFile);
    }
    switch (findWorkstationType(state->type)->category)
    {
    case GMI: return reportError(GERROR_WS_IS_MI, function, g_errFile);
    case GINPUT: return reportError(GERROR_WS_IS_INPUT, function, g_errFile);
    case GWISS: return reportError(GERROR_WS_IS_WISS, function, g_errFile);
    default: break;
    }

    if (!recordMetafile(*state, gks::MetafileItem::Redraw))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
    }
    if (state->residentPictureCurrent && !workstationNeedsRegeneration(*state)
        && state->backend->redisplayResidentSegments())
    {
        return updateWorkstation(*state, true, function, true);
    }
    state->redrawNeeded = true;
    const Gint result = updateWorkstation(*state, true, function, true);
    if (result == GERROR_NONE)
    {
        state->primitives.erase(std::remove_if(state->primitives.begin(), state->primitives.end(),
            [](const PictureEntry &entry) { return !entry.segment; }), state->primitives.end());
    }
    return result;
}

template<typename Result>
Gint inquireOutputCapability(Gwstype wsType, Result *value, const Result &capability)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue(value, capability, [&] {
        if (!type)
        {
            return missingWorkstationTypeError(wsType);
        }
        if (type->category != GOUTPUT && type->category != GOUTIN && type->category != GMO)
        {
            return GERROR_WS_NOT_OUTPUT_OUTIN;
        }
        return value ? GERROR_NONE : GERROR_C_NULLPTR;
    });
}

Gint ginqnumsegpri(Gwstype wsType, Gint *value)
{
    // Zero denotes a continuous range of priorities.
    return inquireOutputCapability(wsType, value, Gint{0});
}

Gint ginqmodsegattr(Gwstype wsType, Gmodseg *value)
{
    const Gmodtype highlighting = gks::tekSupportsSegmentHighlighting(wsType) ? GIMM : GIRG;
    return inquireOutputCapability(wsType, value,
        Gmodseg{GIRG, GIRG, GIRG, highlighting, GIRG, GIRG, GIRG});
}

Gint ginqmodwsattr(Gwstype wsType, Gmodws *value)
{
    return inquireOutputCapability(wsType, value,
        Gmodws{GIRG, GIRG, GIRG, GIRG, GIRG, GIMM, GIRG});
}

Gint ginqcolorindices(Gint wsId, Gint sizeIndices, Gint start, Gintlist *indices, Gint *numIndices)
{
    if (g_opState == GGKCL)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (!wsIsOpen(wsId))
    {
        return GERROR_WS_NOT_OPEN;
    }

    if (isWiss(*findWorkstation(wsId)))
    {
        return GERROR_WS_IS_WISS;
    }
    *numIndices = findWorkstation(wsId)->colorCount;
    const Gint first = std::clamp(start, 0, *numIndices);
    indices->number = std::clamp(sizeIndices, 0, *numIndices - first);
    if (indices->number > 0)
    {
        std::iota(indices->integers, indices->integers + indices->number, first);
    }
    return GERROR_NONE;
}

Gint ginqcolorrep(Gint wsId, Gint index, Gcobundl *value)
{
    return ginqcolorrepvalue(wsId, index, GSET, value);
}

Gint ginqcolorrepvalue(Gint wsId, Gint index, Ginqtype type, Gcobundl *value)
{
    const GWSState *state = findWorkstation(wsId);
    Gcobundl color{};
    const Gint status = getWorkstationValue<Gcobundl>(&color, [&] {
        if (type == GSET)
        {
            return state->colorTable[index];
        }
        const WorkstationType &profile = *findWorkstationType(state->type);
        if (index == 0 && (state->type == GWSTYPE_HPGL || state->type == GWSTYPE_CALCOMP81
            || state->type == GWSTYPE_CALCOMP1043GT || state->type == GWSTYPE_IBM7371))
        {
            return profile.defaultColors[0];
        }
        return profile.realizeColor ? profile.realizeColor(state->colorTable[index])
            : (profile.defaultColors && index < profile.description.colorFacilities.predefined
                ? profile.defaultColors[index] : Gcobundl{});
    }, [&] {
        if (wsId < 0)
        {
            return GERROR_INVALID_WSID;
        }
        if (!state)
        {
            return GERROR_WS_NOT_OPEN;
        }
        if (isWiss(*state))
        {
            return GERROR_WS_IS_WISS;
        }
        if (index < 0 || index >= state->colorCount)
        {
            return GERROR_INVALID_COLOR_INDEX;
        }
        if (type != GSET && type != GREALIZED)
        {
            return GERROR_INVALID_ENUM;
        }
        return value ? GERROR_NONE : GERROR_C_NULLPTR;
    });
    if (status != GERROR_NONE)
    {
        return status;
    }
    if (type == GREALIZED && state->backend->readColors(index, 1, &color) == gks::ColorRead::Failed)
    {
        return GERROR_IO_ERROR_WHILE_READING_WS;
    }
    *value = color;
    return GERROR_NONE;
}

Gint ginqwsconntype(Gint wsId, Gint buffSize, Gint *ctSize, Gwsct *ct)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (!wsIsOpen(wsId))
    {
        return GERROR_WS_NOT_OPEN;
    }

    *ctSize = 1;
    const GWSState &state = *findWorkstation(wsId);
    ct->conn = state.hasConnection ? state.connection.c_str() : nullptr;
    ct->type = state.type;
    return GERROR_NONE;
}

Gint ginqwscategory(Gwstype wsType, Gwscat *value)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *value = type->category; },
        [&] {
            return !type ? missingWorkstationTypeError(wsType)
                : (value ? GERROR_NONE : GERROR_C_NULLPTR);
        });
}

Gint ginqnumavailinput(Gwstype wsType, Gnumdev *value)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *value = type->inputDevices; }, [&] {
        if (!type)
        {
            return missingWorkstationTypeError(wsType);
        }
        if (type->category != GINPUT && type->category != GOUTIN)
        {
            return GERROR_WS_NOT_INPUT_OUTIN;
        }
        return value ? GERROR_NONE : GERROR_C_NULLPTR;
    });
}

template<typename Data, typename Defaults>
static Gint inquireDefaultInput(Gwstype wsType, Gint device, Data *value,
    Gint Gnumdev::*count, const Defaults &defaults)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *value = defaults(*type); }, [&] {
        if (!type)
        {
            return missingWorkstationTypeError(wsType);
        }
        if (type->category != GINPUT && type->category != GOUTIN)
        {
            return GERROR_WS_NOT_INPUT_OUTIN;
        }
        if (device < 1 || device > type->inputDevices.*count)
        {
            return GERROR_INPUT_DEVICE_ID_NOT_PRESENT_ON_WS;
        }
        return value ? GERROR_NONE : GERROR_C_NULLPTR;
    });
}

Gint ginqdefloc(Gwstype wsType, Gint device, Gdefloc *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::locator,
        [](const WorkstationType &type) -> Gdefloc {
            Gdefloc setup{1, type.defaultViewport, {0.5f, 0.5f}};
            setup.supportedPromptEchoTypes = type.promptEchoTypes[0];
            return setup;
        });
}

Gint ginqdefstroke(Gwstype wsType, Gint device, Gdefstroke *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::stroke,
        [](const WorkstationType &type) -> Gdefstroke {
            Gdefstroke setup{1, type.defaultViewport, 64};
            setup.supportedPromptEchoTypes = type.promptEchoTypes[1];
            return setup;
        });
}

Gint ginqdefval(Gwstype wsType, Gint device, Gdefval *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::valuator,
        [](const WorkstationType &type) -> Gdefval {
            Gdefval setup{1, type.defaultViewport, 0.0f, 0.0f, 1.0f};
            setup.supportedPromptEchoTypes = type.promptEchoTypes[2];
            return setup;
        });
}

Gint ginqdefchoice(Gwstype wsType, Gint device, Gdefchoice *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::choice,
        [](const WorkstationType &type) -> Gdefchoice {
            Gdefchoice setup{1, type.defaultViewport, type.maxChoices};
            setup.supportedPromptEchoTypes = type.promptEchoTypes[3];
            return setup;
        });
}

Gint ginqdefpick(Gwstype wsType, Gint device, Gdefpick *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::pick,
        [](const WorkstationType &type) -> Gdefpick {
            Gdefpick setup{1, type.defaultViewport};
            setup.supportedPromptEchoTypes = type.promptEchoTypes[4];
            return setup;
        });
}

Gint ginqdefstring(Gwstype wsType, Gint device, Gdefstring *value)
{
    return inquireDefaultInput(wsType, device, value, &Gnumdev::string,
        [](const WorkstationType &type) -> Gdefstring { return {1, type.defaultViewport, 72, 1}; });
}

static GError checkInputDevice(const GWSState *state, Gint wsId, Gint device,
    Gint Gnumdev::*count)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    if (!state)
    {
        return GERROR_WS_NOT_OPEN;
    }
    const WorkstationType &type = *findWorkstationType(state->type);
    if ((type.category != GINPUT && type.category != GOUTIN)
        || !state->backend->supportsInteractiveInput())
    {
        return GERROR_WS_NOT_INPUT_OUTIN;
    }
    const Gint available = count == &Gnumdev::valuator
        ? static_cast<Gint>(state->input.valuators.size()) : type.inputDevices.*count;
    return device < 1 || device > available
        ? GERROR_INPUT_DEVICE_ID_NOT_PRESENT_ON_WS : GERROR_NONE;
}

static std::size_t inputClassIndex(Gint Gnumdev::*count)
{
    return static_cast<std::size_t>(std::find(std::begin(inputCounts), std::end(inputCounts), count)
        - std::begin(inputCounts));
}

template<typename Input>
static decltype(auto) inputControl(Input &input, Gint Gnumdev::*count, Gint device)
{
    if (count == &Gnumdev::valuator)
    {
        return (input.valuators[device - 1].control);
    }
    return (input.controls[inputClassIndex(count)]);
}

template<typename Input, typename Slot>
static decltype(auto) inputSetup(Input &input, Slot LogicalInput::*slot, Gint device)
{
    if constexpr (std::is_same_v<Slot, std::vector<ValuatorDevice>>)
    {
        return (input.valuators[device - 1].setup);
    }
    else
    {
        return (input.*slot);
    }
}

static void primeContinuousEcho(GWSState &state, GFunction request, Gint device);
static Gpoint locatorDevicePosition(const GWSState &state, const Gloc &locator);

static Gint setInputMode(Gint wsId, Gint device, Gimode mode, Gesw echo,
    Gint Gnumdev::*count, GFunction function)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    GWSState *state = findWorkstation(wsId);
    if (const GError error = checkInputDevice(state, wsId, device, count))
    {
        return reportError(error, function, g_errFile);
    }
    if ((mode != GREQUEST && mode != GSAMPLE && mode != GEVENT)
        || (echo != GECHO && echo != GNOECHO))
    {
        return reportError(GERROR_INVALID_ENUM, function, g_errFile);
    }
    InputControl &control = inputControl(state->input, count, device);
    if (mode != GREQUEST || control.mode != GREQUEST)
    {
        gks::RequestInput *input = state->backend->requestInput();
        const GError error = input ? input->changeMode(function, device, mode, echo)
            : GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE;
        if (error)
        {
            return reportError(error, function, g_errFile);
        }
        if (mode != GREQUEST && count == &Gnumdev::locator && state->input.locator)
        {
            const InputDevice<Gdefloc, Gloc> &locator = *state->input.locator;
            input->setContinuousPrompt({echo, locator.setup.echoArea, {}, GFN_REQUEST_LOCATOR,
                true, mode, locatorDevicePosition(*state, locator.initial), 0, locator.setup.promptEchoType});
        }
    }
    if (mode != GREQUEST || mode != control.mode)
    {
        if (count == &Gnumdev::locator)
        {
            state->input.currentLocatorPosition.reset();
        }
        if (count == &Gnumdev::stroke)
        {
            state->input.currentStroke.reset();
        }
        if (count == &Gnumdev::valuator)
        {
            state->input.valuators[device - 1].current.reset();
        }
        if (count == &Gnumdev::choice)
        {
            state->input.currentChoice.reset();
        }
        if (count == &Gnumdev::pick)
        {
            state->input.currentPickPosition.reset();
            state->input.currentResidentPick.reset();
        }
        if (count == &Gnumdev::string)
        {
            state->input.currentString.reset();
        }
    }
    if (gks::RequestInput *input = state->backend->requestInput())
    {
        input->setDeviceEcho(gks::inputRequests[inputClassIndex(count)], device, std::nullopt);
    }
    control = {mode, echo};
    if (mode != GREQUEST && echo == GECHO)
    {
        primeContinuousEcho(*state, gks::inputRequests[inputClassIndex(count)], device);
    }
    return GERROR_NONE;
}

Gint gsetlocmode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::locator,
        GFN_SET_LOCATOR_MODE);
}

Gint gsetstrokemode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::stroke,
        GFN_SET_STROKE_MODE);
}

Gint gsetvalmode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::valuator,
        GFN_SET_VALUATOR_MODE);
}

Gint gsetchoicemode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::choice,
        GFN_SET_CHOICE_MODE);
}

Gint gsetpickmode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::pick,
        GFN_SET_PICK_MODE);
}

Gint gsetstringmode(Gint wsId, Gint device, Gimode mode, Gesw echo)
{
    return setInputMode(wsId, device, mode, echo, &Gnumdev::string,
        GFN_SET_STRING_MODE);
}

static GError checkInputArea(const Glimit &area, const Glimit &bounds)
{
    if (!rectIsValid(&area))
    {
        return GERROR_INVALID_RECT;
    }
    return area.xmin < bounds.xmin || area.xmax > bounds.xmax
        || area.ymin < bounds.ymin || area.ymax > bounds.ymax
        ? GERROR_ECHO_AREA_OUTSIDE_DISPLAY : GERROR_NONE;
}

static bool validInputTransform(Gint transform)
{
    return transform >= 0 && transform <= g_gksDescription.numTrans;
}

static bool validInputPoint(const Gpoint &point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

static GError resolveEchoLine(const GWSState &state, const Glineecho &record, Glnbundl &line)
{
    Glineecho attributes = record;
    if (record.attributes == GECHO_CURRENT)
    {
        attributes = {GECHO_CURRENT,
            {g_gksState.currentLineType, g_gksState.currentLineWidthScale, g_gksState.currentLineColorIndex},
            g_gksState.currentLineIndex, g_gksState.asfs.ln_type, g_gksState.asfs.ln_width,
            g_gksState.asfs.ln_color};
    }
    else if (record.attributes != GECHO_SPECIFIED)
    {
        return GERROR_INVALID_ENUM;
    }
    const auto validAspect = [](Gasf source) { return source == GBUNDLED || source == GINDIVIDUAL; };
    if (!validAspect(attributes.typeSource) || !validAspect(attributes.widthSource)
        || !validAspect(attributes.colorSource))
    {
        return GERROR_INVALID_ENUM;
    }
    if (attributes.index < 1)
    {
        return GERROR_INVALID_LINE_INDEX;
    }
    if (attributes.line.type == 0)
    {
        return GERROR_LINE_TYPE_ZERO;
    }
    if (!(attributes.line.width >= 0 && std::isfinite(attributes.line.width)))
    {
        return GERROR_NEGATIVE_LINE_WIDTH;
    }
    if (attributes.line.color < 0)
    {
        return GERROR_NEGATIVE_COLOR_INDEX;
    }
    const WorkstationType &type = *findWorkstationType(state.type);
    const Glnbundl bundle = bundleForDrawing(state.lineBundles, attributes.index);
    line = realizeLineBundle(type, {
        attributes.typeSource == GBUNDLED ? bundle.type : attributes.line.type,
        attributes.widthSource == GBUNDLED ? bundle.width : attributes.line.width,
        attributes.colorSource == GBUNDLED ? bundle.color : attributes.line.color});
    if (line.color >= state.colorCount)
    {
        line.color = 1;
    }
    return GERROR_NONE;
}

static GError resolveEchoFill(const GWSState &state, const Gfillecho &record, Gflbundl &fill)
{
    Gfillecho attributes = record;
    if (record.attributes == GECHO_CURRENT)
    {
        attributes = {GECHO_CURRENT,
            {g_gksState.currentFillStyle, g_gksState.currentFillStyleIndex, g_gksState.currentFillColorIndex},
            g_gksState.currentFillIndex, g_gksState.asfs.fl_inter, g_gksState.asfs.fl_style,
            g_gksState.asfs.fl_color};
    }
    else if (record.attributes != GECHO_SPECIFIED)
    {
        return GERROR_INVALID_ENUM;
    }
    const auto validAspect = [](Gasf source) { return source == GBUNDLED || source == GINDIVIDUAL; };
    if (!validAspect(attributes.interiorSource) || !validAspect(attributes.styleSource)
        || !validAspect(attributes.colorSource) || attributes.fill.interior < GHOLLOW
        || attributes.fill.interior > GHATCH)
    {
        return GERROR_INVALID_ENUM;
    }
    if (attributes.index < 1)
    {
        return GERROR_INVALID_FILL_INDEX;
    }
    if (attributes.fill.style == 0)
    {
        return GERROR_FILL_STYLE_ZERO;
    }
    if (attributes.fill.color < 0)
    {
        return GERROR_NEGATIVE_COLOR_INDEX;
    }
    const WorkstationType &type = *findWorkstationType(state.type);
    const Gflbundl &bundle = bundleForDrawing(state.fillBundles, attributes.index);
    fill = realizeFillBundle(type, {
        attributes.interiorSource == GBUNDLED ? bundle.interior : attributes.fill.interior,
        attributes.styleSource == GBUNDLED ? bundle.style : attributes.fill.style,
        attributes.colorSource == GBUNDLED ? bundle.color : attributes.fill.color});
    if (fill.color >= state.colorCount)
    {
        fill.color = 1;
    }
    return GERROR_NONE;
}

static GError prepareLocatorEcho(const GWSState &state, InputDevice<Gdefloc, Gloc> &device)
{
    const Gdefloc &setup = device.setup;
    if (setup.promptEchoType == 5)
    {
        switch (setup.rectangleEcho)
        {
        case GLOC_ECHO_FILL: return resolveEchoFill(state, setup.fillEcho, device.echoFill);
        case GLOC_ECHO_LINE: break;
        default: return GERROR_INVALID_ENUM;
        }
    }
    return setup.promptEchoType == 4 || setup.promptEchoType == 5
        ? resolveEchoLine(state, setup.lineEcho, device.echoLine) : GERROR_NONE;
}

static GError resolveEchoMarker(const GWSState &state, const Gmarkecho &record, Gmkbundl &marker)
{
    Gmarkecho attributes = record;
    if (record.attributes == GECHO_CURRENT)
    {
        attributes = {GECHO_CURRENT,
            {g_gksState.currentMarkerType, g_gksState.currentMarkerSize, g_gksState.currentMarkerColorIndex},
            g_gksState.currentMarkerIndex, g_gksState.asfs.mk_type, g_gksState.asfs.mk_size,
            g_gksState.asfs.mk_color};
    }
    else if (record.attributes != GECHO_SPECIFIED)
    {
        return GERROR_INVALID_ENUM;
    }
    const auto validAspect = [](Gasf source) { return source == GBUNDLED || source == GINDIVIDUAL; };
    if (!validAspect(attributes.typeSource) || !validAspect(attributes.sizeSource)
        || !validAspect(attributes.colorSource))
    {
        return GERROR_INVALID_ENUM;
    }
    if (attributes.index < 1)
    {
        return GERROR_INVALID_MARKER_INDEX;
    }
    if (attributes.marker.type == 0)
    {
        return GERROR_MARKER_TYPE_ZERO;
    }
    if (!std::isfinite(attributes.marker.size) || attributes.marker.size < 0)
    {
        return GERROR_NEGATIVE_MARKER_SIZE;
    }
    if (attributes.marker.color < 0)
    {
        return GERROR_NEGATIVE_COLOR_INDEX;
    }
    const Gmkbundl &bundle = bundleForDrawing(state.markerBundles, attributes.index);
    marker = {
        attributes.typeSource == GBUNDLED ? bundle.type : attributes.marker.type,
        attributes.sizeSource == GBUNDLED ? bundle.size : attributes.marker.size,
        attributes.colorSource == GBUNDLED ? bundle.color : attributes.marker.color};
    if (marker.color >= state.colorCount)
    {
        marker.color = 1;
    }
    return GERROR_NONE;
}

static GError prepareStrokeEcho(const GWSState &state, InputDevice<Gdefstroke, InitialStroke> &device)
{
    const Gdefstroke &setup = device.setup;
    if (!validInputPoint(setup.interval) || setup.interval.x < 0 || setup.interval.y < 0
        || !std::isfinite(setup.timeInterval) || setup.timeInterval < 0
        || setup.editingPosition < 0
        || static_cast<std::size_t>(setup.editingPosition) > device.initial.points.size() + 1)
    {
        return GERROR_INVALID_INPUT_DATA;
    }
    if (setup.promptEchoType == 3)
    {
        return resolveEchoMarker(state, setup.markerEcho, device.echoMarker);
    }
    return setup.promptEchoType == 4
        ? resolveEchoLine(state, setup.lineEcho, device.echoLine) : GERROR_NONE;
}

static GError prepareChoiceMenu(const GWSState &state, Gdefchoice &setup, ChoicePrompts &prompts);

static GError prepareChoiceEcho(const GWSState &state, InputDevice<Gdefchoice, Gint> &device)
{
    Gdefchoice &setup = device.setup;
    if (setup.promptEchoType != 5)
    {
        setup.menuSegment = 0;
        setup.pickIdentifiers = nullptr;
    }
    if (setup.promptEchoType == 1)
    {
        setup.prompts = nullptr;
        setup.strings = nullptr;
        return GERROR_NONE;
    }
    std::shared_ptr<ChoicePrompts> prompts = std::make_shared<ChoicePrompts>();
    if (setup.promptEchoType == 5)
    {
        if (const GError error = prepareChoiceMenu(state, setup, *prompts))
        {
            return error;
        }
    }
    else if (setup.promptEchoType == 2)
    {
        if (!setup.prompts)
        {
            return GERROR_INVALID_INPUT_DATA;
        }
        prompts->enabled.assign(setup.prompts, setup.prompts + setup.maxChoices);
        if (std::any_of(prompts->enabled.begin(), prompts->enabled.end(),
                [](Gint flag) { return flag != 0 && flag != 1; }))
        {
            return GERROR_INVALID_INPUT_DATA;
        }
        if (device.initial && !prompts->enabled[device.initial - 1])
        {
            return GERROR_INVALID_INITIAL_VALUE;
        }
        setup.prompts = prompts->enabled.data();
        setup.strings = nullptr;
    }
    else
    {
        if (!setup.strings)
        {
            return GERROR_INVALID_INPUT_DATA;
        }
        for (Gint i = 0; i < setup.maxChoices; ++i)
        {
            if (!setup.strings[i])
            {
                return GERROR_INVALID_INPUT_DATA;
            }
            prompts->strings.emplace_back(setup.strings[i]);
            prompts->maximumLength = std::max(prompts->maximumLength, prompts->strings.back().size());
        }
        for (const std::string &text : prompts->strings)
        {
            prompts->addresses.push_back(text.c_str());
        }
        setup.prompts = nullptr;
        setup.strings = prompts->addresses.data();
    }
    device.choicePrompts = std::move(prompts);
    return GERROR_NONE;
}

template<typename Setup, typename Slot, typename Initial>
static Gint initializeInput(Gint wsId, Gint device, const Setup *setup,
    Gint Gnumdev::*count, Slot LogicalInput::*slot,
    GFunction function, const Initial &initial)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    GWSState *state = findWorkstation(wsId);
    if (const GError error = checkInputDevice(state, wsId, device, count))
    {
        return reportError(error, function, g_errFile);
    }
    if (!setup)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    if (inputControl(state->input, count, device).mode != GREQUEST)
    {
        return reportError(GERROR_INPUT_DEVICE_NOT_REQUEST_MODE, function, g_errFile);
    }
    const Gint pet = setup->promptEchoType;
    const Guint supported = findWorkstationType(state->type)->promptEchoTypes[inputClassIndex(count)];
    if (pet < 1 || pet > std::numeric_limits<Guint>::digits
        || !(supported & (1u << (pet - 1))))
    {
        return reportError(GERROR_PROMPT_ECHO_TYPE_NOT_SUPPORTED_ON_WS, function, g_errFile);
    }
    if (const GError error = checkInputArea(setup->echoArea, state->deviceViewport))
    {
        return reportError(error, function, g_errFile);
    }
    try
    {
        using Device = typename std::decay_t<decltype(inputSetup(state->input, slot, device))>::value_type;
        Device staged{*setup, {}};
        if (const GError error = initial(staged.initial))
        {
            return reportError(error, function, g_errFile);
        }
        if constexpr (std::is_same_v<Setup, Gdefloc>)
        {
            if (const GError error = prepareLocatorEcho(*state, staged))
            {
                return reportError(error, function, g_errFile);
            }
        }
        else if constexpr (std::is_same_v<Setup, Gdefstroke>)
        {
            if (const GError error = prepareStrokeEcho(*state, staged))
            {
                return reportError(error, function, g_errFile);
            }
        }
        else if constexpr (std::is_same_v<Setup, Gdefchoice>)
        {
            if (const GError error = prepareChoiceEcho(*state, staged))
            {
                return reportError(error, function, g_errFile);
            }
        }
        inputSetup(state->input, slot, device) = std::move(staged);
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
    return GERROR_NONE;
}

template<typename Setup, typename = void>
constexpr bool hasPromptEchoTypes = false;

template<typename Setup>
constexpr bool hasPromptEchoTypes<Setup, std::void_t<decltype(Setup::supportedPromptEchoTypes)>> = true;

template<typename Setup, typename Slot, typename Defaults, typename Copy>
static Gint inquireInput(Gint wsId, Gint device, Setup *setup, Gint Gnumdev::*count,
    Slot LogicalInput::*slot,
    const Defaults &defaults, const Copy &copy)
{
    const GWSState *state = findWorkstation(wsId);
    if (const GError error = checkInputDevice(state, wsId, device, count))
    {
        return error;
    }
    if (!setup)
    {
        return GERROR_C_NULLPTR;
    }
    using Stored = std::decay_t<decltype(inputSetup(state->input, slot, device))>;
    using Device = typename Stored::value_type;
    const Stored &stored = inputSetup(state->input, slot, device);
    const Device deviceDefault = defaults(state->deviceViewport);
    const Device &input = stored ? *stored : deviceDefault;
    if (const GError error = copy(input.initial))
    {
        return error;
    }
    *setup = input.setup;
    const InputControl &control = inputControl(state->input, count, device);
    setup->mode = control.mode;
    setup->echo = control.echo;
    if constexpr (hasPromptEchoTypes<Setup>)
    {
        setup->supportedPromptEchoTypes = findWorkstationType(state->type)->promptEchoTypes[inputClassIndex(count)];
    }
    return GERROR_NONE;
}

Gint ginitloc(Gint wsId, Gint device, const Gloc *initial, const Gdefloc *setup)
{
    const Gint status = initializeInput(wsId, device, setup, &Gnumdev::locator, &LogicalInput::locator,
        GFN_INITIALIZE_LOCATOR, [&](Gloc &measure) -> GError {
            if (!(initial && validInputPoint(initial->position) && validInputTransform(initial->transform)))
            {
                return GERROR_INVALID_INITIAL_VALUE;
            }
            measure = *initial;
            return GERROR_NONE;
        });
    if (status == GERROR_NONE)
    {
        gks::setAedLocatorPromptEchoType(*findWorkstation(wsId)->backend, setup->promptEchoType);
    }
    return status;
}

Gint ginqlocst(Gint wsId, Gint device, Gloc *initial, Gdefloc *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::locator, &LogicalInput::locator,
        [](const Glimit &area) -> InputDevice<Gdefloc, Gloc> { return {{1, area, {0.5f, 0.5f}}, {0, {0.5f, 0.5f}}}; },
        [&](const Gloc &measure) -> GError {
            if (!initial)
            {
                return GERROR_C_NULLPTR;
            }
            *initial = measure;
            return GERROR_NONE;
        });
}

Gint ginitval(Gint wsId, Gint device, const Gdefval *setup)
{
    return initializeInput(wsId, device, setup, &Gnumdev::valuator, &LogicalInput::valuators,
        GFN_INITIALIZE_VALUATOR, [&](Gfloat &measure) -> GError {
            if (!(std::isfinite(setup->value) && std::isfinite(setup->low)
        && std::isfinite(setup->high) && setup->low < setup->high
        && setup->value >= setup->low && setup->value <= setup->high))
            {
                return GERROR_INVALID_INPUT_DATA;
            }
            measure = setup->value;
            return GERROR_NONE;
        });
}

Gint ginqvalst(Gint wsId, Gint device, Gdefval *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::valuator, &LogicalInput::valuators,
        [](const Glimit &area) -> InputDevice<Gdefval, Gfloat> { return {{1, area, 0.0f, 0.0f, 1.0f}, 0.0f}; },
        []([[maybe_unused]] Gfloat measure) { return GERROR_NONE; });
}

Gint ginitchoice(Gint wsId, Gint device, Gint initial, const Gdefchoice *setup)
{
    return initializeInput(wsId, device, setup, &Gnumdev::choice, &LogicalInput::choice,
        GFN_INITIALIZE_CHOICE, [&](Gint &measure) -> GError {
            const Gint capacity = findWorkstationType(findWorkstation(wsId)->type)->maxChoices;
            if (setup->maxChoices <= 0 || setup->maxChoices > capacity
                || initial < 0 || initial > setup->maxChoices)
            {
                return GERROR_INVALID_INITIAL_VALUE;
            }
            measure = initial;
            return GERROR_NONE;
        });
}

Gint ginqchoicest(Gint wsId, Gint device, Gint *initial, Gdefchoice *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::choice, &LogicalInput::choice,
        [&](const Glimit &area) -> InputDevice<Gdefchoice, Gint> {
            return {{1, area, findWorkstationType(findWorkstation(wsId)->type)->maxChoices}, 0};
        },
        [&](const Gint &measure) -> GError {
            if (!initial)
            {
                return GERROR_C_NULLPTR;
            }
            *initial = measure;
            return GERROR_NONE;
        });
}

Gint ginitpick(Gint wsId, Gint device, const Gpick *initial, const Gdefpick *setup)
{
    return initializeInput(wsId, device, setup, &Gnumdev::pick, &LogicalInput::pick,
        GFN_INITIALIZE_PICK, [&](Gpick &measure) -> GError {
            if (!(initial && (initial->segment == 0
        || (g_segments.find(initial->segment) != g_segments.end() && initial->identifier >= 0))))
            {
                return GERROR_INVALID_INITIAL_VALUE;
            }
            measure = *initial;
            return GERROR_NONE;
        });
}

Gint ginqpickst(Gint wsId, Gint device, Gpick *initial, Gdefpick *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::pick, &LogicalInput::pick,
        [](const Glimit &area) -> InputDevice<Gdefpick, Gpick> { return {{1, area}, {0, 0}}; },
        [&](const Gpick &measure) -> GError {
            if (!initial)
            {
                return GERROR_C_NULLPTR;
            }
            *initial = measure;
            return GERROR_NONE;
        });
}

Gint ginitstroke(Gint wsId, Gint device, Gint transform, const Gpoint *initial,
    size_t count, const Gdefstroke *setup)
{
    return initializeInput(wsId, device, setup, &Gnumdev::stroke, &LogicalInput::stroke,
        GFN_INITIALIZE_STROKE, [&](InitialStroke &measure) -> GError {
            if (setup->maxPoints < 1 || setup->maxPoints > 64)
            {
                return GERROR_INVALID_INPUT_DATA;
            }
            if (count > static_cast<size_t>(setup->maxPoints))
            {
                return GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER;
            }
            if (!validInputTransform(transform) || (count && !initial))
            {
                return GERROR_INVALID_INITIAL_VALUE;
            }
            if (count)
            {
                if (!std::all_of(initial, initial + count, validInputPoint))
                {
                    return GERROR_INVALID_INITIAL_VALUE;
                }
                measure.points.assign(initial, initial + count);
            }
            measure.transform = transform;
            return GERROR_NONE;
        });
}

Gint ginqstrokest(Gint wsId, Gint device, Gint *transform, Gpoint *initial,
    size_t capacity, size_t *count, Gdefstroke *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::stroke, &LogicalInput::stroke,
        [](const Glimit &area) -> InputDevice<Gdefstroke, InitialStroke> {
            return {{1, area, 64}, {0, {}}};
        }, [&](const InitialStroke &measure) -> GError {
            if (!transform || !count || (capacity && !initial))
            {
                return GERROR_C_NULLPTR;
            }
            if (measure.points.size() > capacity)
            {
                return GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER;
            }
            if (!measure.points.empty())
            {
                std::copy(measure.points.begin(), measure.points.end(), initial);
            }
            *count = measure.points.size();
            *transform = measure.transform;
            return GERROR_NONE;
        });
}

Gint ginitstring(Gint wsId, Gint device, const Gchar *initial, const Gdefstring *setup)
{
    return initializeInput(wsId, device, setup, &Gnumdev::string, &LogicalInput::string,
        GFN_INITIALIZE_STRING, [&](std::string &measure) -> GError {
            if (!initial)
            {
                return GERROR_C_NULLPTR;
            }
            if (setup->maxCharacters < 1 || setup->maxCharacters > 72 || setup->cursor < 1)
            {
                return GERROR_INVALID_INPUT_DATA;
            }
            const std::string_view text(initial);
            if (text.size() > static_cast<size_t>(setup->maxCharacters))
            {
                return GERROR_STRING_EXCEEDS_BUFFER;
            }
            if (static_cast<size_t>(setup->cursor) > text.size() + 1)
            {
                return GERROR_INVALID_INPUT_DATA;
            }
            measure = text;
            return GERROR_NONE;
        });
}

Gint ginqstringst(Gint wsId, Gint device, Gchar *initial, size_t capacity, Gdefstring *setup)
{
    return inquireInput(wsId, device, setup, &Gnumdev::string, &LogicalInput::string,
        [](const Glimit &area) -> InputDevice<Gdefstring, std::string> {
            return {{1, area, 72, 1}, {}};
        }, [&](const std::string &measure) -> GError {
            if (!initial)
            {
                return GERROR_C_NULLPTR;
            }
            if (capacity <= measure.size())
            {
                return GERROR_STRING_EXCEEDS_BUFFER;
            }
            std::copy_n(measure.c_str(), measure.size() + 1, initial);
            return GERROR_NONE;
        });
}

Gint ginqwsclass(Gwstype wsType, Gwsclass *value)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *value = type->classification; },
        [&] {
            return !type ? missingWorkstationTypeError(wsType)
                : (value ? GERROR_NONE : GERROR_C_NULLPTR);
        });
}

static GError checkWorkstationMutation(Gint wsId, bool requiresOutput)
{
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    const GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return GERROR_WS_NOT_OPEN;
    }
    switch (findWorkstationType(state->type)->category)
    {
    case GMI: return GERROR_WS_IS_MI;
    case GWISS: return GERROR_WS_IS_WISS;
    case GINPUT: return requiresOutput ? GERROR_WS_IS_INPUT : GERROR_NONE;
    default: return GERROR_NONE;
    }
}

static GError checkWorkstationInquiry(Gint wsId, const void *value, bool allowWiss = false)
{
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    const GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return GERROR_WS_NOT_OPEN;
    }
    if (!allowWiss && isWiss(*state))
    {
        return GERROR_WS_IS_WISS;
    }
    return value ? GERROR_NONE : GERROR_C_NULLPTR;
}

Gint ginqwsst(Gint wsId, Gwsstate *value)
{
    const Gwsstate state = wsIsActive(wsId) ? GACTIVE : GINACTIVE;
    return getWorkstationValue<Gwsstate>(value, [&]() -> const Gwsstate & { return state; },
        [&] { return checkWorkstationInquiry(wsId, value, true); });
}

Gint ginqdefdeferst(Gwstype wsType, Gdefer *value)
{
    const WorkstationType *type = findWorkstationType(wsType);
    return inquireGKSValue([&] { *value = type->defaultDeferral; }, [&] {
        return !type ? missingWorkstationTypeError(wsType)
            : (value ? GERROR_NONE : GERROR_C_NULLPTR);
    });
}

Gint gsetdeferst(Gint wsId, Gdefmode defmode, Girgmode irgmode)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    constexpr GFunction function = GFN_SET_DEFERRAL_STATE;
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (wsId < 0)
    {
        return reportError(GERROR_INVALID_WSID, function, g_errFile);
    }
    GWSState *state = findWorkstation(wsId);
    if (!state)
    {
        return reportError(GERROR_WS_NOT_OPEN, function, g_errFile);
    }
    const Gwscat category = findWorkstationType(state->type)->category;
    switch (category)
    {
    case GMI: return reportError(GERROR_WS_IS_MI, function, g_errFile);
    case GINPUT: return reportError(GERROR_WS_IS_INPUT, function, g_errFile);
    case GWISS: return reportError(GERROR_WS_IS_WISS, function, g_errFile);
    default: break;
    }
    if ((defmode != GASAP && defmode != GBNIG && defmode != GBNIL && defmode != GASTI)
        || (irgmode != GSUPPRESSED && irgmode != GALLOWED))
    {
        return reportError(GERROR_INVALID_ENUM, function, g_errFile);
    }

    const bool regenerate = irgmode == GALLOWED && workstationNeedsRegeneration(*state);
    if (regenerate || (defmode == GASAP && state->deferral.defmode != GASAP))
    {
        if (const Gint error = updateWorkstation(*state, regenerate, function))
        {
            return error;
        }
    }
    if (!recordMetafile(*state, gks::MetafileItem::Deferral, defmode, irgmode))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
    }
    state->deferral = {defmode, irgmode};
    return GERROR_NONE;
}

Gint ginqwsdeferupdatest(Gint wsId, Gwsdus *value)
{
    Gwsdus state{};
    return getWorkstationValue<Gwsdus>(value, [&]() -> const Gwsdus & {
        const GWSState &ws = *findWorkstation(wsId);
        state = {ws.deferral.defmode, pictureIsEmpty(ws) ? GEMPTY : GNOTEMPTY,
            ws.deferral.irgmode, workstationNeedsRegeneration(ws) ? GYES : GNO};
        return state;
    },
        [&] { return checkWorkstationInquiry(wsId, value); });
}

Gint ginqwstran(Gint wsId, Gwsti *value)
{
    return getWorkstationValue<Gwsti>(value,
        [=]() -> const Gwsti & { return findWorkstation(wsId)->transform; },
        [&] { return checkWorkstationInquiry(wsId, value); });
}

////////////////////////////////////////////////////////////////

static Gint requestBundleRegeneration(GWSState &state, GFunction function)
{
    if (!std::any_of(state.primitives.begin(), state.primitives.end(),
            [](const PictureEntry &entry) { return static_cast<bool>(entry.segment); }))
    {
        return GERROR_NONE;
    }
    state.redrawNeeded = true;
    return state.deferral.irgmode == GALLOWED
        ? updateWorkstation(state, true, function) : GERROR_NONE;
}

static bool recordBundle(GWSState &state, Gint index, const Glnbundl &bundle)
{
    return recordMetafile(state, gks::MetafileItem::LineRepresentation,
        index, bundle.type, bundle.width, bundle.color);
}

static bool recordBundle(GWSState &state, Gint index, const Gmkbundl &bundle)
{
    return recordMetafile(state, gks::MetafileItem::MarkerRepresentation,
        index, bundle.type, bundle.size, bundle.color);
}

static bool recordBundle(GWSState &state, Gint index, const Gtxbundl &bundle)
{
    // A session font is recorded as fill geometry. Keep the bundle's other
    // aspects available to text that refers to it during ordinary playback.
    const Gtxfp portable = gks::isOutlineFontId(bundle.fp.font) ? Gtxfp{1, GP_STROKE} : bundle.fp;
    return recordMetafile(state, gks::MetafileItem::TextRepresentation,
        index, portable.font, portable.prec, bundle.expansion, bundle.spacing, bundle.color);
}

static bool recordBundle(GWSState &state, Gint index, const Gflbundl &bundle)
{
    return recordMetafile(state, gks::MetafileItem::FillRepresentation,
        index, bundle.interior, bundle.style, bundle.color);
}

static bool recordPattern(GWSState &state, Gint index, const gks::IndexedPattern &pattern)
{
    if (!recordsGksm(state))
    {
        return true;
    }
    std::ostringstream payload = gks::metafilePayload();
    payload << index << ' ' << pattern.dimensions.x_dim << ' ' << pattern.dimensions.y_dim << ' ';
    for (Gint color : pattern.colors)
    {
        payload << color << ' ';
    }
    return state.backend->writeMetafileItem(
        static_cast<Gint>(gks::MetafileItem::PatternRepresentation), payload.str());
}

template<typename Bundle, typename Validate>
Gint setBundle(Gint wsId, Gint index, const Bundle *value,
    BundleTable<Bundle> GWSState::*member, GError invalidIndex, GFunction function,
    const Validate &validate)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    const std::optional<Bundle> requested = value ? std::optional<Bundle>(*value) : std::nullopt;
    const Gint status = setWorkstationValue<std::optional<Bundle>>(
        [&]() -> std::optional<Bundle> & { return (findWorkstation(wsId)->*member)[index]; },
        &requested, function, [&] {
            if (const GError error = checkWorkstationMutation(wsId, true))
            {
                return error;
            }
            if (!value)
            {
                return GERROR_C_NULLPTR;
            }
            if (index < 1 || index > maxBundleIndex)
            {
                return invalidIndex;
            }
            const GWSState &state = *findWorkstation(wsId);
            if (const GError error = validate(state, *value))
            {
                return error;
            }
            return value->color < 0 || value->color >= state.colorCount
                ? GERROR_INVALID_COLOR_INDEX : GERROR_NONE;
        });
    if (status != GERROR_NONE)
    {
        return status;
    }
    GWSState &state = *findWorkstation(wsId);
    if (!recordBundle(state, index, *value))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
    }
    return requestBundleRegeneration(state, function);
}

template<typename Bundle, typename Realize>
Gint inquireBundle(Gint wsId, Gint index, Ginqtype type, Bundle *value,
    BundleTable<Bundle> GWSState::*member, GError invalidIndex, GError undefined,
    const Realize &realize)
{
    return getWorkstationValue<Bundle>(value, [&] {
        const GWSState &state = *findWorkstation(wsId);
        const Bundle &bundle = *(state.*member)[index];
        return type == GREALIZED ? realize(*findWorkstationType(state.type), bundle) : bundle;
    }, [&] {
        if (const GError error = checkWorkstationInquiry(wsId, value))
        {
            return error;
        }
        if (index < 1 || index > maxBundleIndex)
        {
            return invalidIndex;
        }
        if (type != GSET && type != GREALIZED)
        {
            return GERROR_INVALID_ENUM;
        }
        return (findWorkstation(wsId)->*member)[index] ? GERROR_NONE : undefined;
    });
}

template<typename Bundle>
Gint inquireBundleIndices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids,
    Gint *count, BundleTable<Bundle> GWSState::*member)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (const GError error = checkWorkstationInquiry(wsId, ids))
    {
        return error;
    }
    const BundleTable<Bundle> &table = findWorkstation(wsId)->*member;
    Gint indices[maxBundleIndex]{};
    Gint total = 0;
    for (Gint index = 1; index <= maxBundleIndex; ++index)
    {
        if (table[index])
        {
            indices[total++] = index;
        }
    }
    return inquireWorkstationIds(indices, total, maxIds, start, ids, count);
}

Gint gsetlinerep(Gint wsId, Gint index, const Glnbundl *value)
{
    return setBundle(wsId, index, value, &GWSState::lineBundles, GERROR_INVALID_LINE_INDEX,
        GFN_SET_LINE_REPRESENTATION, [](const GWSState &state, const Glnbundl &bundle) {
            const Glnfac &facility = findWorkstationType(state.type)->description.lineFacilities;
            if (bundle.type == 0)
            {
                return GERROR_LINE_TYPE_ZERO;
            }
            const Gint *begin = facility.types.integers;
            const Gint *end = begin + facility.types.number;
            if (std::find(begin, end, bundle.type) == end)
            {
                return GERROR_LINE_TYPE_NOT_SUPPORTED;
            }
            return bundle.width >= 0 && std::isfinite(bundle.width)
                ? GERROR_NONE : GERROR_NEGATIVE_LINE_WIDTH;
        });
}

Gint ginqlinerep(Gint wsId, Gint index, Ginqtype type, Glnbundl *value)
{
    return inquireBundle(wsId, index, type, value, &GWSState::lineBundles,
        GERROR_INVALID_LINE_INDEX, GERROR_LINE_REP_NOT_DEFINED, realizeLineBundle);
}

Gint ginqlineindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    return inquireBundleIndices(wsId, maxIds, start, ids, count, &GWSState::lineBundles);
}

static Gmkbundl realizeMarkerBundle(const WorkstationType &type, Gmkbundl bundle)
{
    const Gmkfac &facility = type.description.markerFacilities;
    const Gfloat diameter = bundle.type == GMK_DOT ? 1.0f : facility.nom_size;
    bundle.size = std::clamp(bundle.size, facility.min_size / diameter,
        facility.max_size / diameter);
    return bundle;
}

Gint gsetmarkerrep(Gint wsId, Gint index, const Gmkbundl *value)
{
    return setBundle(wsId, index, value, &GWSState::markerBundles, GERROR_INVALID_MARKER_INDEX,
        GFN_SET_MARKER_REPRESENTATION, [](const GWSState &state, const Gmkbundl &bundle) {
            const Gmkfac &facility = findWorkstationType(state.type)->description.markerFacilities;
            if (bundle.type == 0)
            {
                return GERROR_MARKER_TYPE_ZERO;
            }
            const Gint *begin = facility.types.integers;
            const Gint *end = begin + facility.types.number;
            if (std::find(begin, end, bundle.type) == end)
            {
                return GERROR_MARKER_TYPE_NOT_SUPPORTED;
            }
            return bundle.size >= 0 && std::isfinite(bundle.size)
                ? GERROR_NONE : GERROR_NEGATIVE_MARKER_SIZE;
        });
}

Gint ginqmarkerrep(Gint wsId, Gint index, Ginqtype type, Gmkbundl *value)
{
    return inquireBundle(wsId, index, type, value, &GWSState::markerBundles,
        GERROR_INVALID_MARKER_INDEX, GERROR_MARKER_REP_NOT_DEFINED, realizeMarkerBundle);
}

Gint ginqmarkerindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    return inquireBundleIndices(wsId, maxIds, start, ids, count, &GWSState::markerBundles);
}

static Gtxbundl realizeTextBundle(const WorkstationType &type, Gtxbundl bundle)
{
    const Gtxfac &facility = type.description.textFacilities;
    bundle.expansion = std::clamp(bundle.expansion, facility.min_exp, facility.max_exp);
    return bundle;
}

Gint gsettextrep(Gint wsId, Gint index, const Gtxbundl *value)
{
    return setBundle(wsId, index, value, &GWSState::textBundles, GERROR_INVALID_TEXT_INDEX,
        GFN_SET_TEXT_REPRESENTATION, [](const GWSState &state, const Gtxbundl &bundle) {
            if (bundle.fp.font == 0)
            {
                return GERROR_TEXT_FONT_ZERO;
            }
            const Gtxfac &facility = findWorkstationType(state.type)->description.textFacilities;
            const Gtxfp *begin = facility.fp_list;
            const Gtxfp *end = begin + facility.fps;
            const auto matches = [&](Gtxfp entry) {
                return entry.font == bundle.fp.font && entry.prec == bundle.fp.prec;
            };
            if (std::none_of(begin, end, matches))
            {
                const std::vector<Gtxfp> &hershey = gks::hersheyStrokeFacilities(facility);
                const bool outline = bundle.fp.prec == GP_STROKE && gks::findOutlineFont(bundle.fp.font)
                    && gks::hasStrokePrecision(facility);
                if (!outline && std::none_of(hershey.begin(), hershey.end(), matches))
                {
                    return GERROR_FONT_PREC_NOT_SUPPORTED;
                }
            }
            return bundle.expansion > 0 && std::isfinite(bundle.expansion)
                ? GERROR_NONE : GERROR_CHAR_EXPANSION_NOT_POSITIVE;
        });
}

Gint ginqtextrep(Gint wsId, Gint index, Ginqtype type, Gtxbundl *value)
{
    return inquireBundle(wsId, index, type, value, &GWSState::textBundles,
        GERROR_INVALID_TEXT_INDEX, GERROR_TEXT_REP_NOT_DEFINED, realizeTextBundle);
}

Gint ginqtextindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    return inquireBundleIndices(wsId, maxIds, start, ids, count, &GWSState::textBundles);
}

Gint gsetfillrep(Gint wsId, Gint index, const Gflbundl *value)
{
    return setBundle(wsId, index, value, &GWSState::fillBundles, GERROR_INVALID_FILL_INDEX,
        GFN_SET_FILL_REPRESENTATION, [](const GWSState &state, const Gflbundl &bundle) {
            const WorkstationType &type = *findWorkstationType(state.type);
            if (!supportsFillInterior(type, bundle.interior))
            {
                return GERROR_FILL_STYLE_NOT_SUPPORTED;
            }
            if (bundle.style == 0)
            {
                return GERROR_FILL_STYLE_ZERO;
            }
            if (bundle.interior == GHATCH)
            {
                const Gintlist &hatches = type.description.availFillAreaHatchStyles;
                const Gint *begin = hatches.integers;
                const Gint *end = begin + hatches.number;
                if (std::find(begin, end, bundle.style) == end)
                {
                    return GERROR_HATCH_STYLE_NOT_SUPPORTED;
                }
            }
            if (bundle.interior == GPATTERN && bundle.style < 1)
            {
                return GERROR_INVALID_PATTERN_INDEX;
            }
            return GERROR_NONE;
        });
}

Gint ginqfillrep(Gint wsId, Gint index, Ginqtype type, Gflbundl *value)
{
    return inquireBundle(wsId, index, type, value, &GWSState::fillBundles,
        GERROR_INVALID_FILL_INDEX, GERROR_FILL_REP_NOT_DEFINED, realizeFillBundle);
}

Gint ginqfillindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    return inquireBundleIndices(wsId, maxIds, start, ids, count, &GWSState::fillBundles);
}

static GError checkPatternWorkstation(Gint wsId, const void *value)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (const GError error = checkWorkstationInquiry(wsId, value))
    {
        return error;
    }
    return supportsFillInterior(*findWorkstationType(findWorkstation(wsId)->type), GPATTERN)
        ? GERROR_NONE : GERROR_PATTERN_NOT_SUPPORTED;
}

Gint gsetpatrep(Gint wsId, Gint index, size_t capacity, const Gptbundl *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    constexpr GFunction function = GFN_SET_PATTERN_REPRESENTATION;
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (const GError error = checkWorkstationMutation(wsId, true))
    {
        return reportError(error, function, g_errFile);
    }
    if (const GError error = checkPatternWorkstation(wsId, value))
    {
        return reportError(error, function, g_errFile);
    }
    if (index < 1 || index > maxPatternIndex)
    {
        return reportError(GERROR_INVALID_PATTERN_INDEX, function, g_errFile);
    }
    if (!value->colors)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    const std::size_t width = value->dimensions.x_dim;
    const std::size_t height = value->dimensions.y_dim;
    if (!width || !height || height > std::min(capacity, std::vector<Gint>{}.max_size()) / width)
    {
        return reportError(GERROR_INVALID_COLOR_DIMENSIONS, function, g_errFile);
    }
    GWSState &state = *findWorkstation(wsId);
    const Gint *end = value->colors + width * height;
    const Gint *begin = value->colors;
    if (std::any_of(begin, end, [&](Gint color) { return color < 0 || color >= state.colorCount; }))
    {
        return reportError(GERROR_INVALID_COLOR_INDEX, function, g_errFile);
    }
    try
    {
        std::shared_ptr<gks::IndexedPattern> pattern = std::make_shared<gks::IndexedPattern>(
            gks::IndexedPattern{value->dimensions, std::vector<Gint>(begin, end)});
        if (!recordPattern(state, index, *pattern))
        {
            return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
        }
        state.patterns[index] = std::move(pattern);
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
    return requestBundleRegeneration(state, function);
}

Gint ginqpatrep(Gint wsId, Gint index, Ginqtype type, size_t capacity, Gptbundl *value)
{
    if (const GError error = checkPatternWorkstation(wsId, value))
    {
        return error;
    }
    if (index < 1 || index > maxPatternIndex)
    {
        return GERROR_INVALID_PATTERN_INDEX;
    }
    if (type != GSET && type != GREALIZED)
    {
        return GERROR_INVALID_ENUM;
    }
    if (capacity && !value->colors)
    {
        return GERROR_C_NULLPTR;
    }
    const GWSState &state = *findWorkstation(wsId);
    if (const std::shared_ptr<const gks::IndexedPattern> &pattern = state.patterns[index])
    {
        value->dimensions = pattern->dimensions;
        std::copy_n(pattern->colors.begin(), std::min(capacity, pattern->colors.size()), value->colors);
        return GERROR_NONE;
    }
    const WorkstationType &profile = *findWorkstationType(state.type);
    if (index > profile.predefinedPatterns || !profile.predefinedPattern)
    {
        return GERROR_PATTERN_REP_NOT_DEFINED;
    }
    const std::size_t limit = std::numeric_limits<Gint>::max();
    profile.predefinedPattern(index, static_cast<Gint>(std::min(capacity, limit)), *value);
    return GERROR_NONE;
}

Gint ginqpatindices(Gint wsId, Gint maxIds, Gint start, Gintlist *ids, Gint *count)
{
    if (const GError error = checkPatternWorkstation(wsId, ids))
    {
        return error;
    }
    const GWSState &state = *findWorkstation(wsId);
    const Gint predefined = findWorkstationType(state.type)->predefinedPatterns;
    Gint indices[maxPatternIndex]{};
    Gint total = 0;
    for (Gint index = 1; index <= maxPatternIndex; ++index)
    {
        if (index <= predefined || state.patterns[index])
        {
            indices[total++] = index;
        }
    }
    return inquireWorkstationIds(indices, total, maxIds, start, ids, count);
}

static bool isColorComponent(Gfloat component)
{
    return component >= 0.0f && component <= 1.0f;
}

static GError exchangeIbm7371Pen(const Gibm7371penexchange &exchange)
{
    if (const GError error = checkWorkstationMutation(exchange.wsId, true))
    {
        return error;
    }
    GWSState &state = *findWorkstation(exchange.wsId);
    if (state.type != GWSTYPE_IBM7371)
    {
        return GERROR_INVALID_WSTYPE;
    }
    const Gcobundl *ink = exchange.ink;
    if (!ink || !exchange.handler)
    {
        return GERROR_C_NULLPTR;
    }
    if (!isColorComponent(ink->red) || !isColorComponent(ink->green) || !isColorComponent(ink->blue))
    {
        return GERROR_INVALID_COLOR;
    }
    struct CallbackGuard
    {
        CallbackGuard() { g_inErrorHandler = true; }
        ~CallbackGuard() { g_inErrorHandler = false; }
    } guard;
    return state.backend->exchangePlotterPen(*ink, exchange.handler, exchange.context);
}

Gint gexchangeibm7371pen(Gint wsId, const Gcobundl *ink,
    Gibm7371penhandler handler, void *context)
{
    Gescin record{};
    record.ibm7371PenExchange = {wsId, ink, handler, context};
    return gescape(GESC_IBM7371_EXCHANGE_PEN, &record, 0, nullptr, nullptr);
}

Gint gsetcolorrep(Gint wsId, Gint index, Gcobundl *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Gcobundl previous{};
    const Gint status = setWorkstationValue<Gcobundl>(
        [&]() -> Gcobundl &
        {
            Gcobundl &color = findWorkstation(wsId)->colorTable[index];
            previous = color;
            return color;
        },
        value, GFN_SET_COLOR_REPRESENTATION,
        [wsId, index, value]
        {
            if (const GError error = checkWorkstationMutation(wsId, true))
            {
                return error;
            }
            if (index < 0 || index >= findWorkstation(wsId)->colorCount)
            {
                return GERROR_INVALID_COLOR_INDEX;
            }
            if (!isColorComponent(value->red) || !isColorComponent(value->green)
                || !isColorComponent(value->blue))
            {
                return GERROR_INVALID_COLOR;
            }
            return GERROR_NONE;
        });
    if (status == GERROR_NONE)
    {
        GWSState &state = *findWorkstation(wsId);
        state.backend->setColor(index, *value);
        const WorkstationType &type = *findWorkstationType(state.type);
        if (type.redrawOnColorChange && (index == 0 || !pictureIsEmpty(state)))
        {
            const auto realize = [&](const Gcobundl &color)
            {
                return type.realizeOpenColor ? type.realizeOpenColor(*state.backend, index, color)
                    : type.realizeColor(color);
            };
            const Gcobundl oldColor = realize(previous);
            const Gcobundl newColor = realize(*value);
            if (oldColor.red != newColor.red || oldColor.green != newColor.green
                || oldColor.blue != newColor.blue)
            {
                state.redrawNeeded = true;
                return presentWorkstationOutput(state, GFN_SET_COLOR_REPRESENTATION);
            }
        }
        if (type.presentsColorChanges)
        {
            return presentWorkstationOutput(state, GFN_SET_COLOR_REPRESENTATION);
        }
    }
    return status;
}

static Gint requestTransform(GWSState &state, GFunction function)
{
    if (pictureIsEmpty(state) && !state.redrawNeeded)
    {
        commitWorkstationTransform(state);
        return GERROR_NONE;
    }
    state.transform.wstus = GPENDING;
    return state.deferral.irgmode == GALLOWED
        ? updateWorkstation(state, true, function) : GERROR_NONE;
}

Gint gsetwsviewport(Gint wsId, Glimit *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    const Gint status = setWorkstationValue<Glimit>(
        [=]() -> Glimit & { return findWorkstation(wsId)->transform.request.v; },
        value, GFN_SET_WORKSTATION_VIEWPORT,
        [wsId, value]
        {
            if (const GError error = checkWorkstationMutation(wsId, false))
            {
                return error;
            }
            if (!rectIsValid(value))
            {
                return GERROR_INVALID_RECT;
            }
            const Glimit &bounds = findWorkstation(wsId)->deviceViewport;
            if (value->xmin < bounds.xmin || value->xmax > bounds.xmax
                || value->ymin < bounds.ymin || value->ymax > bounds.ymax)
            {
                return GERROR_WS_VIEWPORT_NOT_IN_DISPLAY;
            }
            return GERROR_NONE;
        });
    if (status == GERROR_NONE)
    {
        GWSState &state = *findWorkstation(wsId);
        if (!recordMetafile(state, gks::MetafileItem::Viewport,
                value->xmin, value->xmax, value->ymin, value->ymax))
        {
            return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_SET_WORKSTATION_VIEWPORT, g_errFile);
        }
        state.useDefaultViewport = false;
        return requestTransform(state, GFN_SET_WORKSTATION_VIEWPORT);
    }
    return status;
}

Gint gsetwswindow(Gint wsId, Glimit *value)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    const Gint status = setWorkstationValue<Glimit>(
        [=]() -> Glimit & { return findWorkstation(wsId)->transform.request.w; },
        value, GFN_SET_WORKSTATION_WINDOW,
        [wsId, value]{
            if (const GError error = checkWorkstationMutation(wsId, false))
            {
                return error;
            }
            if (!rectIsValid(value))
            {
                return GERROR_INVALID_RECT;
            }
            return GERROR_NONE;
        });
    if (status == GERROR_NONE)
    {
        GWSState &state = *findWorkstation(wsId);
        if (!recordMetafile(state, gks::MetafileItem::Window,
                value->xmin, value->xmax, value->ymin, value->ymax))
        {
            return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_SET_WORKSTATION_WINDOW, g_errFile);
        }
        return requestTransform(state, GFN_SET_WORKSTATION_WINDOW);
    }
    return status;
}

////////////////////////////////////////////////////////////////

namespace
{
Gpoint normalizePoint(const Gpoint &point, const Gtran &transform)
{
    const Glimit &window = transform.w;
    const Glimit &viewport = transform.v;
    return {
        viewport.xmin + (point.x - window.xmin) * (viewport.xmax - viewport.xmin)
            / (window.xmax - window.xmin),
        viewport.ymin + (point.y - window.ymin) * (viewport.ymax - viewport.ymin)
            / (window.ymax - window.ymin)
    };
}

const Gtran &currentNormalization()
{
    return normalizationTransform(g_gksState.currentTransform);
}

Gpoint denormalizePoint(const Gpoint &point, const Gtran &transform)
{
    return normalizePoint(point, {transform.v, transform.w});
}

Gpoint normalizeVector(const Gpoint &vector, const Gtran &transform)
{
    return {
        vector.x * (transform.v.xmax - transform.v.xmin) / (transform.w.xmax - transform.w.xmin),
        vector.y * (transform.v.ymax - transform.v.ymin) / (transform.w.ymax - transform.w.ymin)
    };
}

gks::Text makeText(const Gpoint &anchor, const Gchar *string, const Gtran &transform)
{
    const Gpoint base = g_gksState.currentCharBase;
    const Gfloat height = g_gksState.currentCharHeight;
    const Gfloat width = g_gksState.currentCharWidth;
    return {
        normalizePoint(anchor, transform),
        normalizeVector({base.x * width, base.y * width}, transform),
        normalizeVector({-base.y * height, base.x * height}, transform),
        string,
        g_gksState.clipping == GCLIP ? std::optional<Glimit>(transform.v) : std::nullopt,
        g_gksState.currentTextAlign,
        g_gksState.currentTextPath,
        g_gksState.currentTextFontPrec, g_gksState.currentTextColorIndex,
        g_gksState.currentCharExpandFactor, g_gksState.currentCharSpacing
    };
}

std::vector<Gpoint> normalizePoints(Gint count, const Gpoint *points, const Gtran &transform)
{
    std::vector<Gpoint> normalized;
    normalized.reserve(count);
    for (Gint i = 0; i < count; ++i)
    {
        normalized.push_back(normalizePoint(points[i], transform));
    }
    return normalized;
}

gks::FillArea makeFillArea(std::vector<Gpoint> points, const Gtran &transform)
{
    return {std::move(points),
        g_gksState.clipping == GCLIP ? std::optional<Glimit>(transform.v) : std::nullopt,
        g_gksState.currentFillStyle, g_gksState.currentFillStyleIndex,
        g_gksState.currentFillColorIndex,
        normalizeVector({g_gksState.currentPatternSize.x, 0}, transform),
        normalizeVector({0, g_gksState.currentPatternSize.y}, transform),
        normalizePoint(g_gksState.currentPatternRef, transform)};
}

Gint realizeColorIndex(Gint index, Gint colorCount)
{
    return index < 0 || index >= colorCount ? 1 : index;
}

void realizePrimitive(RetainedPolyline &line, const GWSState &state, const PrimitiveBinding &binding)
{
    const WorkstationType &type = *findWorkstationType(state.type);
    const Glnbundl bundle = realizeLineBundle(type, bundleForDrawing(state.lineBundles, binding.index));
    const Gasfs &asf = binding.aspects;
    line.lineType = asf.ln_type == GBUNDLED ? bundle.type : line.lineType;
    line.widthScale = asf.ln_width == GBUNDLED ? bundle.width : line.widthScale;
    line.colorIndex = realizeColorIndex(asf.ln_color == GBUNDLED ? bundle.color : line.colorIndex,
        state.colorCount);
}

void realizePrimitive(RetainedPolymarker &markers, const GWSState &state, const PrimitiveBinding &binding)
{
    const Gmkbundl &bundle = bundleForDrawing(state.markerBundles, binding.index);
    const Gasfs &asf = binding.aspects;
    markers.type = asf.mk_type == GBUNDLED ? bundle.type : markers.type;
    markers.size = asf.mk_size == GBUNDLED ? bundle.size : markers.size;
    markers.colorIndex = realizeColorIndex(asf.mk_color == GBUNDLED ? bundle.color : markers.colorIndex,
        state.colorCount);
}

void realizePrimitive(gks::Text &text, const GWSState &state, const PrimitiveBinding &binding)
{
    const Gtxbundl bundle = realizeTextBundle(*findWorkstationType(state.type),
        bundleForDrawing(state.textBundles, binding.index));
    const Gasfs &asf = binding.aspects;
    text.font = asf.tx_fp == GBUNDLED ? bundle.fp : text.font;
    text.expansion = asf.tx_exp == GBUNDLED ? bundle.expansion : text.expansion;
    text.spacing = asf.tx_space == GBUNDLED ? bundle.spacing : text.spacing;
    text.colorIndex = realizeColorIndex(asf.tx_color == GBUNDLED ? bundle.color : text.colorIndex,
        state.colorCount);
}

void realizePrimitive(gks::FillArea &area, const GWSState &state, const PrimitiveBinding &binding)
{
    const Gflbundl &bundle = bundleForDrawing(state.fillBundles, binding.index);
    const Gasfs &asf = binding.aspects;
    area.interior = asf.fl_inter == GBUNDLED ? bundle.interior : area.interior;
    area.styleIndex = asf.fl_style == GBUNDLED ? bundle.style : area.styleIndex;
    area.colorIndex = realizeColorIndex(asf.fl_color == GBUNDLED ? bundle.color : area.colorIndex,
        state.colorCount);
    if (area.interior == GPATTERN)
    {
        const WorkstationType &type = *findWorkstationType(state.type);
        const bool custom = area.styleIndex >= 1 && area.styleIndex <= maxPatternIndex
            && state.patterns[area.styleIndex];
        const bool native = type.predefinedPatterns > 0
            ? area.styleIndex >= 1 && area.styleIndex <= type.predefinedPatterns
            : type.usesTekPanelPatterns;
        if (!custom && !native)
        {
            area.styleIndex = 1;
        }
        if (area.styleIndex >= 1 && area.styleIndex <= maxPatternIndex)
        {
            area.indexedPattern = state.patterns[area.styleIndex];
            if (!area.indexedPattern && area.styleIndex > 1
                && (state.type == GWSTYPE_HP2393A || state.type == GWSTYPE_HP2397A
                    || state.type == GWSTYPE_HP2627A))
            {
                area.indexedPattern = gks::hp239xPresetPattern(area.styleIndex);
            }
            else if (!area.indexedPattern && state.type == GWSTYPE_HP2623A)
            {
                area.indexedPattern = gks::hp2623aPresetPattern(area.styleIndex);
            }
        }
    }
}

void realizePrimitive(gks::CellArray &array, const GWSState &state, const PrimitiveBinding &binding)
{
    for (Gint &color : array.colors)
    {
        color = realizeColorIndex(color, state.colorCount);
    }
}

Gpoint applySegmentVector(const Gpoint &point, const Gfloat matrix[2][3])
{
    return {point.x * matrix[0][0] + point.y * matrix[1][0],
        point.x * matrix[0][1] + point.y * matrix[1][1]};
}

Gpoint applySegmentPoint(const Gpoint &point, const Gfloat matrix[2][3])
{
    const Gpoint vector = applySegmentVector(point, matrix);
    return {vector.x + matrix[0][2], vector.y + matrix[1][2]};
}

void transformSegmentPoints(std::vector<Gpoint> &points, const Gfloat matrix[2][3])
{
    for (Gpoint &point : points)
    {
        point = applySegmentPoint(point, matrix);
    }
}

template<typename MapPoint, typename MapVector>
gks::GdpPath mapGdp(gks::GdpPath curve, MapPoint mapPoint, MapVector mapVector)
{
    curve.center = mapPoint(curve.center);
    curve.axisX = mapVector(curve.axisX);
    curve.axisY = mapVector(curve.axisY);
    curve.start = mapPoint(curve.start);
    curve.through = mapPoint(curve.through);
    curve.end = mapPoint(curve.end);
    for (std::array<Gpoint, 4> &cubic : curve.cubics)
    {
        for (Gpoint &point : cubic)
        {
            point = mapPoint(point);
        }
    }
    return curve;
}

std::shared_ptr<const gks::GdpPath> transformGdp(const gks::GdpPath &curve, const Gfloat matrix[2][3])
{
    return std::make_shared<const gks::GdpPath>(mapGdp(curve,
        [&](Gpoint point) { return applySegmentPoint(point, matrix); },
        [&](Gpoint vector) { return applySegmentVector(vector, matrix); }));
}

void drawTransformed(gks::Workstation &backend, Gwstype type, RetainedPolyline &line,
    const Gfloat matrix[2][3], const Gtran &transform)
{
    if (line.curve)
    {
        line.curve = transformGdp(*line.curve, matrix);
        drawPrimitive(backend, line, transform);
        return;
    }
    transformSegmentPoints(line.points, matrix);
    if (line.clip && !keepsPolylineBeforeClipping(type))
    {
        gks::forEachClippedPolyline(line.points, *line.clip, [&](const std::vector<Gpoint> &path) {
            backend.polyline(path, transform, line.lineType, line.colorIndex,
                line.widthScale, &*line.clip);
        });
    }
    else
    {
        drawPrimitive(backend, line, transform);
    }
}

Gpoint transformedMarkerUp(Gint type, const Gfloat matrix[2][3])
{
    if (type == GMK_HP135X_LEFT_POINTER)
    {
        // The pointer faces along its horizontal axis, including reflections.
        const Gpoint right = applySegmentVector({1, 0}, matrix);
        return {-right.y, right.x};
    }
    return applySegmentVector({0, 1}, matrix);
}

void drawTransformed(gks::Workstation &backend, [[maybe_unused]] Gwstype type, RetainedPolymarker &markers,
    const Gfloat matrix[2][3], const Gtran &transform)
{
    transformSegmentPoints(markers.centers, matrix);
    markers.markerUp = transformedMarkerUp(markers.type, matrix);
    drawPrimitive(backend, markers, transform);
}

void drawTransformed(gks::Workstation &backend, [[maybe_unused]] Gwstype type, gks::Text &text,
    const Gfloat matrix[2][3], const Gtran &transform)
{
    text.anchor = applySegmentPoint(text.anchor, matrix);
    text.base = applySegmentVector(text.base, matrix);
    text.up = applySegmentVector(text.up, matrix);
    drawPrimitive(backend, text, transform);
}

void drawTransformed(gks::Workstation &backend, [[maybe_unused]] Gwstype type, gks::FillArea &area,
    const Gfloat matrix[2][3], const Gtran &transform)
{
    if (area.curve)
    {
        area.curve = transformGdp(*area.curve, matrix);
    }
    else
    {
        transformSegmentPoints(area.points, matrix);
    }
    area.patternReference = applySegmentPoint(area.patternReference, matrix);
    area.patternWidth = applySegmentVector(area.patternWidth, matrix);
    area.patternHeight = applySegmentVector(area.patternHeight, matrix);
    drawPrimitive(backend, area, transform);
}

void drawTransformed(gks::Workstation &backend, Gwstype type, gks::CellArray &array,
    const Gfloat matrix[2][3], const Gtran &transform)
{
    if (matrix[0][1] == 0.0f && matrix[1][0] == 0.0f)
    {
        array.rectangle.ul = applySegmentPoint(array.rectangle.ul, matrix);
        array.rectangle.lr = applySegmentPoint(array.rectangle.lr, matrix);
        drawPrimitive(backend, array, transform);
        return;
    }
    const bool solid = supportsFillInterior(*findWorkstationType(type), GSOLID);
    const Glimit *clip = array.clip ? &*array.clip : nullptr;
    for (Guint row = 0; row < array.dimensions.y_dim; ++row)
    {
        for (Guint column = 0; column < array.dimensions.x_dim; ++column)
        {
            const Grect cell = array.cellRectangle(column, row);
            std::vector<Gpoint> contour{cell.ul, {cell.lr.x, cell.ul.y},
                cell.lr, {cell.ul.x, cell.lr.y}};
            transformSegmentPoints(contour, matrix);
            const Gint color = array.colorAt(column, row);
            if (solid)
            {
                backend.fillArea({std::move(contour), array.clip, GSOLID, 1, color}, transform);
            }
            else
            {
                const Glimit &bounds = clip ? *clip : transform.w;
                gks::forEachFillSpan(contour, transform, clip, [&](const std::vector<Gpoint> &span) {
                    gks::forEachClippedPolyline(span, bounds, [&](const std::vector<Gpoint> &path) {
                        backend.polyline(path, transform, GLN_SOLID, color, 1.0f, clip);
                    });
                });
            }
        }
    }
}

template<typename Primitive>
void limitMetafileColors(Primitive &primitive, Gint colorCount)
{
    primitive.colorIndex = realizeColorIndex(primitive.colorIndex, colorCount);
}

void limitMetafileColors(gks::CellArray &array, Gint colorCount)
{
    for (Gint &color : array.colors)
    {
        color = realizeColorIndex(color, colorCount);
    }
}

void limitMetafileColors(gks::FillArea &area, Gint colorCount)
{
    area.colorIndex = realizeColorIndex(area.colorIndex, colorCount);
    if (!area.indexedPattern || std::none_of(area.indexedPattern->colors.begin(),
            area.indexedPattern->colors.end(), [colorCount](Gint index) { return index >= colorCount; }))
    {
        return;
    }
    std::shared_ptr<gks::IndexedPattern> pattern =
        std::make_shared<gks::IndexedPattern>(*area.indexedPattern);
    for (Gint &index : pattern->colors)
    {
        index = realizeColorIndex(index, colorCount);
    }
    area.indexedPattern = std::move(pattern);
}

void realizePictureEntry(RetainedPrimitive &primitive, const PictureEntry &entry, const GWSState &state)
{
    std::visit([&](auto &value) {
        if (entry.binding)
        {
            realizePrimitive(value, state, *entry.binding);
        }
        else
        {
            limitMetafileColors(value, state.colorCount);
        }
    }, primitive);
}

PrimitiveTransform composeTransform(const Gfloat outer[2][3], const Gfloat inner[2][3])
{
    PrimitiveTransform result{};
    // The first two stored pairs are the transformed x and y basis vectors.
    for (int basis = 0; basis < 2; ++basis)
    {
        const Gpoint vector = applySegmentVector({inner[basis][0], inner[basis][1]}, outer);
        result.matrix[basis][0] = vector.x;
        result.matrix[basis][1] = vector.y;
    }
    const Gpoint offset = applySegmentPoint({inner[0][2], inner[1][2]}, outer);
    result.matrix[0][2] = offset.x;
    result.matrix[1][2] = offset.y;
    return result;
}

PrimitiveTransform composeTransform(const Gfloat outer[2][3],
    const std::optional<PrimitiveTransform> &inner)
{
    if (inner)
    {
        return composeTransform(outer, inner->matrix);
    }
    PrimitiveTransform result{};
    std::copy_n(outer[0], 3, result.matrix[0]);
    std::copy_n(outer[1], 3, result.matrix[1]);
    return result;
}

PrimitiveTransform picturePlacement(const PictureEntry &entry)
{
    return entry.segment ? composeTransform(entry.segment->attributes.segtran, entry.placement)
        : *entry.placement;
}

bool residentPolylineFits(const GWSState &state, const PictureEntry &entry,
    const PrimitiveTransform &basis, const Glimit &window)
{
    const RetainedPolyline *line = std::get_if<RetainedPolyline>(&entry.primitive);
    if (!line || line->curve)
    {
        return false;
    }
    RetainedPolyline realized{{}, line->lineType, line->colorIndex, line->widthScale,
        line->clip, line->widthInNdc};
    if (entry.binding)
    {
        realizePrimitive(realized, state, *entry.binding);
    }
    if (realized.lineType != GLN_SOLID || realized.widthScale > 1)
    {
        return false;
    }

    const PrimitiveTransform original = composeTransform(basis.matrix, entry.placement);
    const PrimitiveTransform requested = picturePlacement(entry);
    const auto inside = [](const Gpoint &point, const Glimit &limits) {
        return point.x >= limits.xmin && point.x <= limits.xmax
            && point.y >= limits.ymin && point.y <= limits.ymax;
    };
    return std::all_of(line->points.begin(), line->points.end(), [&](const Gpoint &point)
    {
        const Gpoint before = applySegmentPoint(point, original.matrix);
        const Gpoint after = applySegmentPoint(point, requested.matrix);
        return inside(before, window) && inside(after, window)
            && (!line->clip || (inside(before, *line->clip) && inside(after, *line->clip)));
    });
}

std::optional<gks::ResidentImageTransform> residentImageTransform(
    const GWSState &state, const Segment &segment, Gint nativeId)
{
    const std::map<Gint, PrimitiveTransform>::const_iterator basis =
        state.residentDefinitions.find(nativeId);
    if (basis == state.residentDefinitions.end())
    {
        return std::nullopt;
    }
    const Gtran mapping = nativeWorkstationTransform(state, state.transform.current);
    for (const PictureEntry &entry : state.primitives)
    {
        if (entry.segment.get() == &segment
            && !residentPolylineFits(state, entry, basis->second, mapping.w))
        {
            return std::nullopt;
        }
    }

    const Gfloat (&old)[2][3] = basis->second.matrix;
    const Gfloat (&now)[2][3] = segment.attributes.segtran;
    const double a = old[0][0];
    const double b = old[1][0];
    const double c = old[0][1];
    const double d = old[1][1];
    const double determinant = a * d - b * c;
    if (determinant == 0 || !std::isfinite(determinant))
    {
        return std::nullopt;
    }
    const double xx = (now[0][0] * d - now[1][0] * c) / determinant;
    const double xy = (now[1][0] * a - now[0][0] * b) / determinant;
    const double yx = (now[0][1] * d - now[1][1] * c) / determinant;
    const double yy = (now[1][1] * a - now[0][1] * b) / determinant;

    const double scale = gks::workstationScale(mapping);
    const double originX = mapping.v.xmin - mapping.w.xmin * scale;
    const double originY = mapping.v.ymin - mapping.w.ymin * scale;
    const double oldX = originX + old[0][2] * scale;
    const double oldY = originY + old[1][2] * scale;
    const double newX = originX + now[0][2] * scale;
    const double newY = originY + now[1][2] * scale;
    return gks::ResidentImageTransform{
        xx, xy, yx, yy, newX - xx * oldX - xy * oldY, newY - yx * oldX - yy * oldY};
}

class FileStrokeScope
{
public:
    FileStrokeScope(GWSState &state, const PictureEntry &entry)
        : state(state), changed(!entry.fileStroke.isDefault()
              && std::holds_alternative<RetainedPolyline>(entry.primitive))
    {
        if (changed)
        {
            select(entry.fileStroke);
        }
    }

    ~FileStrokeScope()
    {
        if (changed)
        {
            select({});
        }
    }

private:
    void select(const gks::FileStrokeStyle &style)
    {
        if (state.type == GWSTYPE_PDF)
        {
            gks::selectPdfStrokeStyle(*state.backend, style);
        }
        else
        {
            gks::selectPostScriptStrokeStyle(*state.backend, style);
        }
    }

    GWSState &state;
    const bool changed;
};

void drawPlacedPictureEntry(gks::Workstation &backend, const GWSState &state,
    const PictureEntry &entry, const Gtran &transform)
{
    RetainedPrimitive primitive = entry.primitive;
    realizePictureEntry(primitive, entry, state);
    const PrimitiveTransform placement = picturePlacement(entry);
    std::visit([&](auto &value) {
        drawTransformed(backend, state.type, value, placement.matrix, transform);
    }, primitive);
}

class HpPresentationScope
{
public:
    HpPresentationScope(gks::Workstation &target,
        const std::optional<Ghp135xpresentation> &presentation) : target(target)
    {
        if (presentation)
        {
            previous = gks::hp135xPresentation(target);
            gks::setHp135xPresentation(target, *presentation);
        }
    }

    ~HpPresentationScope()
    {
        if (previous)
        {
            gks::setHp135xPresentation(target, *previous);
        }
    }

private:
    gks::Workstation &target;
    std::optional<Ghp135xpresentation> previous;
};

bool patchHpResidentPicture(GWSState &state, const Segment &segment, Gint id)
{
    const Gtran transform = nativeWorkstationTransform(state, state.transform.current);
    return gks::patchHp135xResidentImage(*state.backend, id,
        [&](gks::Workstation &image)
        {
            for (const PictureEntry &entry : state.primitives)
            {
                if (entry.segment.get() == &segment)
                {
                    const HpPresentationScope scope(image, entry.hpPresentation);
                    drawPlacedPictureEntry(image, state, entry, transform);
                }
            }
        });
}

static bool recordOutlineText(GWSState &state, const PictureEntry &entry)
{
    const gks::Text *text = std::get_if<gks::Text>(&entry.primitive);
    if (!text)
    {
        return false;
    }
    const Gtxfp &selected = entry.binding && entry.binding->aspects.tx_fp == GBUNDLED
        ? bundleForDrawing(state.textBundles, entry.binding->index).fp : text->font;
    if (selected.prec != GP_STROKE || !gks::findOutlineFont(selected.font))
    {
        return false;
    }

    RetainedPrimitive realized = *text;
    realizePictureEntry(realized, entry, state);
    // Use subpixel precision at an 8192-pixel replay scale, independent of
    // the recording workstation's dimensions and the original face.
    constexpr double replayScale = 8192;
    return gks::forEachOutlineFill(std::get<gks::Text>(realized), replayScale, [&](const gks::FillArea &area) {
        gks::writeMetafilePrimitive(*state.backend, area, {}, entry.placement, entry.pickIdentifier);
    });
}

void drawPictureEntry(GWSState &state, const PictureEntry &entry, const Gtran &transform)
{
    if (recordsGksm(state))
    {
        if (!recordOutlineText(state, entry))
        {
            gks::writeMetafilePrimitive(*state.backend, entry.primitive, entry.binding, entry.placement,
                entry.pickIdentifier);
        }
        return;
    }
    const FileStrokeScope scope(state, entry);
    const HpPresentationScope hpScope(*state.backend, entry.hpPresentation);
    if (!entry.segment && !entry.placement)
    {
        drawRetainedPrimitive(*state.backend, entry.primitive, transform);
        return;
    }
    if (entry.segment && entry.segment->attributes.vis == GINVISIBLE)
    {
        return;
    }
    drawPlacedPictureEntry(*state.backend, state, entry, transform);
}

void includePoint(Glimit &limits, const Gpoint &point)
{
    limits.xmin = std::min(limits.xmin, point.x);
    limits.xmax = std::max(limits.xmax, point.x);
    limits.ymin = std::min(limits.ymin, point.y);
    limits.ymax = std::max(limits.ymax, point.y);
}

std::optional<Glimit> pictureEntryBounds(const PictureEntry &entry, const GWSState &state)
{
    const PrimitiveTransform placement = picturePlacement(entry);
    return std::visit([&](const auto &primitive) -> std::optional<Glimit> {
        const Gfloat inf = std::numeric_limits<Gfloat>::infinity();
        Glimit box{inf, -inf, inf, -inf};
        const auto include = [&](const Gpoint &point) {
            includePoint(box, applySegmentPoint(point, placement.matrix));
        };
        using Primitive = std::decay_t<decltype(primitive)>;
        if constexpr (std::is_same_v<Primitive, RetainedPolymarker>)
        {
            for (const Gpoint &point : primitive.centers)
            {
                include(point);
            }
        }
        else if constexpr (std::is_same_v<Primitive, gks::CellArray>)
        {
            const Grect &rect = primitive.rectangle;
            include(rect.ul);
            include({rect.lr.x, rect.ul.y});
            include(rect.lr);
            include({rect.ul.x, rect.lr.y});
        }
        else if constexpr (std::is_same_v<Primitive, gks::Text>)
        {
            gks::Text text = primitive;
            if (entry.binding)
            {
                realizePrimitive(text, state, *entry.binding);
            }
            const Gextent extent = gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
            include(extent.corner_1);
            include(extent.corner_2);
            include(extent.corner_3);
            include(extent.corner_4);
        }
        else
        {
            for (const Gpoint &point : primitive.points)
            {
                include(point);
            }
        }
        if (primitive.clip)
        {
            box.xmin = std::max(box.xmin, primitive.clip->xmin);
            box.xmax = std::min(box.xmax, primitive.clip->xmax);
            box.ymin = std::max(box.ymin, primitive.clip->ymin);
            box.ymax = std::min(box.ymax, primitive.clip->ymax);
        }
        if (box.xmin > box.xmax || box.ymin > box.ymax)
        {
            return std::nullopt;
        }
        return box;
    }, entry.primitive);
}

void drawSegmentHighlights(GWSState &state, const Gtran &transform)
{
    std::map<const Segment *, Glimit> outlines;
    for (const PictureEntry &entry : state.primitives)
    {
        if (!entry.segment || entry.segment->attributes.vis != GVISIBLE
            || entry.segment->attributes.hilight != GHIGHLIGHTED)
        {
            continue;
        }
        if (const std::optional<Glimit> box = pictureEntryBounds(entry, state))
        {
            Glimit &outline = outlines.emplace(entry.segment.get(), *box).first->second;
            includePoint(outline, {box->xmin, box->ymin});
            includePoint(outline, {box->xmax, box->ymax});
        }
    }
    const Gfloat scale = gks::workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        return;
    }
    const Gfloat pad = 2.0f / scale;
    for (const auto &[segment, box] : outlines)
    {
        const Gfloat left = box.xmin - pad;
        const Gfloat right = box.xmax + pad;
        const Gfloat bottom = box.ymin - pad;
        const Gfloat top = box.ymax + pad;
        state.backend->polyline({{left, bottom}, {right, bottom}, {right, top},
            {left, top}, {left, bottom}}, transform, GLN_DASHED, 1, 1.0f, nullptr);
    }
}

gks::SegmentMotionDraw captureSegmentMotion(const GWSState &state, const PictureEntry &entry,
    const Gtran &transform)
{
    RetainedPrimitive primitive = entry.primitive;
    realizePictureEntry(primitive, entry, state);
    const PrimitiveTransform placement = picturePlacement(entry);
    return [primitive = std::move(primitive), placement, transform, type = state.type]
        (gks::Workstation &target)
    {
        RetainedPrimitive copy = primitive;
        std::visit([&](auto &value) {
            drawTransformed(target, type, value, placement.matrix, transform);
        }, copy);
    };
}

void drawSubmittedEntry(GWSState &state)
{
    if (isWiss(state))
    {
        std::visit([](auto &primitive) {
            if (!primitive.clip)
            {
                primitive.clip = Glimit{0, 1, 0, 1};
            }
        }, state.primitives.back().primitive);
        return;
    }
    const PictureEntry &entry = state.primitives.back();
    if (entry.segment && entry.segment->attributes.vis == GVISIBLE && !recordsGksm(state))
    {
        const Gsegattr &attributes = entry.segment->attributes;
        // Replaying is conservative because strokes and glyphs can extend
        // beyond their nominal geometry in workstation coordinates.
        const bool higherPriorityVisible = std::any_of(state.primitives.begin(),
            std::prev(state.primitives.end()), [&](const PictureEntry &previous) {
                return previous.segment && previous.segment->attributes.vis == GVISIBLE
                    && previous.segment->attributes.pri > attributes.pri;
            });
        state.redrawNeeded = state.redrawNeeded || higherPriorityVisible
            || attributes.hilight == GHIGHLIGHTED;
        if (state.redrawNeeded && state.deferral.defmode == GASAP
            && state.deferral.irgmode == GALLOWED)
        {
            return;
        }
    }
    const Gtran transform = nativeWorkstationTransform(state, state.transform.current);
    if (state.deferral.defmode != GASAP && canScheduleMotion(entry)
        && state.backend->schedulesSegmentMotion()
        && gks::queueTerminalSegmentMotion(*state.backend, captureSegmentMotion(state, entry, transform)))
    {
        return;
    }
    gks::flushTerminalSegmentMotion(*state.backend);
    drawPictureEntry(state, entry, transform);
}

template <typename Primitive>
void dispatchPrimitive(const Primitive &primitive, Gint bundleIndex,
    bool (*select)(const GWSState &state) = nullptr)
{
    const PrimitiveBinding binding{g_gksState.asfs, bundleIndex};
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        if (select && !select(state))
        {
            continue;
        }
        if (g_openSegment)
        {
            retainPictureEntry(state, {primitive, g_openSegment, binding, {}, g_gksState.pickIdentifier});
        }
        else if (!isWiss(state))
        {
            Primitive realized = primitive;
            realizePrimitive(realized, state, binding);
            retainPictureEntry(state, {std::move(realized), {}, {}});
        }
        else
        {
            continue;
        }
        drawSubmittedEntry(state);
    }
}

void dispatchPolyline(const std::vector<Gpoint> &points, std::optional<Glimit> clip,
    bool (*select)(const GWSState &state) = nullptr)
{
    dispatchPrimitive(RetainedPolyline{points, g_gksState.currentLineType,
        g_gksState.currentLineColorIndex, g_gksState.currentLineWidthScale, clip},
        g_gksState.currentLineIndex, select);
}

} // namespace

static Gint submitGdp(Gint numPoints, const Gpoint *points, Gint gdpId, const Ggdprec *data)
{
    constexpr GFunction function = GFN_GENERALIZED_DRAWING_PRIMITIVE;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        return reportError(GERROR_NOT_STATE_WSAC_SGOP, function, g_errFile);
    }
    const bool seedFill = gdpId == GGDP_AED_BOUNDARY_FILL;
    const bool intensityPoint = gdpId == GGDP_TEK4014_INTENSITY_POINT;
    const bool onePoint = seedFill || intensityPoint;
    const bool supported = onePoint
        || std::find(supportedGdps.begin(), supportedGdps.end(), gdpId) != supportedGdps.end();
    const Gint expected = onePoint ? 1 : (gdpId == GGDP_CIRCLE || gdpId == GGDP_OPEN_CURVE ? 2 : 3);
    const bool interpolation = gdpId == GGDP_OPEN_CURVE || gdpId == GGDP_CLOSED_CURVE;
    const bool countValid = interpolation ? numPoints >= expected : numPoints == expected;
    if (numPoints < 0 || (supported && !countValid))
    {
        return reportError(GERROR_INVALID_NUM_POINTS, function, g_errFile);
    }
    if (!supported)
    {
        return reportError(GERROR_INVALID_GDP_ID, function, g_errFile);
    }
    if (!points)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    Gint operand = 0;
    if (onePoint)
    {
        if (!data || data->gugdp_datarec.number_integer != 1 || !data->gugdp_datarec.list_integers
            || data->gugdp_datarec.number_float || data->gugdp_datarec.number_strings)
        {
            return reportError(GERROR_INVALID_GDP_DATA, function, g_errFile);
        }
        operand = *data->gugdp_datarec.list_integers;
        if (!(seedFill ? operand >= 0 && operand <= 255 : operand >= ' ' && operand <= '}'))
        {
            return reportError(GERROR_INVALID_GDP_DATA, function, g_errFile);
        }
        if (const GError status = checkExtensionGdp(gdpId, operand))
        {
            return reportError(status, function, g_errFile);
        }
    }
    else if (data && (data->gugdp_datarec.number_integer || data->gugdp_datarec.number_float
            || data->gugdp_datarec.number_strings))
    {
        return reportError(GERROR_INVALID_GDP_DATA, function, g_errFile);
    }

    std::optional<gks::GdpPath> curve;
    switch (gdpId)
    {
    case GGDP_AED_BOUNDARY_FILL:
    case GGDP_TEK4014_INTENSITY_POINT:
        curve = gks::GdpPath{gdpId, points[0], {}, {}, points[0], points[0], points[0], 0, 0};
        if (seedFill)
        {
            curve->boundaryColor = operand;
        }
        else
        {
            curve->intensityCode = operand;
        }
        break;
    case GGDP_CIRCLE: curve = gks::circleGdp(points); break;
    case GGDP_RING: curve = gks::ringGdp(points); break;
    case GGDP_ELLIPSE: curve = gks::ellipseGdp(points); break;
    case GGDP_OPEN_CURVE:
    case GGDP_CLOSED_CURVE: curve = gks::interpolatingGdp(gdpId, numPoints, points); break;
    default: curve = gks::circularGdp(gdpId, points); break;
    }
    if (curve)
    {
        const Gtran &transform = currentNormalization();
        *curve = mapGdp(*curve,
            [&](Gpoint point) { return normalizePoint(point, transform); },
            [&](Gpoint vector) { return normalizeVector(vector, transform); });
        if (gks::finiteGdp(*curve))
        {
            const std::shared_ptr<const gks::GdpPath> geometry = std::make_shared<const gks::GdpPath>(*curve);
            std::vector<Gpoint> samples = onePoint ? std::vector<Gpoint>{curve->center}
                : gks::flattenGdp(*curve, 4096);
            if (isOpenGdp(gdpId))
            {
                const std::optional<Glimit> clip = g_gksState.clipping == GCLIP
                    ? std::optional<Glimit>(transform.v) : std::nullopt;
                dispatchPrimitive(RetainedPolyline{std::move(samples), g_gksState.currentLineType,
                    g_gksState.currentLineColorIndex, g_gksState.currentLineWidthScale, clip,
                    false, geometry}, g_gksState.currentLineIndex);
            }
            else
            {
                gks::FillArea area = makeFillArea(std::move(samples), transform);
                area.curve = geometry;
                dispatchPrimitive(area, g_gksState.currentFillIndex);
            }
            return presentImmediateOutput(function);
        }
    }
    return reportError(GERROR_INVALID_GDP_DATA, function, g_errFile);
}

Gint ggdp(Gint numPoints, Gpoint *points, Gint gdpId, Ggdprec *data)
{
    return submitGdp(numPoints, points, gdpId, data);
}

Gint gopencurve(Gint count, const Gpoint *points)
{
    return submitGdp(count, points, GGDP_OPEN_CURVE, nullptr);
}

Gint gclosedcurve(Gint count, const Gpoint *points)
{
    return submitGdp(count, points, GGDP_CLOSED_CURVE, nullptr);
}

namespace
{
Gint submitThreePointGdp(Gint id, const Gpoint *start, const Gpoint *through, const Gpoint *end)
{
    if (!start || !through || !end)
    {
        return ggdp(3, nullptr, id, nullptr);
    }
    Gpoint points[]{*start, *through, *end};
    return ggdp(3, points, id, nullptr);
}
}

Gint garc(const Gpoint *start, const Gpoint *through, const Gpoint *end)
{
    return submitThreePointGdp(GGDP_ARC, start, through, end);
}

Gint gring(const Gpoint *center, const Gpoint *inner, const Gpoint *outer)
{
    return submitThreePointGdp(GGDP_RING, center, inner, outer);
}

static Gint submitOnePointGdp(Gint id, const Gpoint *point, Gint operand)
{
    Ggdprec record{};
    record.gugdp_datarec.number_integer = 1;
    record.gugdp_datarec.list_integers = &operand;
    return submitGdp(1, point, id, &record);
}

Gint gaedboundaryfill(const Gpoint *seed, Gint boundaryColor)
{
    return submitOnePointGdp(GGDP_AED_BOUNDARY_FILL, seed, boundaryColor);
}

Gint gtek4014intensitypoint(const Gpoint *position, Gint intensityCode)
{
    return submitOnePointGdp(GGDP_TEK4014_INTENSITY_POINT, position, intensityCode);
}

Gint gchord(const Gpoint *start, const Gpoint *through, const Gpoint *end)
{
    return submitThreePointGdp(GGDP_CHORD, start, through, end);
}

Gint gsector(const Gpoint *start, const Gpoint *through, const Gpoint *end)
{
    return submitThreePointGdp(GGDP_SECTOR, start, through, end);
}

Gint gcircle(const Gpoint *center, const Gpoint *circumference)
{
    if (!center || !circumference)
    {
        return ggdp(2, nullptr, GGDP_CIRCLE, nullptr);
    }
    Gpoint points[]{*center, *circumference};
    return ggdp(2, points, GGDP_CIRCLE, nullptr);
}

Gint gellipse(const Gpoint *center, const Gpoint *axisXTip, const Gpoint *axisYTip)
{
    if (!center || !axisXTip || !axisYTip)
    {
        return ggdp(3, nullptr, GGDP_ELLIPSE, nullptr);
    }
    Gpoint points[]{*center, *axisXTip, *axisYTip};
    return ggdp(3, points, GGDP_ELLIPSE, nullptr);
}

namespace
{
const GWSState *findWiss()
{
    const GWSState *end = std::cend(g_wsState);
    const GWSState *found = std::find_if(std::cbegin(g_wsState), end,
        [](const GWSState &state) { return state.backend && isWiss(state); });
    return found == end ? nullptr : found;
}

GError checkTransferDestination(Gint wsId, const GWSState *destination, const GWSState *wiss)
{
    if (g_opState != GWSOP && g_opState != GWSAC)
    {
        return GERROR_NOT_STATE_WSOP_WSAC;
    }
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    if (!destination)
    {
        return GERROR_WS_NOT_OPEN;
    }
    if (!wiss)
    {
        return GERROR_WISS_NOT_OPEN;
    }
    switch (findWorkstationType(destination->type)->category)
    {
    case GMI: return GERROR_WS_IS_MI;
    case GINPUT: return GERROR_WS_IS_INPUT;
    default: return GERROR_NONE;
    }
}

GError checkWissSegment(const GWSState &wiss, Gint name)
{
    if (name < 1)
    {
        return GERROR_INVALID_SEGMENT_NAME;
    }
    const std::map<Gint, std::shared_ptr<Segment>>::const_iterator found = g_segments.find(name);
    return found != g_segments.end() && segmentOnWorkstation(*found->second, wiss.id)
        ? GERROR_NONE : GERROR_SEGMENT_NOT_EXIST_ON_WISS;
}

bool beginMetafileAssociation(GWSState &destination, const Gsegattr &attributes)
{
    using gks::MetafileItem;
    const Gfloat (&matrix)[2][3] = attributes.segtran;
    return recordMetafile(destination, MetafileItem::CreateSegment, attributes.seg)
        && recordMetafile(destination, MetafileItem::SegmentTransform, attributes.seg,
            matrix[0][0], matrix[0][1], matrix[0][2], matrix[1][0], matrix[1][1], matrix[1][2])
        && recordMetafile(destination, MetafileItem::Visibility, attributes.seg, attributes.vis)
        && recordMetafile(destination, MetafileItem::Highlight, attributes.seg, attributes.hilight)
        && recordMetafile(destination, MetafileItem::Priority, attributes.seg, attributes.pri)
        && recordMetafile(destination, MetafileItem::Detectability, attributes.seg, attributes.det);
}

std::vector<PictureEntry> copyWissEntries(const GWSState &wiss, const Segment &segment)
{
    std::vector<PictureEntry> entries;
    std::copy_if(wiss.primitives.begin(), wiss.primitives.end(), std::back_inserter(entries),
        [&](const PictureEntry &entry) { return entry.segment.get() == &segment; });
    return entries;
}
} // namespace

Gint gassocsegws(Gint wsId, Gint name)
{
    constexpr GFunction function = GFN_ASSOCIATE_SEGMENT_WITH_WORKSTATION;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    GWSState *destination = findWorkstation(wsId);
    const GWSState *wiss = findWiss();
    if (const GError error = checkTransferDestination(wsId, destination, wiss))
    {
        return reportError(error, function, g_errFile);
    }
    if (const GError error = checkWissSegment(*wiss, name))
    {
        return reportError(error, function, g_errFile);
    }

    Segment &segment = *g_segments.at(name);
    if (segmentOnWorkstation(segment, wsId))
    {
        return GERROR_NONE;
    }
    try
    {
        std::vector<PictureEntry> entries = copyWissEntries(*wiss, segment);
        destination->primitives.reserve(destination->primitives.size() + entries.size());
        segment.workstations.reserve(segment.workstations.size() + 1);
        if (!beginMetafileAssociation(*destination, segment.attributes))
        {
            return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
        }
        segment.workstations.push_back(wsId);
        for (PictureEntry &entry : entries)
        {
            retainPictureEntry(*destination, std::move(entry));
            drawSubmittedEntry(*destination);
        }
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_SEGMENT_STORAGE_OVERFLOW, function, g_errFile);
    }
    if (!recordMetafile(*destination, gks::MetafileItem::CloseSegment))
    {
        return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, function, g_errFile);
    }
    return presentWorkstationOutput(*destination, function);
}

static bool sameResidentPolyline(const GWSState &state, const PictureEntry &resident,
    const PictureEntry &copy)
{
    const RetainedPolyline *original = std::get_if<RetainedPolyline>(&resident.primitive);
    const RetainedPolyline *requested = std::get_if<RetainedPolyline>(&copy.primitive);
    if (!original || !requested || original->curve || requested->curve
        || original->widthInNdc || requested->widthInNdc)
    {
        return false;
    }

    const Glimit visible = state.transform.current.w;
    const Glimit sourceClip = original->clip.value_or(visible);
    const Glimit targetClip = requested->clip.value_or(visible);
    if (std::tie(sourceClip.xmin, sourceClip.xmax, sourceClip.ymin, sourceClip.ymax)
        != std::tie(targetClip.xmin, targetClip.xmax, targetClip.ymin, targetClip.ymax))
    {
        return false;
    }

    const PrimitiveTransform sourcePlacement = picturePlacement(resident);
    const PrimitiveTransform targetPlacement = picturePlacement(copy);
    for (int row = 0; row < 2; ++row)
    {
        if (!std::equal(std::begin(sourcePlacement.matrix[row]),
                std::end(sourcePlacement.matrix[row]), std::begin(targetPlacement.matrix[row])))
        {
            return false;
        }
    }
    if (!std::equal(original->points.begin(), original->points.end(),
            requested->points.begin(), requested->points.end(),
            [](const Gpoint &first, const Gpoint &second) {
                return first.x == second.x && first.y == second.y;
            }))
    {
        return false;
    }

    RetainedPrimitive realizedSource = RetainedPolyline{
        {}, original->lineType, original->colorIndex, original->widthScale, {}};
    RetainedPrimitive realizedTarget = RetainedPolyline{
        {}, requested->lineType, requested->colorIndex, requested->widthScale, {}};
    realizePictureEntry(realizedSource, resident, state);
    realizePictureEntry(realizedTarget, copy, state);
    const RetainedPolyline &sourceLine = std::get<RetainedPolyline>(realizedSource);
    const RetainedPolyline &targetLine = std::get<RetainedPolyline>(realizedTarget);
    return sourceLine.lineType == GLN_SOLID && targetLine.lineType == GLN_SOLID
        && sourceLine.colorIndex == targetLine.colorIndex
        && sourceLine.widthScale == 1 && targetLine.widthScale == 1;
}

static bool copyResidentPicture(GWSState &state, const Segment &source,
    const std::vector<PictureEntry> &entries)
{
    if (!gks::tekSupportsSegmentCopy(state.type) || !state.residentPictureCurrent
        || workstationNeedsRegeneration(state) || entries.empty()
        || source.attributes.vis != GVISIBLE || source.attributes.hilight != GNORMAL)
    {
        return false;
    }
    const std::optional<Gint> id = state.residentSegmentIds.find(source.attributes.seg);
    if (!id)
    {
        return false;
    }

    const Segment *target = entries.front().segment.get();
    if (target && (target->attributes.vis != GVISIBLE || target->attributes.hilight != GNORMAL))
    {
        return false;
    }
    std::size_t index = 0;
    std::size_t pointCount = 0;
    for (const PictureEntry &resident : state.primitives)
    {
        if (target && resident.segment && resident.segment->attributes.vis == GVISIBLE
            && resident.segment->attributes.pri > target->attributes.pri)
        {
            return false;
        }
        if (resident.segment.get() == &source)
        {
            if (index == entries.size() || !sameResidentPolyline(state, resident, entries[index++]))
            {
                return false;
            }
            pointCount += std::get<RetainedPolyline>(resident.primitive).points.size();
        }
    }
    // Small transfers cost less as ordinary vectors than as a display-list copy.
    return index == entries.size() && pointCount >= 8
        && state.backend->editResidentSegment({gks::ResidentSegmentEditKind::Copy, *id,
            source.attributes.vis, source.attributes.det, {}});
}

Gint gcopysegws(Gint wsId, Gint name)
{
    constexpr GFunction function = GFN_COPY_SEGMENT_TO_WORKSTATION;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    GWSState *destination = findWorkstation(wsId);
    const GWSState *wiss = findWiss();
    if (const GError error = checkTransferDestination(wsId, destination, wiss))
    {
        return reportError(error, function, g_errFile);
    }
    if (isWiss(*destination))
    {
        return reportError(GERROR_WS_IS_WISS, function, g_errFile);
    }
    if (const GError error = checkWissSegment(*wiss, name))
    {
        return reportError(error, function, g_errFile);
    }

    const Segment &source = *g_segments.at(name);
    std::vector<PictureEntry> entries;
    try
    {
        entries = copyWissEntries(*wiss, source);
        for (PictureEntry &entry : entries)
        {
            entry.segment.reset();
            entry.placement = composeTransform(source.attributes.segtran, entry.placement);
            realizePictureEntry(entry.primitive, entry, *destination);
            entry.binding.reset();
        }
        destination->primitives.reserve(destination->primitives.size() + entries.size());
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
    const bool copied = copyResidentPicture(*destination, source, entries);
    for (PictureEntry &entry : entries)
    {
        retainPictureEntry(*destination, std::move(entry));
        if (!copied)
        {
            drawSubmittedEntry(*destination);
        }
    }
    return presentWorkstationOutput(*destination, function);
}

Gint ginsertseg(Gint name, const Gfloat matrix[2][3])
{
    constexpr GFunction function = GFN_INSERT_SEGMENT;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        return reportError(GERROR_NOT_STATE_WSAC_SGOP, function, g_errFile);
    }
    const GWSState *wiss = findWiss();
    if (!wiss)
    {
        return reportError(GERROR_WISS_NOT_OPEN, function, g_errFile);
    }
    if (g_openSegment && g_openSegment->attributes.seg == name)
    {
        return reportError(GERROR_SEGMENT_IS_OPEN, function, g_errFile);
    }
    if (const GError error = checkWissSegment(*wiss, name))
    {
        return reportError(error, function, g_errFile);
    }
    if (!matrix)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }

    if (!isFiniteTransform(matrix))
    {
        return reportError(GERROR_MATH_ERROR, function, g_errFile);
    }

    const Segment &source = *g_segments.at(name);
    const Glimit clip = g_gksState.clipping == GCLIP ? currentNormalization().v
        : identityNormalization.v;
    std::array<std::vector<PictureEntry>, MAX_WORKSTATIONS> staged;
    try
    {
        std::vector<PictureEntry> entries = copyWissEntries(*wiss, source);
        for (PictureEntry &entry : entries)
        {
            entry.placement = composeTransform(source.attributes.segtran, entry.placement);
            entry.placement = composeTransform(matrix, entry.placement);
            entry.segment = g_openSegment;
            const PrimitiveTransform effective = picturePlacement(entry);
            if (!isFiniteTransform(effective.matrix))
            {
                return reportError(GERROR_MATH_ERROR, function, g_errFile);
            }
            std::visit([&](auto &value) { value.clip = clip; }, entry.primitive);
        }
        for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
        {
            GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
            if (isWiss(state) && !g_openSegment)
            {
                continue;
            }
            staged[i] = entries;
            if (!g_openSegment)
            {
                for (PictureEntry &entry : staged[i])
                {
                    realizePictureEntry(entry.primitive, entry, state);
                    entry.binding.reset();
                }
            }
            state.primitives.reserve(state.primitives.size() + staged[i].size());
        }
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        const bool copied = copyResidentPicture(state, source, staged[i]);
        for (PictureEntry &entry : staged[i])
        {
            retainPictureEntry(state, std::move(entry));
            if (!copied)
            {
                drawSubmittedEntry(state);
            }
        }
    }
    return presentImmediateOutput(function);
}

static Gpoint deviceToNdc(Gint wsId, const Gpoint &position)
{
    const Gtran &mapping = findWorkstation(wsId)->transform.current;
    const Gfloat scale = gks::workstationScale(mapping);
    return {mapping.w.xmin + (position.x - mapping.v.xmin) / scale,
        mapping.w.ymin + (position.y - mapping.v.ymin) / scale};
}

static Gint selectInputTransform(const Gpoint *first, const Gpoint *last)
{
    for (Gint number : g_gksState.inputPriority)
    {
        const Glimit &viewport = normalizationTransform(number).v;
        if (std::all_of(first, last, [&](const Gpoint &point) {
                return point.x >= viewport.xmin && point.x <= viewport.xmax
                    && point.y >= viewport.ymin && point.y <= viewport.ymax;
            }))
        {
            return number;
        }
    }
    return 0;
}

Gloc gks::mapInputPosition(Gint wsId, const Gpoint &position)
{
    const Gpoint ndc = deviceToNdc(wsId, position);
    const Gint transform = selectInputTransform(&ndc, &ndc + 1);
    return {transform, denormalizePoint(ndc, normalizationTransform(transform))};
}

static Gpoint locatorDevicePosition(const GWSState &state, const Gloc &locator)
{
    const Gtran &workstation = state.transform.current;
    const Gpoint ndc = normalizePoint(locator.position, normalizationTransform(locator.transform));
    return gks::mapWorkstationPoint(ndc, workstation, gks::workstationScale(workstation));
}

static Gpoint echoLabelAnchor(const Glimit &area)
{
    return {area.xmin + 4, std::max(area.ymin, area.ymax - 16)};
}

static std::string deviceCoordinates(const Gpoint &point)
{
    std::ostringstream label = gks::metafilePayload();
    label << point.x << ", " << point.y;
    return label.str();
}

static void echoLocatorRectangle(const GWSState &state, const InputDevice<Gdefloc, Gloc> &locator,
    Gpoint anchor, Gpoint moving, gks::InputEcho &echo)
{
    const Gpoint upperLeft{std::min(anchor.x, moving.x), std::max(anchor.y, moving.y)};
    const Gpoint lowerRight{std::max(anchor.x, moving.x), std::min(anchor.y, moving.y)};
    const bool filled = locator.setup.rectangleEcho == GLOC_ECHO_FILL;
    const Gflbundl fill = locator.echoFill;
    if (filled && (fill.interior == GSOLID || fill.interior == GPATTERN))
    {
        std::shared_ptr<const gks::IndexedPattern> pattern;
        if (fill.interior == GPATTERN && fill.style >= 1 && fill.style <= maxPatternIndex)
        {
            pattern = state.patterns[fill.style];
        }
        echo.rectangles.push_back({{upperLeft, lowerRight}, fill, std::move(pattern)});
        return;
    }

    const std::vector<Gpoint> corners{anchor, {moving.x, anchor.y}, moving, {anchor.x, moving.y}, anchor};
    if (filled && fill.interior == GHATCH)
    {
        gks::forEachGliHatchSpan(corners, echo.area, &echo.area, fill.style,
            [&](const std::vector<Gpoint> &line) { echo.paths.push_back({line, {GLN_SOLID, 1, fill.color}}); });
    }
    else
    {
        const Glnbundl line = filled ? Glnbundl{GLN_SOLID, 1, fill.color} : locator.echoLine;
        echo.paths.push_back({corners, line});
    }
}

static void echoLocator(GWSState &state, const gks::InputEvent &event, Gesw echo)
{
    const std::optional<InputDevice<Gdefloc, Gloc>> &device = state.input.locator;
    if (echo != GECHO || !device || device->setup.promptEchoType == 1)
    {
        return;
    }
    gks::RequestInput &input = *state.backend->requestInput();
    if (event.kind == gks::InputEventKind::Break)
    {
        input.setEcho(GFN_REQUEST_LOCATOR, std::nullopt);
    }
    else if (event.kind == gks::InputEventKind::Position && validInputPoint(event.position))
    {

        const Gpoint position = event.position;
        gks::InputEcho frame{device->setup.echoArea};
        switch (device->setup.promptEchoType)
        {
        case 2:
            frame.paths = {{{{frame.area.xmin, position.y}, {frame.area.xmax, position.y}},
                                {GLN_SOLID, 1, 1}},
                {{{position.x, frame.area.ymin}, {position.x, frame.area.ymax}}, {GLN_SOLID, 1, 1}}};
            break;
        case 3:
            frame.paths = {{{{position.x - 5, position.y}, {position.x + 5, position.y}},
                                {GLN_SOLID, 1, 1}},
                {{{position.x, position.y - 5}, {position.x, position.y + 5}}, {GLN_SOLID, 1, 1}}};
            break;
        case 4:
        case 5:
        {
            const Gpoint anchor = locatorDevicePosition(state, device->initial);
            if (!validInputPoint(anchor))
            {
                return;
            }
            if (device->setup.promptEchoType == 4)
            {
                frame.paths.push_back({{anchor, position}, device->echoLine});
            }
            else
            {
                echoLocatorRectangle(state, *device, anchor, position, frame);
            }
            break;
        }
        case 6:
            frame.labels.push_back({echoLabelAnchor(frame.area), deviceCoordinates(position)});
            break;
        default: return;
        }
        input.setEcho(GFN_REQUEST_LOCATOR, std::move(frame));
    }
}

static bool canPickResidentPicture(const GWSState &state)
{
    return state.residentPictureCurrent && !state.residentPickIds.empty()
        && !workstationNeedsRegeneration(state);
}

static Gint nativeStrokeDistance(const Gdefstroke &setup, Gint wsId, Gint transform)
{
    if (setup.timeInterval != 0 || setup.interval.x <= 0 || setup.interval.y <= 0)
    {
        return 0;
    }
    const Gtran &normalization = normalizationTransform(transform);
    const Gpoint origin = normalizePoint({}, normalization);
    const Gpoint step = normalizePoint(setup.interval, normalization);
    const Gfloat scale = gks::workstationScale(findWorkstation(wsId)->transform.current);
    const Gfloat x = std::abs(step.x - origin.x) * scale;
    const Gfloat y = std::abs(step.y - origin.y) * scale;
    // Hardware has one integral distance threshold for both axes.
    return x >= 1 && x <= 4095 && x == y && x == std::floor(x)
        ? static_cast<Gint>(x) : 0;
}

template<typename Setup, typename Reset, typename Accept>
static Gint runDeviceRequest(Gint wsId, const Setup &setup, GFunction function,
    Gistat &status, const Reset &reset, const Accept &accept, std::string_view initialText = {},
    std::optional<Gloc> initialPosition = std::nullopt, Gint strokeTransform = 0,
    Gint device = 1, bool clearDefaultEcho = false)
{
    if (setup.mode != GREQUEST)
    {
        return reportError(GERROR_INPUT_DEVICE_NOT_REQUEST_MODE, function, g_errFile);
    }
    gks::RequestInput *input = findWorkstation(wsId)->backend->requestInput();
    if (!input)
    {
        return reportError(GERROR_WS_NOT_INPUT_OUTIN, function, g_errFile);
    }
    const gks::InputInteraction interaction(wsId, function);
    if (interaction.status() != GERROR_NONE)
    {
        return interaction.status();
    }
    gks::InputPrompt prompt{setup.echo, setup.echoArea, initialText, function};
    prompt.promptEchoType = setup.promptEchoType;
    prompt.device = device;
    if constexpr (std::is_same_v<Setup, Gdefstroke>)
    {
        prompt.pointLimit = setup.maxPoints;
        prompt.nativeStrokeDistance = nativeStrokeDistance(setup, wsId, strokeTransform);
    }
    if constexpr (std::is_same_v<Setup, Gdefpick>)
    {
        prompt.residentPick = canPickResidentPicture(*findWorkstation(wsId));
    }
    if (initialPosition)
    {
        const GWSState &state = *findWorkstation(wsId);
        prompt.initialPosition = locatorDevicePosition(state, *initialPosition);
        if constexpr (std::is_same_v<Setup, Gdefloc>)
        {
            if (state.input.locator && (setup.promptEchoType == 4
                    || (setup.promptEchoType == 5 && setup.rectangleEcho == GLOC_ECHO_LINE)))
            {
                prompt.locatorEchoLine = state.input.locator->echoLine;
            }
        }
    }
    const gks::RequestResult result = gks::runInputRequest(*input, prompt, reset, accept);
    if (function != GFN_REQUEST_PICK && (setup.promptEchoType != 1 || clearDefaultEcho)
        && setup.echo == GECHO)
    {
        input->setDeviceEcho(function, device, std::nullopt);
    }
    if (result == gks::RequestResult::Failed)
    {
        return reportError(GERROR_IO_ERROR_WHILE_READING_WS, function, g_errFile);
    }
    status = result == gks::RequestResult::Completed ? GOK : GNONE;
    return GERROR_NONE;
}

static void updateLocatorMeasure(Gloc &measure, Gint wsId, const gks::InputEvent &event)
{
    if (event.kind == gks::InputEventKind::Position && validInputPoint(event.position))
    {
        measure = gks::mapInputPosition(wsId, event.position);
    }
}

static void applyContinuousEvent(GWSState &state, const gks::InputEvent &event);

static Gint pollContinuousInput(GWSState &state, GFunction function, Gint device = 1)
{
    gks::RequestInput *input = state.backend->requestInput();
    if (!input)
    {
        return reportError(GERROR_WS_NOT_INPUT_OUTIN, function, g_errFile);
    }
    const gks::InputInteraction interaction(state.id, function);
    if (interaction.status())
    {
        return interaction.status();
    }
    const InputControl &pickMode = state.input.controls[inputClassIndex(&Gnumdev::pick)];
    if (pickMode.mode != GREQUEST)
    {
        const Glimit &area = state.input.pick ? state.input.pick->setup.echoArea : state.deviceViewport;
        gks::InputPrompt prompt{pickMode.echo, area, {}, GFN_REQUEST_PICK, true, pickMode.mode};
        prompt.residentPick = canPickResidentPicture(state);
        input->setContinuousPrompt(prompt);
    }
    input->selectPollDevice(function >= GFN_SAMPLE_LOCATOR && function <= GFN_SAMPLE_STRING
        ? std::optional<GFunction>{gks::inputRequests[function - GFN_SAMPLE_LOCATOR]} : std::nullopt, device);
    constexpr int pollBudget = 64;
    for (int i = 0; i < pollBudget; ++i)
    {
        const gks::InputEvent event = input->poll();
        switch (event.kind)
        {
        case gks::InputEventKind::Idle:
            return GERROR_NONE;
        case gks::InputEventKind::Closed:
        case gks::InputEventKind::Failed:
            input->stopContinuousInput();
            state.input.controls = {};
            for (ValuatorDevice &device : state.input.valuators)
            {
                device.control = {};
                device.current.reset();
            }
            return reportError(GERROR_IO_ERROR_WHILE_READING_WS, function, g_errFile);
        default:
            try
            {
                applyContinuousEvent(state, event);
            }
            catch (const std::bad_alloc &)
            {
                return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
            }
            break;
        }
    }
    return GERROR_NONE;
}

static Giclass reportInputClass(GFunction function)
{
    switch (function)
    {
    case GFN_REQUEST_LOCATOR: return GLOCATOR;
    case GFN_REQUEST_STROKE: return GISTROKE;
    case GFN_REQUEST_VALUATOR: return GVALUATOR;
    case GFN_REQUEST_CHOICE: return GCHOICE;
    case GFN_REQUEST_PICK: return GPICK;
    case GFN_REQUEST_STRING: return GISTRING;
    default: return GNCLASS;
    }
}

static bool hasContinuousInput(const GWSState &state)
{
    return std::any_of(state.input.controls.begin(), state.input.controls.end(),
        [](const InputControl &control) { return control.mode != GREQUEST; })
        || std::any_of(state.input.valuators.begin(), state.input.valuators.end(),
            [](const ValuatorDevice &device) { return device.control.mode != GREQUEST; });
}

static Gint pollOpenWorkstations(GFunction function)
{
    for (Gint index = 0; index < g_gksState.numOpenWs; ++index)
    {
        GWSState &state = *findWorkstation(g_gksState.openWs[index]);
        if (hasContinuousInput(state))
        {
            if (const Gint error = pollContinuousInput(state, function))
            {
                return error;
            }
        }
        else if (gks::RequestInput *input = state.backend->requestInput())
        {
            // Service window events even when no logical device is enabled.
            input->poll();
        }
    }
    return GERROR_NONE;
}

Gint gawaitevent(Gfloat timeout, Gevent *event)
{
    constexpr GFunction function = GFN_AWAIT_EVENT;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (!std::isfinite(timeout) || timeout < 0)
    {
        return reportError(GERROR_INVALID_TIMEOUT, function, g_errFile);
    }
    if (!event)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }

    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const Clock::time_point start = Clock::now();
    gks::InputQueue &queue = g_gksState.inputQueue;
    queue.resumeIfEmpty();
    std::optional<gks::InputReport> report = queue.pop();
    while (!report)
    {
        if (const Gint error = pollOpenWorkstations(function))
        {
            return error;
        }
        report = queue.pop();
        const Seconds remaining = Seconds(timeout) - (Clock::now() - start);
        if (report || remaining <= Seconds::zero())
        {
            break;
        }
        std::this_thread::sleep_for(std::min(remaining, Seconds(0.001)));
    }

    if (report)
    {
        *event = {report->wsId, report->device, reportInputClass(report->function)};
    }
    else
    {
        *event = {0, 0, GNCLASS};
    }
    g_gksState.currentEvent = std::move(report);
    return queue.takeOverflowError() ? reportError(GERROR_INPUT_QUEUE_OVERFLOW,
        function, g_errFile) : GERROR_NONE;
}

Gint gflushevents(Gint wsId, Giclass inputClass, Gint device)
{
    constexpr GFunction function = GFN_FLUSH_DEVICE_EVENTS;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (inputClass < GLOCATOR || inputClass > GISTRING)
    {
        return reportError(GERROR_INVALID_ENUM, function, g_errFile);
    }
    const GWSState *state = findWorkstation(wsId);
    if (const GError error = checkInputDevice(state, wsId, device,
            inputCounts[inputClass - GLOCATOR]))
    {
        return reportError(error, function, g_errFile);
    }
    const Gint pollError = pollOpenWorkstations(function);
    g_gksState.inputQueue.erase([&](const gks::InputReport &report) {
        return report.wsId == wsId && report.device == device
            && reportInputClass(report.function) == inputClass;
    });
    if (g_gksState.inputQueue.takeOverflowError())
    {
        return reportError(GERROR_INPUT_QUEUE_OVERFLOW, function, g_errFile);
    }
    return pollError;
}

Gint ginqinputoverflow(Gevent *source)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (!source)
    {
        return GERROR_C_NULLPTR;
    }
    const std::optional<gks::InputSource> &overflow = g_gksState.inputQueue.overflowSource();
    if (!overflow)
    {
        return GERROR_INPUT_QUEUE_NO_OVERFLOW;
    }
    if (g_gksState.inputQueue.overflowSourceClosed() || !wsIsOpen(overflow->wsId))
    {
        return GERROR_INPUT_QUEUE_OVERFLOW_CLOSED_WS;
    }
    *source = {overflow->wsId, overflow->device, reportInputClass(overflow->function)};
    return GERROR_NONE;
}

Gint ginqmoreevents(Gsimultev *events)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (!events)
    {
        return GERROR_C_NULLPTR;
    }
    const std::optional<gks::InputReport> &current = g_gksState.currentEvent;
    const gks::InputReport *next = g_gksState.inputQueue.front();
    *events = current && next && current->group == next->group ? GMORE : GNOMORE;
    return GERROR_NONE;
}

template<typename Value>
static Gint getCurrentEvent(const Value *&measure, bool hasOutput, GFunction function)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    const std::optional<gks::InputReport> &report = g_gksState.currentEvent;
    measure = report ? std::get_if<Value>(&report->measure) : nullptr;
    if (!measure)
    {
        return reportError(GERROR_NO_INPUT_CLASS_IN_REPORT, function, g_errFile);
    }
    return hasOutput ? GERROR_NONE : reportError(GERROR_C_NULLPTR, function, g_errFile);
}

template<typename Value>
static Gint copyCurrentEvent(Value *value, GFunction function)
{
    const Value *measure = nullptr;
    if (const Gint error = getCurrentEvent(measure, value != nullptr, function))
    {
        return error;
    }
    *value = *measure;
    return GERROR_NONE;
}

Gint ggetloc(Gloc *value)
{
    return copyCurrentEvent(value, GFN_GET_LOCATOR);
}

Gint ggetval(Gfloat *value)
{
    return copyCurrentEvent(value, GFN_GET_VALUATOR);
}

Gint ggetchoice(Gchoice *value)
{
    return copyCurrentEvent(value, GFN_GET_CHOICE);
}

Gint ggetpick(Gqpick *value)
{
    return copyCurrentEvent(value, GFN_GET_PICK);
}

Gint ggetstroke(Gpoint *points, size_t capacity, Gqstroke *value)
{
    constexpr GFunction function = GFN_GET_STROKE;
    const gks::StrokeReport *report = nullptr;
    if (const Gint error = getCurrentEvent(report, value && (!capacity || points), function))
    {
        return error;
    }
    if (report->points.size() > capacity)
    {
        return reportError(GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER, function, g_errFile);
    }
    if (!report->points.empty())
    {
        std::copy(report->points.begin(), report->points.end(), points);
    }
    *value = {GOK, report->transform, report->points.size()};
    return GERROR_NONE;
}

static Gint sampleDevice(Gint wsId, Gint device, Gint Gnumdev::*count,
    GFunction function, bool hasOutput)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    GWSState *state = findWorkstation(wsId);
    if (const GError error = checkInputDevice(state, wsId, device, count))
    {
        return reportError(error, function, g_errFile);
    }
    if (inputControl(state->input, count, device).mode != GSAMPLE)
    {
        return reportError(GERROR_INPUT_DEVICE_NOT_SAMPLE_MODE, function, g_errFile);
    }
    if (!hasOutput)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    return pollContinuousInput(*state, function, device);
}

Gint gsampleloc(Gint wsId, Gint device, Gloc *value)
{
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::locator,
            GFN_SAMPLE_LOCATOR, value != nullptr))
    {
        return error;
    }
    const LogicalInput &input = findWorkstation(wsId)->input;
    *value = input.currentLocatorPosition
        ? gks::mapInputPosition(wsId, *input.currentLocatorPosition)
        : (input.locator ? input.locator->initial : Gloc{0, {0.5f, 0.5f}});
    return GERROR_NONE;
}

Gint greqloc(Gint wsId, Gint device, Gqloc *value)
{
    constexpr GFunction function = GFN_REQUEST_LOCATOR;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Gloc initial{};
    Gdefloc setup{};
    if (const Gint error = ginqlocst(wsId, device, &initial, &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!value)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }

    Gloc measure{};
    Gistat status = GNONE;
    const Gint error = runDeviceRequest(wsId, setup, function, status,
        [&] { measure = initial; }, [&](const gks::InputEvent &event) {
            updateLocatorMeasure(measure, wsId, event);
            echoLocator(*findWorkstation(wsId), event, setup.echo);
            return event.kind == gks::InputEventKind::Trigger;
        }, {}, initial);
    if (error == GERROR_NONE)
    {
        value->status = status;
        if (status == GOK)
        {
            value->loc = measure;
        }
    }
    return error;
}

static bool updateStrokeMeasure(InitialStroke &measure, const Gdefstroke &setup, Gint wsId,
    const gks::InputEvent &event)
{
    if (event.kind != gks::InputEventKind::Position || !validInputPoint(event.position)
        || measure.editingIndex >= static_cast<std::size_t>(setup.maxPoints))
    {
        return false;
    }

    const Gpoint ndc = deviceToNdc(wsId, event.position);
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    if (measure.previousPointTime)
    {
        const Gtran &normalization = normalizationTransform(measure.transform);
        const Gpoint previous = denormalizePoint(measure.points[measure.editingIndex - 1], normalization);
        const Gpoint current = denormalizePoint(ndc, normalization);
        const std::chrono::duration<double> elapsed = now - *measure.previousPointTime;
        const bool withinSpacing = setup.interval.x > 0 && setup.interval.y > 0
            ? std::abs(current.x - previous.x) < setup.interval.x
                && std::abs(current.y - previous.y) < setup.interval.y
            : (setup.interval.x > 0 && std::abs(current.x - previous.x) < setup.interval.x)
                || (setup.interval.y > 0 && std::abs(current.y - previous.y) < setup.interval.y);
        if (withinSpacing || elapsed.count() < setup.timeInterval)
        {
            return false;
        }
    }
    if (measure.editingIndex == measure.points.size())
    {
        measure.points.push_back(ndc);
    }
    else
    {
        measure.points[measure.editingIndex] = ndc;
    }
    ++measure.editingIndex;
    measure.previousPointTime = now;
    return true;
}

static void echoStroke(GWSState &state, const Gdefstroke &setup, const InitialStroke &measure)
{
    if (setup.echo != GECHO || setup.promptEchoType == 1 || measure.points.empty())
    {
        return;
    }
    const Gtran &mapping = state.transform.current;
    const Gfloat scale = gks::workstationScale(mapping);
    std::vector<Gpoint> points;
    points.reserve(measure.points.size());
    for (const Gpoint &point : measure.points)
    {
        points.push_back(gks::mapWorkstationPoint(point, mapping, scale));
    }
    gks::InputEcho frame{setup.echoArea};
    if (setup.promptEchoType == 2)
    {
        frame.labels.push_back({echoLabelAnchor(frame.area), deviceCoordinates(points.back())});
    }
    else if (setup.promptEchoType == 3)
    {
        const Gmkbundl &marker = state.input.stroke->echoMarker;
        const Gfloat radius = std::clamp(marker.size * gks::nominalMarkerRadius, 1.0f, gks::maxMarkerRadius);
        for (const Gpoint &center : points)
        {
            if (marker.type == GMK_DOT)
            {
                frame.paths.push_back({{center, {center.x + 1, center.y}}, {GLN_SOLID, 1, marker.color}});
            }
            else
            {
                gks::forEachMarkerStroke(center, marker.type, radius, [&](const std::vector<Gpoint> &path) {
                    frame.paths.push_back({path, {GLN_SOLID, 1, marker.color}});
                });
            }
        }
    }
    else if (points.size() > 1)
    {
        frame.paths.push_back({std::move(points), state.input.stroke->echoLine});
    }
    state.backend->requestInput()->setEcho(GFN_REQUEST_STROKE, std::move(frame));
}

static Gint snapshotStroke(const std::vector<Gpoint> &measure, Gint initialTransform,
    Gpoint *points)
{
    const Gint transform = measure.empty() ? initialTransform
        : selectInputTransform(measure.data(), measure.data() + measure.size());
    const Gtran &normalization = normalizationTransform(transform);
    for (size_t i = 0; i < measure.size(); ++i)
    {
        points[i] = denormalizePoint(measure[i], normalization);
    }
    return transform;
}

static InitialStroke &currentStrokeMeasure(LogicalInput &input)
{
    if (!input.currentStroke)
    {
        input.currentStroke = input.stroke ? input.stroke->initial : InitialStroke{0, {}};
        InitialStroke &measure = *input.currentStroke;
        const Gint editing = input.stroke ? input.stroke->setup.editingPosition : 0;
        measure.editingIndex = editing ? static_cast<std::size_t>(editing - 1) : measure.points.size();
        const Gtran &normalization = normalizationTransform(measure.transform);
        for (Gpoint &point : measure.points)
        {
            point = normalizePoint(point, normalization);
        }
    }
    return *input.currentStroke;
}

Gint gsamplestroke(Gint wsId, Gint device, Gpoint *points, size_t capacity, Gqstroke *value)
{
    constexpr GFunction function = GFN_SAMPLE_STROKE;
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::stroke, function,
            value && (!capacity || points)))
    {
        return error;
    }
    const InitialStroke &measure = currentStrokeMeasure(findWorkstation(wsId)->input);
    if (measure.points.size() > capacity)
    {
        return reportError(GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER, function, g_errFile);
    }
    *value = {GOK, snapshotStroke(measure.points, measure.transform, points), measure.points.size()};
    return GERROR_NONE;
}

Gint greqstroke(Gint wsId, Gint device, Gpoint *points, size_t capacity, Gqstroke *value)
{
    constexpr GFunction function = GFN_REQUEST_STROKE;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    std::array<Gpoint, 64> initial{};
    Gint initialTransform = 0;
    size_t count = 0;
    Gdefstroke setup{};
    if (const Gint error = ginqstrokest(wsId, device, &initialTransform, initial.data(),
            initial.size(), &count, &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!value || (capacity && !points))
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }


    GWSState &state = *findWorkstation(wsId);
    InitialStroke measure{initialTransform, {}};
    Gistat status = GNONE;
    const Gint error = runDeviceRequest(wsId, setup, function, status, [&] {
        measure.points = normalizePoints(static_cast<Gint>(count), initial.data(),
            normalizationTransform(initialTransform));
        measure.editingIndex = setup.editingPosition
            ? static_cast<std::size_t>(setup.editingPosition - 1) : measure.points.size();
        echoStroke(state, setup, measure);
    }, [&](const gks::InputEvent &event) {
        if (updateStrokeMeasure(measure, setup, wsId, event))
        {
            echoStroke(state, setup, measure);
        }
        return event.kind == gks::InputEventKind::Trigger;
    }, {}, count ? std::optional<Gloc>{{initialTransform, initial[count - 1]}} : std::nullopt,
        initialTransform);
    if (error != GERROR_NONE)
    {
        return error;
    }
    if (status == GNONE)
    {
        value->status = status;
        return GERROR_NONE;
    }
    if (measure.points.size() > capacity)
    {
        return reportError(GERROR_INITIAL_STROKE_POINTS_EXCEED_BUFFER, function, g_errFile);
    }
    *value = {GOK, snapshotStroke(measure.points, initialTransform, points), measure.points.size()};
    return GERROR_NONE;
}

static void echoValuator(const Gdefval &setup, Gfloat measure, gks::RequestInput &input, Gint device)
{
    if (setup.echo != GECHO || setup.promptEchoType == 1)
    {
        return;
    }
    gks::InputEcho frame{setup.echoArea};
    const Glimit &area = frame.area;
    if (setup.promptEchoType == 2)
    {
        const double extent = static_cast<double>(setup.high) - setup.low;
        const double fraction = extent > 0 ? (static_cast<double>(measure) - setup.low) / extent : 0;
        const Gfloat x = static_cast<Gfloat>(area.xmin + fraction
            * (static_cast<double>(area.xmax) - area.xmin));
        const Gfloat y = area.ymin + (area.ymax - area.ymin) * 0.5f;
        const Gfloat tick = (area.ymax - area.ymin) * 0.25f;
        frame.paths = {{{{area.xmin, y}, {area.xmax, y}}, {GLN_SOLID, 1, 1}},
            {{{x, y - tick}, {x, y + tick}}, {GLN_SOLID, 1, 1}}};
    }
    else
    {
        std::ostringstream value = gks::metafilePayload();
        value << measure;
        frame.labels.push_back({echoLabelAnchor(area), value.str()});
    }
    input.setDeviceEcho(GFN_REQUEST_VALUATOR, device, std::move(frame));
}

static bool updateValuatorMeasure(ValuatorMeasure &current, const Gdefval &setup,
    gks::RequestInput &input, const gks::InputEvent &event, Gimode mode, Gint device)
{
    Gfloat &measure = current.value;
    std::string &digits = current.digits;
    const Gfloat previous = measure;
    if (event.kind == gks::InputEventKind::Key)
    {
        if (event.key == '\b' && !digits.empty())
        {
            digits.pop_back();
        }
        else if (digits.size() < 32 && (event.key == '-' || event.key == '.' ||
                (event.key >= '0' && event.key <= '9')))
        {
            digits.push_back(event.key);
        }
        if (setup.echo == GECHO && setup.promptEchoType == 1)
        {
            input.echoText(digits, digits.size());
        }
    }
    if (!digits.empty() && (event.kind == gks::InputEventKind::Trigger
            || (mode == GSAMPLE && event.kind == gks::InputEventKind::Key)))
    {
        Gfloat entered = 0;
        const char *end = digits.data() + digits.size();
        const std::from_chars_result parsed = std::from_chars(
            digits.data(), end, entered, std::chars_format::fixed);
        if (parsed.ec != std::errc{} || parsed.ptr != end ||
            entered < setup.low || entered > setup.high)
        {
            return false;
        }
        measure = entered;
        current.preciseDialValue.reset();
    }
    if (event.kind == gks::InputEventKind::Position && validInputPoint(event.position))
    {
        const Gfloat width = setup.echoArea.xmax - setup.echoArea.xmin;
        const Gfloat fraction = std::clamp(event.pressure.value_or(
            (event.position.x - setup.echoArea.xmin) / width), 0.0f, 1.0f);
        measure = static_cast<Gfloat>((1.0 - fraction) * setup.low + fraction * setup.high);
        current.preciseDialValue.reset();
    }
    if (event.kind == gks::InputEventKind::Valuator && std::isfinite(event.fraction))
    {
        const Gfloat fraction = std::clamp(event.fraction, 0.0f, 1.0f);
        measure = (1.0f - fraction) * setup.low + fraction * setup.high;
        current.preciseDialValue.reset();
    }

    if (event.kind == gks::InputEventKind::Break && setup.promptEchoType != 1)
    {
        input.setDeviceEcho(GFN_REQUEST_VALUATOR, device, std::nullopt);
    }
    else if (measure != previous)
    {
        echoValuator(setup, measure, input, device);
    }
    return event.kind == gks::InputEventKind::Trigger;
}

static bool applyDialMotion(ValuatorMeasure &measure, const Gdefval &setup,
    const gks::DialMotion &motion)
{
    const bool relative = motion.kind == gks::DialMotionKind::RelativeCounts;
    if (!std::isfinite(motion.value) || (relative && motion.value == 0))
    {
        return false;
    }
    measure.digits.clear();
    const double low = setup.low;
    const double high = setup.high;
    const double previous = measure.preciseDialValue.value_or(measure.value);
    const double position = relative
        ? previous + motion.value * ((high - low) / gks::dialCountsPerRange)
        : low + std::clamp(motion.value, 0.0, 1.0) * (high - low);
    measure.preciseDialValue = std::clamp(position, low, high);
    const Gfloat value = static_cast<Gfloat>(*measure.preciseDialValue);
    const bool changed = value != measure.value;
    measure.value = value;
    return changed;
}

static void echoDialValuator(Gdefval setup, Gfloat measure, gks::RequestInput &input, Gint device)
{
    if (setup.promptEchoType == 1)
    {
        setup.promptEchoType = 3;
    }
    echoValuator(setup, measure, input, device);
}

Gint gsampleval(Gint wsId, Gint device, Gfloat *value)
{
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::valuator,
            GFN_SAMPLE_VALUATOR, value != nullptr))
    {
        return error;
    }
    const std::optional<ValuatorMeasure> &current = findWorkstation(wsId)->input.valuators[device - 1].current;
    if (current)
    {
        *value = current->value;
        return GERROR_NONE;
    }
    Gdefval setup{};
    const Gint error = ginqvalst(wsId, device, &setup);
    if (!error)
    {
        *value = setup.value;
    }
    return error;
}

Gint greqval(Gint wsId, Gint device, Gqval *value)
{
    constexpr GFunction function = GFN_REQUEST_VALUATOR;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Gdefval setup{};
    if (const Gint error = ginqvalst(wsId, device, &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!value)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    ValuatorMeasure measure{setup.value, {}};
    GWSState &state = *findWorkstation(wsId);
    gks::RequestInput *input = state.backend->requestInput();
    const bool dialRequest = state.input.valuators.size() > 1;
    Gistat status = GNONE;
    const Gint error = runDeviceRequest(wsId, setup, function, status,
        [&] {
            measure = ValuatorMeasure{setup.value, {}};
            if (dialRequest)
            {
                echoDialValuator(setup, measure.value, *input, device);
            }
            else
            {
                echoValuator(setup, measure.value, *input, device);
            }
        }, [&](const gks::InputEvent &event) {
            if (event.kind == gks::InputEventKind::DialMotion)
            {
                applyContinuousEvent(state, event);
                for (const gks::DialMotion &motion : event.dials)
                {
                    if (motion.device == device && applyDialMotion(measure, setup, motion))
                    {
                        echoDialValuator(setup, measure.value, *input, device);
                    }
                }
                return false;
            }
            if ((dialRequest && event.kind == gks::InputEventKind::Position)
                || (event.target && event.target != function)
                || (event.kind == gks::InputEventKind::Valuator && event.valuatorDevice != device))
            {
                applyContinuousEvent(state, event);
                return false;
            }
            return updateValuatorMeasure(measure, setup, *input, event, GREQUEST, device);
        }, {}, std::nullopt, 0, device, dialRequest);
    if (error == GERROR_NONE)
    {
        value->status = status;
        if (status == GOK)
        {
            value->value = measure.value;
        }
    }
    return error;
}

static Gint segmentMenuChoice(const GWSState &state, const Glimit &area,
    const ChoicePrompts &prompts, const Gpoint &position);
static void echoSegmentMenu(const GWSState &state, const ChoicePrompts &prompts,
    Gint selected, gks::InputEcho &frame);

static void echoChoice(const GWSState &state, const Gdefchoice &setup, const ChoiceMeasure &measure,
    const ChoicePrompts *prompts, gks::RequestInput &input)
{
    if (setup.echo != GECHO || setup.promptEchoType == 1)
    {
        return;
    }
    gks::InputEcho frame{setup.echoArea};
    if (setup.promptEchoType == 5)
    {
        echoSegmentMenu(state, *prompts, measure.choice, frame);
    }
    else if (setup.promptEchoType == 4)
    {
        frame.labels.push_back({echoLabelAnchor(frame.area), measure.text + "|"});
    }
    else
    {
        const Gfloat step = (frame.area.ymax - frame.area.ymin) / setup.maxChoices;
        for (Gint i = 0; i < setup.maxChoices; ++i)
        {
            if (setup.promptEchoType == 2 && !setup.prompts[i])
            {
                continue;
            }
            std::string line = i + 1 == measure.choice ? "* " : "  ";
            line += std::to_string(i + 1);
            if (setup.promptEchoType == 3)
            {
                line += " ";
                line += setup.strings[i];
            }
            frame.labels.push_back({{frame.area.xmin + 4,
                frame.area.ymax - i * step - std::min(step, 16.0f)}, std::move(line)});
        }
    }
    input.setEcho(GFN_REQUEST_CHOICE, std::move(frame));
}

static void updateTypedChoice(ChoiceMeasure &measure, const ChoicePrompts &prompts,
    const gks::InputEvent &event)
{
    if (event.kind != gks::InputEventKind::Key)
    {
        return;
    }
    if (event.key == '\b' && !measure.text.empty())
    {
        measure.text.pop_back();
    }
    else if (event.key >= ' ' && event.key <= '~' && measure.text.size() <= prompts.maximumLength)
    {
        measure.text += event.key;
    }
    const auto match = std::find(prompts.strings.begin(), prompts.strings.end(), measure.text);
    measure.choice = match == prompts.strings.end() ? 0
        : static_cast<Gint>(match - prompts.strings.begin()) + 1;
}

static void updateChoiceMeasure(const GWSState &state, ChoiceMeasure &measure,
    const Gdefchoice &setup, const ChoicePrompts *prompts,
    gks::RequestInput &input, const gks::InputEvent &event)
{
    using gks::InputEventKind;
    const Gint previous = measure.choice;
    if (setup.promptEchoType == 5)
    {
        if (event.kind == InputEventKind::Position)
        {
            measure.choice = segmentMenuChoice(state, setup.echoArea, *prompts, event.position);
        }
    }
    else if (setup.promptEchoType == 4)
    {
        updateTypedChoice(measure, *prompts, event);
    }
    else if (event.kind == InputEventKind::Key || event.kind == InputEventKind::Choice)
    {
        const Gint choice = event.kind == InputEventKind::Choice ? event.choice : event.key - '0';
        measure.choice = choice >= 1 && choice <= setup.maxChoices
            && (setup.promptEchoType != 2 || setup.prompts[choice - 1]) ? choice : 0;
    }
    else if (setup.promptEchoType == 3 && event.kind == InputEventKind::Position)
    {
        const Glimit &area = setup.echoArea;
        measure.choice = event.position.x >= area.xmin && event.position.x <= area.xmax
            && event.position.y >= area.ymin && event.position.y <= area.ymax
            ? 1 + std::min(setup.maxChoices - 1, static_cast<Gint>(
                (area.ymax - event.position.y) / (area.ymax - area.ymin) * setup.maxChoices)) : 0;
    }
    if (event.kind == InputEventKind::Break && setup.promptEchoType != 1)
    {
        input.setEcho(GFN_REQUEST_CHOICE, std::nullopt);
    }
    else if (measure.choice != previous || (setup.promptEchoType == 4 && event.kind == InputEventKind::Key))
    {
        echoChoice(state, setup, measure, prompts, input);
    }
}

Gint gsamplechoice(Gint wsId, Gint device, Gchoice *value)
{
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::choice,
            GFN_SAMPLE_CHOICE, value != nullptr))
    {
        return error;
    }
    const LogicalInput &input = findWorkstation(wsId)->input;
    const Gint choice = input.currentChoice ? input.currentChoice->choice : (input.choice ? input.choice->initial : 0);
    *value = {choice ? GC_OK : GC_NOCHOICE, choice};
    return GERROR_NONE;
}

Gint greqchoice(Gint wsId, Gint device, Gchoice *value)
{
    constexpr GFunction function = GFN_REQUEST_CHOICE;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Gdefchoice setup{};
    Gint initial = 0;
    if (const Gint error = ginqchoicest(wsId, device, &initial, &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!value)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }

    GWSState &state = *findWorkstation(wsId);
    const std::optional<InputDevice<Gdefchoice, Gint>> &choice = state.input.choice;
    if (!state.backend->requestInput())
    {
        return reportError(GERROR_WS_NOT_INPUT_OUTIN, function, g_errFile);
    }
    gks::RequestInput &input = *state.backend->requestInput();
    ChoiceMeasure measure{initial};
    Gistat status = GNONE;
    const ChoicePrompts *prompts = choice ? choice->choicePrompts.get() : nullptr;
    const Gint error = runDeviceRequest(wsId, setup, function, status,
        [&] { echoChoice(state, setup, measure, prompts, input); }, [&](const gks::InputEvent &event) {
            updateChoiceMeasure(state, measure, setup, prompts, input, event);
            return event.kind == gks::InputEventKind::Trigger;
        });
    if (error == GERROR_NONE)
    {
        value->status = status == GNONE ? GC_NONE : (measure.choice ? GC_OK : GC_NOCHOICE);
        if (value->status == GC_OK)
        {
            value->choice = measure.choice;
        }
    }
    return error;
}

static bool utf8Continuation(char value)
{
    return (static_cast<unsigned char>(value) & 0xc0u) == 0x80u;
}

static std::string utf8Character(char32_t codepoint)
{
    if (codepoint < 0x80 || (codepoint >= 0xd800 && codepoint <= 0xdfff) || codepoint > 0x10ffff)
    {
        return {};
    }
    const std::size_t length = codepoint < 0x800 ? 2 : codepoint < 0x10000 ? 3 : 4;
    const unsigned char prefixes[]{0, 0, 0xc0, 0xe0, 0xf0};
    std::string result(length, '\0');
    for (std::size_t position = length - 1; position != 0; --position)
    {
        result[position] = static_cast<char>(0x80u | (codepoint & 0x3fu));
        codepoint >>= 6;
    }
    result.front() = static_cast<char>(prefixes[length] | codepoint);
    return result;
}

void gks::StringMeasure::update(const InputEvent &event)
{
    const auto moveLeft = [&] {
        while (cursorPosition > 0 && utf8Continuation(value[--cursorPosition]))
        {
        }
    };
    switch (event.kind)
    {
    case InputEventKind::CursorLeft:
        moveLeft();
        break;
    case InputEventKind::CursorRight:
        if (cursorPosition < value.size())
        {
            while (++cursorPosition < value.size() && utf8Continuation(value[cursorPosition]))
            {
            }
        }
        break;
    case InputEventKind::Key:
        if (event.key == '\b' && cursorPosition)
        {
            const std::size_t previous = cursorPosition;
            moveLeft();
            value.erase(cursorPosition, previous - cursorPosition);
        }
        else if (event.unicode)
        {
            const std::string bytes = utf8Character(event.unicode);
            if (value.size() <= capacity && bytes.size() <= capacity - value.size())
            {
                value.insert(cursorPosition, bytes);
                cursorPosition += bytes.size();
            }
        }
        else if (event.key >= ' ' && event.key <= '~' && value.size() < capacity)
        {
            value.insert(cursorPosition++, 1, event.key);
        }
        break;
    default:
        break;
    }
}

static gks::StringMeasure &currentStringMeasure(LogicalInput &input)
{
    if (!input.currentString)
    {
        if (input.string)
        {
            input.currentString.emplace(input.string->initial,
                static_cast<size_t>(input.string->setup.cursor - 1),
                static_cast<size_t>(input.string->setup.maxCharacters));
        }
        else
        {
            input.currentString.emplace("", 0, 72);
        }
    }
    return *input.currentString;
}

static Gint copyStringMeasure(const std::string &measure, Gchar *text, size_t capacity,
    GFunction function)
{
    if (capacity <= measure.size())
    {
        return reportError(GERROR_STRING_EXCEEDS_BUFFER, function, g_errFile);
    }
    std::copy_n(measure.c_str(), measure.size() + 1, text);
    return GERROR_NONE;
}

Gint ggetstring(Gchar *text, size_t capacity)
{
    constexpr GFunction function = GFN_GET_STRING;
    const std::string *measure = nullptr;
    if (const Gint error = getCurrentEvent(measure, text != nullptr, function))
    {
        return error;
    }
    return copyStringMeasure(*measure, text, capacity, function);
}

Gint gsamplestring(Gint wsId, Gint device, Gchar *text, size_t capacity)
{
    constexpr GFunction function = GFN_SAMPLE_STRING;
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::string, function, text != nullptr))
    {
        return error;
    }
    return copyStringMeasure(currentStringMeasure(findWorkstation(wsId)->input).text(),
        text, capacity, function);
}

Gint greqstring(Gint wsId, Gint device, Gchar *text, size_t capacity, Gistat *status)
{
    constexpr GFunction function = GFN_REQUEST_STRING;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    std::array<Gchar, 73> initial{};
    Gdefstring setup{};
    if (const Gint error = ginqstringst(wsId, device, initial.data(), initial.size(), &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!text || !status)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    gks::StringMeasure measure(initial.data(), static_cast<size_t>(setup.cursor - 1),
        static_cast<size_t>(setup.maxCharacters));
    Gistat outcome = GNONE;
    gks::RequestInput *input = findWorkstation(wsId)->backend->requestInput();
    const Gint error = runDeviceRequest(wsId, setup, function, outcome, [] {},
        [&](const gks::InputEvent &event) {
            if (event.kind == gks::InputEventKind::Trigger)
            {
                return true;
            }
            measure.update(event);
            if (setup.echo == GECHO)
            {
                input->echoText(measure.text(), measure.cursor());
            }
            return false;
        }, measure.text());
    if (error != GERROR_NONE)
    {
        return error;
    }
    if (outcome == GOK)
    {
        if (const Gint copyError = copyStringMeasure(measure.text(), text, capacity, function))
        {
            return copyError;
        }
    }
    *status = outcome;
    return GERROR_NONE;
}

namespace
{
bool inPickBounds(const Gpoint &point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

bool nearPickEdge(const Gpoint &point, const Gpoint &first, const Gpoint &last, Gfloat aperture)
{
    const Gfloat dx = last.x - first.x;
    const Gfloat dy = last.y - first.y;
    const Gfloat lengthSquared = dx * dx + dy * dy;
    const Gfloat ratio = lengthSquared > 0.0f
        ? std::clamp(((point.x - first.x) * dx + (point.y - first.y) * dy) / lengthSquared, 0.0f, 1.0f)
        : 0.0f;
    return std::hypot(point.x - first.x - ratio * dx, point.y - first.y - ratio * dy) <= aperture;
}

bool pickPolygon(const std::vector<Gpoint> &points, const Gpoint &point,
    Gfloat aperture, bool interior)
{
    if (points.empty())
    {
        return false;
    }
    bool inside = false;
    Gpoint previous = points.back();
    for (const Gpoint &next : points)
    {
        if (nearPickEdge(point, previous, next, aperture))
        {
            return true;
        }
        if ((previous.y > point.y) != (next.y > point.y)
            && point.x < previous.x + (next.x - previous.x) * (point.y - previous.y) / (next.y - previous.y))
        {
            inside = !inside;
        }
        previous = next;
    }
    return interior && inside;
}

struct PickMeasure
{
    const GWSState &workstation;
    Gpoint point;
    Gfloat scale;
    Gfloat aperture;
    const Gtran *menuMapping = nullptr;
};

bool hitsPrimitive(RetainedPolyline &line, const Gfloat matrix[2][3],
    const PickMeasure &measure, const Glimit &clip)
{
    if (line.curve)
    {
        const std::shared_ptr<const gks::GdpPath> curve = transformGdp(*line.curve, matrix);
        if (!gks::finiteGdp(*curve))
        {
            return false;
        }
        line.points = gks::flattenGdp(*curve, measure.scale);
    }
    else
    {
        transformSegmentPoints(line.points, matrix);
    }
    bool hit = false;
    gks::forEachClippedPolyline(line.points, clip, [&](const std::vector<Gpoint> &path) {
        for (size_t index = 1; index < path.size() && !hit; ++index)
        {
            hit = nearPickEdge(measure.point, path[index - 1], path[index],
                measure.aperture + line.widthScale / (2 * measure.scale));
        }
    });
    return hit;
}

bool hitsPrimitive(RetainedPolymarker &markers, const Gfloat matrix[2][3],
    const PickMeasure &measure, const Glimit &clip)
{
    transformSegmentPoints(markers.centers, matrix);
    const Gfloat nominalRadius = markers.type == GMK_DOT ? 0.5f : gks::nominalMarkerRadius;
    const Gfloat radius = std::clamp(nominalRadius * markers.size, 1.0f, gks::maxMarkerRadius)
        / measure.scale;
    for (const Gpoint &center : markers.centers)
    {
        if (markers.type == GMK_DOT)
        {
            if (inPickBounds(center, clip)
                && nearPickEdge(measure.point, center, center, measure.aperture + radius))
            {
                return true;
            }
            continue;
        }
        bool hit = false;
        const Gpoint up = transformedMarkerUp(markers.type, matrix);
        gks::forEachMarkerStroke(center, markers.type, radius, [&](const std::vector<Gpoint> &path) {
            gks::forEachClippedPolyline(path, clip, [&](const std::vector<Gpoint> &clipped) {
                for (size_t index = 1; index < clipped.size() && !hit; ++index)
                {
                    hit = nearPickEdge(measure.point, clipped[index - 1], clipped[index],
                        measure.aperture);
                }
            });
        }, up);
        if (hit)
        {
            return true;
        }
    }
    return false;
}

bool hitsPrimitive(gks::FillArea &area, const Gfloat matrix[2][3],
    const PickMeasure &measure, [[maybe_unused]] const Glimit &clip)
{
    if (area.curve)
    {
        const std::shared_ptr<const gks::GdpPath> curve = transformGdp(*area.curve, matrix);
        if (!gks::finiteGdp(*curve))
        {
            return false;
        }
        if (curve->identifier == GGDP_AED_BOUNDARY_FILL)
        {
            return false;
        }
        if (curve->identifier == GGDP_RING)
        {
            const bool filled = area.interior != GHOLLOW;
            const std::array<std::vector<Gpoint>, 2> parts = filled
                ? gks::ringFillPolygons(*curve, measure.scale) : gks::ringContours(*curve, measure.scale);
            return std::any_of(parts.begin(), parts.end(), [&](const std::vector<Gpoint> &part)
            {
                return pickPolygon(part, measure.point, measure.aperture, filled);
            });
        }
        area.points = gks::flattenGdp(*curve, measure.scale);
    }
    else
    {
        transformSegmentPoints(area.points, matrix);
    }
    return pickPolygon(area.points, measure.point, measure.aperture, area.interior != GHOLLOW);
}

bool hitsPrimitive(gks::Text &text, const Gfloat matrix[2][3],
    const PickMeasure &measure, [[maybe_unused]] const Glimit &clip)
{
    text.anchor = applySegmentPoint(text.anchor, matrix);
    text.base = applySegmentVector(text.base, matrix);
    text.up = applySegmentVector(text.up, matrix);
    Gextent extent{};
    if (measure.menuMapping
        || !measure.workstation.backend->textExtent(text, measure.workstation.transform.current, extent))
    {
        extent = gks::strokeTextExtent(text, gks::usesGliFilledFont(text));
    }
    return pickPolygon({extent.corner_1, extent.corner_2, extent.corner_3, extent.corner_4},
        measure.point, measure.aperture, true);
}

bool hitsPrimitive(gks::CellArray &array, const Gfloat matrix[2][3],
    const PickMeasure &measure, [[maybe_unused]] const Glimit &clip)
{
    const Grect &rect = array.rectangle;
    std::vector<Gpoint> points{rect.ul, {rect.lr.x, rect.ul.y}, rect.lr, {rect.ul.x, rect.lr.y}};
    transformSegmentPoints(points, matrix);
    return pickPolygon(points, measure.point, measure.aperture, true);
}

bool hitsPictureEntry(const PictureEntry &entry, const PickMeasure &measure)
{
    RetainedPrimitive primitive = entry.primitive;
    realizePictureEntry(primitive, entry, measure.workstation);
    const PrimitiveTransform placement = picturePlacement(entry);
    return std::visit([&](auto &value) {
        Glimit clip = measure.menuMapping ? measure.menuMapping->w : measure.workstation.transform.current.w;
        if (value.clip)
        {
            clip = {std::max(clip.xmin, value.clip->xmin), std::min(clip.xmax, value.clip->xmax),
                std::max(clip.ymin, value.clip->ymin), std::min(clip.ymax, value.clip->ymax)};
        }
        return inPickBounds(measure.point, clip) && hitsPrimitive(value, placement.matrix, measure, clip);
    }, primitive);
}
}

static const PictureEntry *pickPictureEntry(const GWSState &state, const Gpoint &position,
    std::optional<Gint> resident = std::nullopt)
{
    const Gtran device = nativeWorkstationTransform(state, state.transform.current);
    const Gfloat scale = gks::workstationScale(device);
    if (!(scale > 0) || !std::isfinite(scale) || !validInputPoint(position))
    {
        return nullptr;
    }
    const PickMeasure measure{state, deviceToNdc(state.id, position), scale, 4.0f / scale};
    const PictureEntry *top = nullptr;
    for (const PictureEntry &entry : state.primitives)
    {
        if (entry.segment && entry.segment->attributes.vis == GVISIBLE
            && (!resident || state.residentSegmentIds.find(entry.segment->attributes.seg) == resident)
            && (!top || entry.segment->attributes.pri >= top->segment->attributes.pri)
            && hitsPictureEntry(entry, measure))
        {
            top = &entry;
        }
    }
    return top && top->segment->attributes.det == GDETECTABLE ? top : nullptr;
}

std::optional<Gpick> gks::pickInputGeometry(Gint wsId, const Gpoint &position)
{
    if (const PictureEntry *picked = pickPictureEntry(*findWorkstation(wsId), position))
    {
        return Gpick{picked->segment->attributes.seg, picked->pickIdentifier};
    }
    return std::nullopt;
}

static GError prepareChoiceMenu(const GWSState &state, Gdefchoice &setup, ChoicePrompts &prompts)
{
    if (setup.menuSegment < 1)
    {
        return GERROR_INVALID_SEGMENT_NAME;
    }
    const auto segment = g_segments.find(setup.menuSegment);
    if (segment == g_segments.end())
    {
        return GERROR_SEGMENT_NOT_EXIST;
    }
    const std::vector<Gint> &workstations = segment->second->workstations;
    if (std::find(workstations.begin(), workstations.end(), state.id) == workstations.end())
    {
        return GERROR_SEGMENT_NOT_EXIST_ON_WS;
    }
    if (!setup.pickIdentifiers)
    {
        return GERROR_INVALID_INPUT_DATA;
    }
    prompts.pickIdentifiers.assign(setup.pickIdentifiers, setup.pickIdentifiers + setup.maxChoices);
    if (std::any_of(prompts.pickIdentifiers.begin(), prompts.pickIdentifiers.end(),
            [](Gint identifier) { return identifier < 0; }))
    {
        return GERROR_INVALID_INPUT_DATA;
    }
    for (const PictureEntry &entry : state.primitives)
    {
        if (entry.segment == segment->second)
        {
            PictureEntry &snapshot = prompts.menu.emplace_back(entry);
            snapshot.placement = picturePlacement(entry);
            realizePictureEntry(snapshot.primitive, entry, state);
            snapshot.binding.reset();
            snapshot.segment.reset();
        }
    }
    setup.prompts = nullptr;
    setup.strings = nullptr;
    setup.pickIdentifiers = prompts.pickIdentifiers.data();
    return GERROR_NONE;
}

static Gint segmentMenuChoice(const GWSState &state, const Glimit &area,
    const ChoicePrompts &prompts, const Gpoint &position)
{
    if (!inPickBounds(position, area))
    {
        return 0;
    }
    const Gtran mapping{{0, 1, 0, 1}, area};
    const Gpoint ndc{(position.x - area.xmin) / (area.xmax - area.xmin),
        (position.y - area.ymin) / (area.ymax - area.ymin)};
    const Gfloat scale = gks::workstationScale(nativeWorkstationTransform(state, mapping));
    const PickMeasure measure{state, ndc, scale, 4.0f / scale, &mapping};
    for (auto entry = prompts.menu.rbegin(); entry != prompts.menu.rend(); ++entry)
    {
        if (hitsPictureEntry(*entry, measure))
        {
            const auto match = std::find(prompts.pickIdentifiers.begin(), prompts.pickIdentifiers.end(),
                entry->pickIdentifier);
            return match != prompts.pickIdentifiers.end()
                ? static_cast<Gint>(match - prompts.pickIdentifiers.begin()) + 1 : 0;
        }
    }
    return 0;
}

class PictureEcho final : public gks::Workstation
{
public:
    PictureEcho(gks::InputEcho &frame, const WorkstationType &type, bool stretch, bool highlight)
        : frame(frame), type(type), stretch(stretch), highlight(highlight)
    {
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip) override
    {
        const Glimit bounds = clippingWindow(transform, clip);
        gks::forEachClippedPolyline(points, bounds, [&](const std::vector<Gpoint> &path) {
            gks::forEachClippedPolyline(devicePoints(path, transform), frame.area,
                [&](const std::vector<Gpoint> &device) {
                    frame.paths.push_back({device, echoLine(lineType, color, width)});
                });
        });
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path) {
            polyline(path, transform, GLN_SOLID, text.colorIndex, 1, text.clip ? &*text.clip : nullptr);
        }, gks::usesGliFilledFont(text));
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.points.size() < 3)
        {
            return;
        }
        if (highlight || area.interior == GHOLLOW)
        {
            std::vector<Gpoint> boundary = area.points;
            boundary.push_back(boundary.front());
            polyline(boundary, transform, GLN_SOLID, area.colorIndex, 1, clip);
        }
        else if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &path) {
                    polyline(path, transform, GLN_SOLID, area.colorIndex, 1, clip);
                });
        }
        else if (area.interior != GPATTERN || !fillPattern(area, transform))
        {
            const std::vector<Gpoint> contour = gks::clipFillContour(area.points, clippingWindow(transform, clip));
            if (contour.size() >= 3)
            {
                frame.paths.push_back({devicePoints(contour, transform), echoLine(GLN_SOLID, area.colorIndex, 1), true});
            }
        }
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        if (highlight)
        {
            echoCell(array.rectangle, array.clip, 1, transform);
            return;
        }
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                echoCell(array.cellRectangle(column, row), array.clip, array.colorAt(column, row), transform);
            }
        }
    }

private:
    static Glimit clippingWindow(const Gtran &transform, const Glimit *clip)
    {
        const Glimit &window = transform.w;
        return clip ? Glimit{std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
            std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)} : window;
    }

    Gpoint devicePoint(const Gpoint &point, const Gtran &transform) const
    {
        if (!stretch)
        {
            return gks::mapWorkstationPoint(point, transform, gks::workstationScale(transform));
        }
        return {transform.v.xmin + (point.x - transform.w.xmin)
                * (transform.v.xmax - transform.v.xmin) / (transform.w.xmax - transform.w.xmin),
            transform.v.ymin + (point.y - transform.w.ymin)
                * (transform.v.ymax - transform.v.ymin) / (transform.w.ymax - transform.w.ymin)};
    }

    std::vector<Gpoint> devicePoints(const std::vector<Gpoint> &points, const Gtran &transform) const
    {
        std::vector<Gpoint> device;
        device.reserve(points.size());
        for (const Gpoint &point : points)
        {
            device.push_back(devicePoint(point, transform));
        }
        return device;
    }

    Glnbundl echoLine(Gint lineType, Gint color, Gfloat width) const
    {
        return highlight ? Glnbundl{GLN_SOLID, std::max(3.0f, width + 1), 1}
            : Glnbundl{lineType, width, color};
    }

    void echoCell(const Grect &cell, const std::optional<Glimit> &clip, Gint color, const Gtran &transform)
    {
        fillArea({{cell.ul, {cell.lr.x, cell.ul.y}, cell.lr, {cell.ul.x, cell.lr.y}},
            clip, GSOLID, 1, color}, transform);
    }

    bool fillPattern(const gks::FillArea &area, const Gtran &transform)
    {
        const gks::IndexedPattern builtIn = !area.indexedPattern && type.predefinedPattern
            ? gks::indexedRasterTile(area.styleIndex, type.predefinedPattern) : gks::IndexedPattern{};
        const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : builtIn;
        if (tile.colors.empty())
        {
            return false;
        }
        const Gpoint origin = devicePoint(area.patternReference, transform);
        const Gpoint x = devicePoint({area.patternReference.x + area.patternWidth.x,
            area.patternReference.y + area.patternWidth.y}, transform);
        const Gpoint y = devicePoint({area.patternReference.x + area.patternHeight.x,
            area.patternReference.y + area.patternHeight.y}, transform);
        const Glimit clip = clippingWindow(transform, area.clip ? &*area.clip : nullptr);
        gks::FillArea device{devicePoints(gks::clipFillContour(area.points, clip), transform), frame.area,
            GPATTERN, area.styleIndex, area.colorIndex, {x.x - origin.x, x.y - origin.y},
            {y.x - origin.x, y.y - origin.y}, origin, area.indexedPattern};
        const Gtran identity{frame.area, frame.area};
        const gks::MarkerPixelClip bounds{std::ceil(frame.area.xmin), std::floor(frame.area.xmax),
            std::ceil(-frame.area.ymax), std::floor(-frame.area.ymin)};
        return gks::drawAffinePattern(device, tile, identity, 1, 0, bounds,
            [&](int column, int row, int length, Gint color) {
                const Gfloat x = static_cast<Gfloat>(column);
                const Gfloat y = -static_cast<Gfloat>(row);
                frame.paths.push_back({{{x, y}, {x + length, y}}, echoLine(GLN_SOLID, color, 1)});
            });
    }

    gks::InputEcho &frame;
    const WorkstationType &type;
    bool stretch;
    bool highlight;
};

static void appendPictureEcho(const PictureEntry &entry, const GWSState &state, const Gtran &mapping,
    bool stretch, bool highlight, gks::InputEcho &frame)
{
    RetainedPrimitive primitive = entry.primitive;
    realizePictureEntry(primitive, entry, state);
    const PrimitiveTransform placement = picturePlacement(entry);
    PictureEcho echo(frame, *findWorkstationType(state.type), stretch, highlight);
    std::visit([&](auto &value) {
        drawTransformed(echo, state.type, value, placement.matrix, mapping);
    }, primitive);
}

static void echoSegmentMenu(const GWSState &state, const ChoicePrompts &prompts, Gint selected,
    gks::InputEcho &frame)
{
    const Gtran mapping{{0, 1, 0, 1}, frame.area};
    for (const PictureEntry &entry : prompts.menu)
    {
        const bool highlight = selected > 0 && entry.pickIdentifier == prompts.pickIdentifiers[selected - 1];
        appendPictureEcho(entry, state, mapping, true, highlight, frame);
    }
}

static const PictureEntry *initialPickEntry(const GWSState &state, const Gpick &pick)
{
    const auto entry = std::find_if(state.primitives.rbegin(), state.primitives.rend(),
        [&](const PictureEntry &candidate) {
            return candidate.segment && candidate.segment->attributes.seg == pick.segment
                && candidate.segment->attributes.vis == GVISIBLE
                && candidate.segment->attributes.det == GDETECTABLE && candidate.pickIdentifier == pick.identifier;
        });
    return entry == state.primitives.rend() ? nullptr : &*entry;
}

static void echoPickedGeometry(GWSState &state, const Gdefpick &setup, const PictureEntry *picked)
{
    if (setup.echo != GECHO || !picked
        || !(findWorkstationType(state.type)->promptEchoTypes[4] & 0x06u))
    {
        return;
    }
    const Glimit &area = setup.echoArea;
    const Gtran &transform = state.transform.current;
    gks::InputEcho frame{area};
    for (const PictureEntry &entry : state.primitives)
    {
        if (&entry == picked || (entry.segment == picked->segment && setup.promptEchoType >= 2
                && (setup.promptEchoType == 3 || entry.pickIdentifier == picked->pickIdentifier)))
        {
            appendPictureEcho(entry, state, transform, false, true, frame);
        }
    }
    if (!frame.paths.empty())
    {
        state.backend->requestInput()->flashEcho(GFN_REQUEST_PICK, std::move(frame));
    }
}

static const PictureEntry *resolvePick(const GWSState &state, const Gpoint &position,
    const std::optional<gks::ResidentPick> &native);

static std::optional<Gpick> currentPickMeasure(const GWSState &state)
{
    if (state.input.currentPickPosition)
    {
        if (const PictureEntry *entry = resolvePick(state, *state.input.currentPickPosition,
                state.input.currentResidentPick))
        {
            return Gpick{entry->segment->attributes.seg, entry->pickIdentifier};
        }
        return std::nullopt;
    }
    if (state.input.pick && initialPickEntry(state, state.input.pick->initial))
    {
        return state.input.pick->initial;
    }
    return std::nullopt;
}

Gint gsamplepick(Gint wsId, Gint device, Gqpick *value)
{
    if (const Gint error = sampleDevice(wsId, device, &Gnumdev::pick,
            GFN_SAMPLE_PICK, value != nullptr))
    {
        return error;
    }
    const std::optional<Gpick> pick = currentPickMeasure(*findWorkstation(wsId));
    *value = {pick ? GP_OK : GP_NOPICK, pick.value_or(Gpick{})};
    return GERROR_NONE;
}

static const PictureEntry *resolvePick(const GWSState &state, const Gpoint &position,
    const std::optional<gks::ResidentPick> &native)
{
    if (!native)
    {
        return pickPictureEntry(state, position);
    }
    if (!canPickResidentPicture(state))
    {
        // The Whizzard Pick module also reports over host-replayed pictures.
        return state.type == GWSTYPE_WHIZZARD1645 || state.type == GWSTYPE_WHIZZARD1645_1280
            ? pickPictureEntry(state, position) : nullptr;
    }
    if (native->segment <= 0)
    {
        return nullptr;
    }

    const std::map<Gint, ResidentPickIds>::const_iterator labels =
        state.residentPickIds.find(native->segment);
    if (labels == state.residentPickIds.end())
    {
        return nullptr;
    }
    if (!native->identifier && labels->second.identifiers.size() != 1)
    {
        return pickPictureEntry(state, position, native->segment);
    }
    const std::optional<Gint> identifier = labels->second.resolve(native->identifier.value_or(1));
    if (!identifier)
    {
        return nullptr;
    }

    for (auto entry = state.primitives.rbegin(); entry != state.primitives.rend(); ++entry)
    {
        if (entry->segment && entry->pickIdentifier == *identifier
            && entry->segment->attributes.vis == GVISIBLE
            && entry->segment->attributes.det == GDETECTABLE
            && state.residentSegmentIds.find(entry->segment->attributes.seg) == native->segment)
        {
            return &*entry;
        }
    }
    return nullptr;
}

Gint greqpick(Gint wsId, Gint device, Gqpick *value)
{
    constexpr GFunction function = GFN_REQUEST_PICK;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    Gpick initial{};
    Gdefpick setup{};
    if (const Gint error = ginqpickst(wsId, device, &initial, &setup))
    {
        return reportError(error, function, g_errFile);
    }
    if (!value)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    GWSState &state = *findWorkstation(wsId);
    Gistat status = GNONE;
    std::optional<Gpick> measure;
    std::optional<Gpoint> position;
    std::optional<gks::ResidentPick> native;
    const Gint error = runDeviceRequest(wsId, setup, function, status, [] {},
        [&](const gks::InputEvent &event) {
            if (event.kind == gks::InputEventKind::Position)
            {
                position = event.position;
                native = event.residentPick;
            }
            if (event.kind != gks::InputEventKind::Trigger)
            {
                return false;
            }
            const PictureEntry *picked = position ? resolvePick(state, *position, native)
                : initialPickEntry(state, initial);
            if (picked)
            {
                measure = Gpick{picked->segment->attributes.seg, picked->pickIdentifier};
                echoPickedGeometry(state, setup, picked);
            }
            return true;
        });
    if (error == GERROR_NONE)
    {
        value->status = status == GNONE ? GP_NONE : (measure ? GP_OK : GP_NOPICK);
        if (value->status == GP_OK)
        {
            value->pick = *measure;
        }
    }
    return error;
}

static void primeContinuousEcho(GWSState &state, GFunction request, Gint device)
{
    LogicalInput &input = state.input;
    gks::RequestInput &backend = *state.backend->requestInput();
    switch (request)
    {
    case GFN_REQUEST_LOCATOR:
        if (input.locator && input.locator->setup.promptEchoType != 1)
        {
            const Gpoint position = locatorDevicePosition(state, input.locator->initial);
            echoLocator(state, {gks::InputEventKind::Position, position}, GECHO);
        }
        break;
    case GFN_REQUEST_STROKE:
        if (input.stroke && input.stroke->setup.promptEchoType != 1)
        {
            Gdefstroke setup = input.stroke->setup;
            setup.echo = GECHO;
            echoStroke(state, setup, currentStrokeMeasure(input));
        }
        break;
    case GFN_REQUEST_VALUATOR:
    {
        ValuatorDevice &valuator = input.valuators[device - 1];
        if (valuator.setup && valuator.setup->setup.promptEchoType != 1)
        {
            Gdefval setup = valuator.setup->setup;
            setup.echo = GECHO;
            valuator.current = ValuatorMeasure{setup.value, {}};
            echoValuator(setup, setup.value, backend, device);
        }
        break;
    }
    case GFN_REQUEST_CHOICE:
        if (input.choice && input.choice->setup.promptEchoType != 1)
        {
            Gdefchoice setup = input.choice->setup;
            setup.echo = GECHO;
            input.currentChoice = ChoiceMeasure{input.choice->initial};
            echoChoice(state, setup, *input.currentChoice, input.choice->choicePrompts.get(), backend);
        }
        break;
    default:
        break;
    }
}

static bool receivesInput(const LogicalInput &input, Gint Gnumdev::*count,
    const gks::InputEvent &event)
{
    const bool valuator = count == &Gnumdev::valuator;
    if (valuator)
    {
        if (event.valuatorDevice < 1 || static_cast<std::size_t>(event.valuatorDevice) > input.valuators.size())
        {
            return false;
        }
    }
    else if (event.valuatorDevice != 1)
    {
        return false;
    }
    const std::size_t index = inputClassIndex(count);
    return inputControl(input, count, valuator ? event.valuatorDevice : 1).mode != GREQUEST
        && (event.targets ? (event.targets & (1u << index)) != 0
            : !event.target || event.target == gks::inputRequests[index]);
}

static void queueTriggerReports(GWSState &state, const gks::InputEvent &event, bool valuatorReady)
{
    LogicalInput &input = state.input;
    std::vector<gks::InputReport> reports;
    const auto enabled = [&](Gint Gnumdev::*count) {
        return receivesInput(input, count, event)
            && inputControl(input, count, count == &Gnumdev::valuator ? event.valuatorDevice : 1).mode == GEVENT;
    };
    if (enabled(&Gnumdev::locator))
    {
        const Gloc locator = input.currentLocatorPosition
            ? gks::mapInputPosition(state.id, *input.currentLocatorPosition)
            : (input.locator ? input.locator->initial : Gloc{0, {0.5f, 0.5f}});
        reports.push_back({state.id, 1, GFN_REQUEST_LOCATOR, locator});
    }
    if (enabled(&Gnumdev::stroke))
    {
        const InitialStroke &stroke = currentStrokeMeasure(input);
        gks::StrokeReport report{0, std::vector<Gpoint>(stroke.points.size())};
        report.transform = snapshotStroke(stroke.points, stroke.transform, report.points.data());
        reports.push_back({state.id, 1, GFN_REQUEST_STROKE, std::move(report)});
        input.currentStroke.reset();
        if (input.stroke && input.stroke->setup.promptEchoType != 1)
        {
            state.backend->requestInput()->setEcho(GFN_REQUEST_STROKE, std::nullopt);
        }
    }
    if (enabled(&Gnumdev::valuator) && valuatorReady)
    {
        ValuatorMeasure &measure = *input.valuators[event.valuatorDevice - 1].current;
        reports.push_back({state.id, event.valuatorDevice, GFN_REQUEST_VALUATOR, measure.value});
        measure.digits.clear();
    }
    if (enabled(&Gnumdev::choice))
    {
        const Gint choice = input.currentChoice->choice;
        reports.push_back({state.id, 1, GFN_REQUEST_CHOICE,
            Gchoice{choice ? GC_OK : GC_NOCHOICE, choice}});
    }
    if (enabled(&Gnumdev::pick))
    {
        const std::optional<Gpick> pick = currentPickMeasure(state);
        reports.push_back({state.id, 1, GFN_REQUEST_PICK,
            Gqpick{pick ? GP_OK : GP_NOPICK, pick.value_or(Gpick{})}});
    }
    if (enabled(&Gnumdev::string))
    {
        reports.push_back({state.id, 1, GFN_REQUEST_STRING, currentStringMeasure(input).text()});
    }
    g_gksState.inputQueue.push(std::move(reports));
}

static void applyDialReport(GWSState &state, const gks::DialReport &report)
{
    struct PreviousMeasure
    {
        Gint device;
        Gfloat value;
    };
    std::vector<PreviousMeasure> changedEvents;
    for (const gks::DialMotion &motion : report)
    {
        if (motion.device < 1 || static_cast<std::size_t>(motion.device) > state.input.valuators.size())
        {
            continue;
        }
        ValuatorDevice &device = state.input.valuators[motion.device - 1];
        if (device.control.mode == GREQUEST)
        {
            continue;
        }
        Gdefval setup{};
        ginqvalst(state.id, motion.device, &setup);
        if (!device.current)
        {
            device.current = ValuatorMeasure{setup.value, {}};
        }
        const Gfloat previous = device.current->value;
        if (!applyDialMotion(*device.current, setup, motion))
        {
            continue;
        }
        echoDialValuator(setup, device.current->value, *state.backend->requestInput(), motion.device);
        if (device.control.mode == GEVENT
            && std::none_of(changedEvents.begin(), changedEvents.end(), [&](const PreviousMeasure &entry) {
                return entry.device == motion.device;
            }))
        {
            changedEvents.push_back({motion.device, previous});
        }
    }

    std::vector<gks::InputReport> reports;
    for (const PreviousMeasure &entry : changedEvents)
    {
        const Gfloat value = state.input.valuators[entry.device - 1].current->value;
        if (value != entry.value)
        {
            reports.push_back({state.id, entry.device, GFN_REQUEST_VALUATOR, value});
        }
    }
    g_gksState.inputQueue.push(std::move(reports));
}

static void applyContinuousEvent(GWSState &state, const gks::InputEvent &event)
{
    if (event.kind == gks::InputEventKind::DialMotion)
    {
        applyDialReport(state, event.dials);
        return;
    }
    LogicalInput &input = state.input;
    if (receivesInput(input, &Gnumdev::locator, event))
    {
        if (event.kind == gks::InputEventKind::Position && validInputPoint(event.position))
        {
            input.currentLocatorPosition = event.position;
        }
        echoLocator(state, event, input.controls[inputClassIndex(&Gnumdev::locator)].echo);
    }
    if (receivesInput(input, &Gnumdev::stroke, event))
    {
        Gdefstroke setup = input.stroke ? input.stroke->setup : Gdefstroke{1, state.deviceViewport, 64};
        setup.echo = input.controls[inputClassIndex(&Gnumdev::stroke)].echo;
        InitialStroke &measure = currentStrokeMeasure(input);
        if (updateStrokeMeasure(measure, setup, state.id, event))
        {
            echoStroke(state, setup, measure);
        }
        if (event.kind == gks::InputEventKind::Break && setup.promptEchoType != 1)
        {
            state.backend->requestInput()->setEcho(GFN_REQUEST_STROKE, std::nullopt);
        }
    }
    bool valuatorReady = false;
    if (receivesInput(input, &Gnumdev::valuator, event))
    {
        Gdefval setup{};
        const Gint device = event.valuatorDevice;
        ginqvalst(state.id, device, &setup);
        ValuatorDevice &valuator = input.valuators[device - 1];
        const Gimode valuatorMode = valuator.control.mode;
        if (!valuator.current)
        {
            valuator.current = ValuatorMeasure{setup.value, {}};
            echoValuator(setup, setup.value, *state.backend->requestInput(), device);
        }
        ValuatorMeasure &measure = *valuator.current;
        valuatorReady = updateValuatorMeasure(measure, setup,
            *state.backend->requestInput(), event, valuatorMode, device);
    }
    if (receivesInput(input, &Gnumdev::choice, event))
    {
        Gdefchoice setup{};
        Gint initial = 0;
        ginqchoicest(state.id, 1, &initial, &setup);
        gks::RequestInput &device = *state.backend->requestInput();
        const ChoicePrompts *prompts = input.choice ? input.choice->choicePrompts.get() : nullptr;
        if (!input.currentChoice)
        {
            input.currentChoice = ChoiceMeasure{initial};
            echoChoice(state, setup, *input.currentChoice, prompts, device);
        }
        updateChoiceMeasure(state, *input.currentChoice, setup, prompts, device, event);
    }
    if (receivesInput(input, &Gnumdev::pick, event))
    {
        if (event.kind == gks::InputEventKind::Position && validInputPoint(event.position))
        {
            input.currentPickPosition = event.position;
            input.currentResidentPick = event.residentPick;
        }
        else if (event.kind == gks::InputEventKind::Trigger)
        {
            Gdefpick setup{};
            Gpick initial{};
            ginqpickst(state.id, 1, &initial, &setup);
            const PictureEntry *picked = input.currentPickPosition
                ? resolvePick(state, *input.currentPickPosition, input.currentResidentPick)
                : initialPickEntry(state, initial);
            echoPickedGeometry(state, setup, picked);
        }
    }
    const InputControl &stringControl = input.controls[inputClassIndex(&Gnumdev::string)];
    if (receivesInput(input, &Gnumdev::string, event)
        && event.kind != gks::InputEventKind::Trigger)
    {
        gks::StringMeasure &measure = currentStringMeasure(input);
        measure.update(event);
        if (stringControl.echo == GECHO)
        {
            state.backend->requestInput()->echoText(measure.text(), measure.cursor());
        }
    }
    if (event.kind == gks::InputEventKind::Trigger)
    {
        queueTriggerReports(state, event, valuatorReady);
    }
}

static GError checkTransformationArguments(const Gpoint *fixed, const Gpoint *shift,
    const Gpoint *scale, Gcsw coordinates, const Gfloat result[2][3])
{
    if (g_opState == GGKCL)
    {
        return GERROR_NOT_STATE_GKOP_WSOP_WSAC_SGOP;
    }
    if (coordinates != GWC && coordinates != GNDC)
    {
        return GERROR_INVALID_ENUM;
    }
    return fixed && shift && scale && result ? GERROR_NONE : GERROR_C_NULLPTR;
}

static void evaluateTransformation(const Gpoint &fixed, const Gpoint &shift,
    Gfloat angle, const Gpoint &scale, Gcsw coordinates, Gfloat result[2][3])
{
    const Gtran &normalization = currentNormalization();
    const Gpoint anchor = coordinates == GWC ? normalizePoint(fixed, normalization) : fixed;
    const Gpoint offset = coordinates == GWC ? normalizeVector(shift, normalization) : shift;
    const Gfloat cosine = std::cos(angle);
    const Gfloat sine = std::sin(angle);
    result[0][0] = scale.x * cosine;
    result[0][1] = scale.x * sine;
    result[1][0] = -scale.y * sine;
    result[1][1] = scale.y * cosine;
    for (int axis = 0; axis < 2; ++axis)
    {
        const Gfloat target = axis == 0 ? anchor.x + offset.x : anchor.y + offset.y;
        result[axis][2] = target - anchor.x * result[0][axis] - anchor.y * result[1][axis];
    }
}

Gint gevaltran(const Gpoint *fixed, const Gpoint *shift, Gfloat angle,
    const Gpoint *scale, Gcsw coordinates, Gfloat result[2][3])
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (const GError error = checkTransformationArguments(fixed, shift, scale, coordinates, result))
    {
        return reportError(error, GFN_EVALUATE_TRANSFORMATION_MATRIX, g_errFile);
    }
    evaluateTransformation(*fixed, *shift, angle, *scale, coordinates, result);
    return GERROR_NONE;
}

Gint gaccumtran(const Gfloat matrix[2][3], const Gpoint *fixed, const Gpoint *shift,
    Gfloat angle, const Gpoint *scale, Gcsw coordinates, Gfloat result[2][3])
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    constexpr GFunction function = GFN_ACCUMULATE_TRANSFORMATION_MATRIX;
    if (const GError error = checkTransformationArguments(fixed, shift, scale, coordinates, result))
    {
        return reportError(error, function, g_errFile);
    }
    if (!matrix)
    {
        return reportError(GERROR_C_NULLPTR, function, g_errFile);
    }
    Gfloat next[2][3]{};
    evaluateTransformation(*fixed, *shift, angle, *scale, coordinates, next);
    const PrimitiveTransform composed = composeTransform(next, matrix);
    std::copy_n(composed.matrix[0], 3, result[0]);
    std::copy_n(composed.matrix[1], 3, result[1]);
    return GERROR_NONE;
}

Gint gcellarray(Grect *rect, Gidim *dims, Gint *colors)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_CELL_ARRAY, g_errFile);
        return GERROR_NOT_STATE_WSAC_SGOP;
    }
    if (!rect || !dims || !colors)
    {
        reportError(GERROR_C_NULLPTR, GFN_CELL_ARRAY, g_errFile);
        return GERROR_C_NULLPTR;
    }

    const std::size_t width = dims->x_dim;
    const std::size_t height = dims->y_dim;
    if (width == 0 || height == 0 || height > std::vector<Gint>{}.max_size() / width)
    {
        reportError(GERROR_INVALID_COLOR_DIMENSIONS, GFN_CELL_ARRAY, g_errFile);
        return GERROR_INVALID_COLOR_DIMENSIONS;
    }

    const Gtran &transform = currentNormalization();
    // Finish retaining all copies before any workstation draws the array.
    Gint retained = 0;
    try
    {
        const gks::CellArray array{
            {normalizePoint(rect->ul, transform), normalizePoint(rect->lr, transform)},
            *dims, width, std::vector<Gint>(colors, colors + width * height),
            g_gksState.clipping == GCLIP ? std::optional<Glimit>(transform.v) : std::nullopt
        };
        for (; retained < g_gksState.numActiveWs; ++retained)
        {
            GWSState &state = *findWorkstation(g_gksState.activeWs[retained]);
            if (isWiss(state) && !g_openSegment)
            {
                continue;
            }
            gks::CellArray realized = array;
            if (!isWiss(state))
            {
                for (Gint &color : realized.colors)
                {
                    color = realizeColorIndex(color, state.colorCount);
                }
            }
            retainPictureEntry(state, {std::move(realized), g_openSegment, {}, {},
                g_openSegment ? g_gksState.pickIdentifier : 0});
        }
    }
    catch (const std::bad_alloc &)
    {
        for (Gint i = 0; i < retained; ++i)
        {
            GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
            if (!isWiss(state) || g_openSegment)
            {
                state.primitives.pop_back();
            }
        }
        reportError(GERROR_GKS_STORAGE_OVERFLOW, GFN_CELL_ARRAY, g_errFile);
        return GERROR_GKS_STORAGE_OVERFLOW;
    }

    for (Gint i = 0; i < retained; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        if (!isWiss(state) || g_openSegment)
        {
            drawSubmittedEntry(state);
        }
    }
    return presentImmediateOutput(GFN_CELL_ARRAY);
}

Gint gfillarea(Gint numPoints, Gpoint *points)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_FILL_AREA, g_errFile);
        return GERROR_NOT_STATE_WSAC_SGOP;
    }
    if (numPoints < 3)
    {
        reportError(GERROR_INVALID_NUM_POINTS, GFN_FILL_AREA, g_errFile);
        return GERROR_INVALID_NUM_POINTS;
    }
    if (!points)
    {
        reportError(GERROR_C_NULLPTR, GFN_FILL_AREA, g_errFile);
        return GERROR_C_NULLPTR;
    }


    const Gtran &transform = currentNormalization();
    dispatchPrimitive(makeFillArea(normalizePoints(numPoints, points, transform), transform),
        g_gksState.currentFillIndex);
    return presentImmediateOutput(GFN_FILL_AREA);
}

Gint gpolyline(Gint numPoints, Gpoint *points)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_POLYLINE, g_errFile);
        return GERROR_NOT_STATE_WSAC_SGOP;
    }
    if (numPoints < 2)
    {
        reportError(GERROR_INVALID_NUM_POINTS, GFN_POLYLINE, g_errFile);
        return GERROR_INVALID_NUM_POINTS;
    }
    const Gtran &transform = currentNormalization();
    const std::vector<Gpoint> normalized = normalizePoints(numPoints, points, transform);

    if (g_gksState.clipping == GNOCLIP)
    {
        dispatchPolyline(normalized, std::nullopt);
        return presentImmediateOutput(GFN_POLYLINE);
    }

    if (g_openSegment)
    {
        dispatchPolyline(normalized, transform.v);
        return presentImmediateOutput(GFN_POLYLINE);
    }

    const Gint *active = g_gksState.activeWs;
    const bool needsOriginalPath = std::any_of(active, active + g_gksState.numActiveWs,
        [](Gint id) { return keepsPolylineBeforeClipping(findWorkstation(id)->type); });
    if (needsOriginalPath)
    {
        dispatchPolyline(normalized, transform.v,
            [](const GWSState &state) { return keepsPolylineBeforeClipping(state.type); });
    }
    gks::forEachClippedPolyline(normalized, transform.v, [&](const std::vector<Gpoint> &path)
    {
        dispatchPolyline(path, transform.v,
            [](const GWSState &state) { return !keepsPolylineBeforeClipping(state.type); });
    });
    return presentImmediateOutput(GFN_POLYLINE);
}

Gint gpolymarker(Gint numPoints, Gpoint *points)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_POLYMARKER, g_errFile);
        return GERROR_NOT_STATE_WSAC_SGOP;
    }
    if (numPoints < 1)
    {
        reportError(GERROR_INVALID_NUM_POINTS, GFN_POLYMARKER, g_errFile);
        return GERROR_INVALID_NUM_POINTS;
    }
    const Gtran &transform = currentNormalization();
    RetainedPolymarker markers{
        normalizePoints(numPoints, points, transform),
        g_gksState.clipping == GCLIP ? std::optional<Glimit>(transform.v) : std::nullopt,
        g_gksState.currentMarkerType, g_gksState.currentMarkerSize,
        g_gksState.currentMarkerColorIndex
    };
    dispatchPrimitive(markers, g_gksState.currentMarkerIndex);
    return presentImmediateOutput(GFN_POLYMARKER);
}

namespace
{
GError checkPixelInquiry(Gint wsId, const GWSState *state)
{
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    if (wsId < 0)
    {
        return GERROR_INVALID_WSID;
    }
    if (!state)
    {
        return GERROR_WS_NOT_OPEN;
    }
    const Gwscat category = findWorkstationType(state->type)->category;
    if (category != GOUTPUT && category != GOUTIN)
    {
        return GERROR_WS_NOT_OUTPUT_OUTIN;
    }
    return state->backend->supportsPixelReadback() ? GERROR_NONE : GERROR_WS_NO_PIXEL_READBACK;
}

Gpoint mapPixel(const GWSState &state, const Gpoint &point)
{
    const Gtran workstation = nativeWorkstationTransform(state, state.transform.current);
    const Gpoint ndc = normalizePoint(point, currentNormalization());
    const Gpoint device =
        gks::mapWorkstationPoint(ndc, workstation, gks::workstationScale(workstation));
    return {std::round(device.x), std::round(device.y)};
}

bool validPixelPoint(const Gpoint &point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}
}

Gint ginqpixelarraydim(Gint wsId, const Grect *rectangle, Gipoint *dimensions)
{
    const GWSState *state = findWorkstation(wsId);
    if (const GError error = checkPixelInquiry(wsId, state))
    {
        return error;
    }
    if (!rectangle || !dimensions)
    {
        return GERROR_C_NULLPTR;
    }
    const Gpoint first = mapPixel(*state, rectangle->ul);
    const Gpoint last = mapPixel(*state, rectangle->lr);
    const double columns = std::abs(static_cast<double>(first.x) - last.x) + 1.0;
    const double rows = std::abs(static_cast<double>(first.y) - last.y) + 1.0;
    const Gint maximum = std::numeric_limits<Gint>::max();
    if (!(columns <= maximum && rows <= maximum))
    {
        return GERROR_INVALID_COLOR_DIMENSIONS;
    }
    *dimensions = {static_cast<Gint>(columns), static_cast<Gint>(rows)};
    return GERROR_NONE;
}

Gint ginqpixelarray(Gint wsId, const Gpoint *upperLeft, const Gipoint *dimensions,
    size_t capacity, Gpxarray *value)
{
    const GWSState *state = findWorkstation(wsId);
    if (const GError error = checkPixelInquiry(wsId, state))
    {
        return error;
    }
    if (!upperLeft || !dimensions || !value || !value->array)
    {
        return GERROR_C_NULLPTR;
    }
    if (dimensions->x <= 0 || dimensions->y <= 0
        || capacity / static_cast<std::size_t>(dimensions->x)
            < static_cast<std::size_t>(dimensions->y))
    {
        return GERROR_INVALID_COLOR_DIMENSIONS;
    }
    const Gpoint origin = mapPixel(*state, *upperLeft);
    if (!validPixelPoint(origin))
    {
        return GERROR_INVALID_RECT;
    }

    const Glimit &raster = state->logicalDisplayExtent ? state->nativeDisplayViewport : state->deviceViewport;
    const std::size_t stride = dimensions->x;
    const double left = std::max(0.0, static_cast<double>(origin.x));
    const double top = std::min(static_cast<double>(raster.ymax),
        static_cast<double>(origin.y));
    const double right = std::min(static_cast<double>(raster.xmax),
        static_cast<double>(origin.x) + dimensions->x - 1);
    const double bottom = std::max(0.0, static_cast<double>(origin.y) - dimensions->y + 1);
    const bool outside = left != origin.x || top != origin.y
        || right - left + 1 != dimensions->x || top - bottom + 1 != dimensions->y;
    value->covalid = outside ? GPRESENT : GABSENT;
    if (outside)
    {
        std::fill_n(value->array, stride * dimensions->y, -1);
    }
    if (left > right || top < bottom)
    {
        return GERROR_NONE;
    }

    const std::size_t offset = static_cast<std::size_t>(origin.y - top) * stride
        + static_cast<std::size_t>(left - origin.x);
    const Gipoint clippedOrigin{static_cast<Gint>(left), static_cast<Gint>(top)};
    const Gipoint clippedSize{static_cast<Gint>(right - left + 1), static_cast<Gint>(top - bottom + 1)};
    return state->backend->readPixels(clippedOrigin, clippedSize, value->array + offset, stride)
        ? GERROR_NONE : GERROR_IO_ERROR_WHILE_READING_WS;
}

Gint ginqpixel(Gint wsId, const Gpoint *point, Gint *color)
{
    const Gipoint dimensions{1, 1};
    Gpxarray value{GABSENT, color};
    return ginqpixelarray(wsId, point, &dimensions, 1, &value);
}

Gint ginqtextextent(Gint wsId, Gpoint *pos, const Gchar *text, Gextent *value)
{
    GError error = GERROR_NONE;
    const GWSState *state = findWorkstation(wsId);
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        error = GERROR_NOT_STATE_WSOP_WSAC_SGOP;
    }
    else if (wsId < 0)
    {
        error = GERROR_INVALID_WSID;
    }
    else if (!state)
    {
        error = GERROR_WS_NOT_OPEN;
    }
    else if (const Gwscat category = findWorkstationType(state->type)->category;
        category != GOUTPUT && category != GOUTIN && (category != GMO || recordsGksm(*state)))
    {
        error = GERROR_WS_NOT_OUTPUT_OUTIN;
    }
    else if (!pos || !text || !value)
    {
        error = GERROR_C_NULLPTR;
    }
    else if (!*text)
    {
        error = GERROR_INVALID_STRING_CODE;
    }
    else
    {
        const Gtran &normalization = currentNormalization();
        Gextent ndc{};
        gks::Text realized = makeText(*pos, text, normalization);
        realizePrimitive(realized, *state, {g_gksState.asfs, g_gksState.currentTextIndex});
        const Gtran device = nativeWorkstationTransform(*state, state->transform.current);
        if (state->backend->textExtent(realized, device, ndc))
        {
            *value = {denormalizePoint(ndc.concat, normalization),
                denormalizePoint(ndc.corner_1, normalization),
                denormalizePoint(ndc.corner_2, normalization),
                denormalizePoint(ndc.corner_3, normalization),
                denormalizePoint(ndc.corner_4, normalization)};
            return GERROR_NONE;
        }
        error = GERROR_FONT_PREC_NOT_SUPPORTED;
    }
    return error;
}

Gint gtext(Gpoint *start, const Gchar *text)
{
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_TEXT, g_errFile);
        return GERROR_NOT_STATE_WSAC_SGOP;
    }
    if (!start || !text)
    {
        reportError(GERROR_C_NULLPTR, GFN_TEXT, g_errFile);
        return GERROR_C_NULLPTR;
    }
    if (*text)
    {
        dispatchPrimitive(makeText(*start, text, currentNormalization()), g_gksState.currentTextIndex);
        return presentImmediateOutput(GFN_TEXT);
    }
    return GERROR_NONE;
}

namespace
{
using gks::MetafileItem;

Gint invalidMetafileData()
{
    return reportError(GERROR_INVALID_ITEM_CONTENT_DATA, GFN_INTERPRET_METAFILE_ITEM, g_errFile);
}

template<typename... Values>
bool metafileFields(std::istream &data, Values &... values)
{
    return ((static_cast<bool>(data >> values)) && ...) && gks::metafileAtEnd(data);
}

template<typename Operation>
Gint forActiveWorkstations(const Operation &apply)
{
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        const Gint id = g_gksState.activeWs[i];
        if (isWiss(*findWorkstation(id)))
        {
            continue;
        }
        if (const Gint error = apply(id))
        {
            return error;
        }
    }
    return GERROR_NONE;
}

template<typename Visit>
void visitMetafileColors(const RetainedPrimitive &primitive, const Visit &visit)
{
    if (const gks::CellArray *array = std::get_if<gks::CellArray>(&primitive))
    {
        for (Gint index : array->colors) { visit(index); }
        return;
    }
    if (const gks::FillArea *fill = std::get_if<gks::FillArea>(&primitive))
    {
        if (fill->indexedPattern)
        {
            for (Gint index : fill->indexedPattern->colors) { visit(index); }
        }
    }
    std::visit([&](const auto &value)
    {
        if constexpr (!std::is_same_v<std::decay_t<decltype(value)>, gks::CellArray>)
        {
            visit(value.colorIndex);
        }
    }, primitive);
}

void remapMetafileColors(RetainedPrimitive &primitive, const std::vector<Gint> &indices)
{
    std::visit([&](auto &value)
    {
        using Primitive = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Primitive, gks::CellArray>)
        {
            for (Gint &color : value.colors) { color = indices[color]; }
        }
        else
        {
            value.colorIndex = indices[value.colorIndex];
            if constexpr (std::is_same_v<Primitive, gks::FillArea>)
            {
                if (value.indexedPattern)
                {
                    std::shared_ptr<gks::IndexedPattern> pattern =
                        std::make_shared<gks::IndexedPattern>(*value.indexedPattern);
                    for (Gint &color : pattern->colors) { color = indices[color]; }
                    value.indexedPattern = std::move(pattern);
                }
            }
        }
    }, primitive);
}

struct ReplayColor
{
    Gint index;
    Gcobundl requested;
};

double colorDistance(Gcobundl first, Gcobundl second)
{
    const double r = first.red - second.red;
    const double g = first.green - second.green;
    const double b = first.blue - second.blue;
    return r * r + g * g + b * b;
}

std::vector<Gint> stageReplayColors(const GWSState &state, const std::vector<Gcobundl> &source,
    std::vector<ReplayColor> &changes)
{
    const WorkstationType &type = *findWorkstationType(state.type);
    const auto realize = [&](Gint index, const Gcobundl &color)
    {
        if (type.realizeOpenColor)
        {
            return type.realizeOpenColor(*state.backend, index, color);
        }
        return type.realizeColor ? type.realizeColor(color) : color;
    };
    std::vector<bool> occupied(state.colorCount, false);
    std::vector<Gcobundl> palette;
    palette.reserve(state.colorCount);
    for (Gint i = 0; i < state.colorCount; ++i)
    {
        palette.push_back(realize(i, state.colorTable[i]));
    }
    for (const PictureEntry &entry : state.primitives)
    {
        visitMetafileColors(entry.primitive, [&](Gint index)
        {
            if (index >= 0 && index < state.colorCount)
            {
                occupied[index] = true;
            }
        });
    }
    std::vector<Gint> indices;
    indices.reserve(source.size());
    for (const Gcobundl &color : source)
    {
        Gint best = 0;
        Gint free = -1;
        double distance = colorDistance(color, palette.front());
        for (Gint i = 1; i < state.colorCount; ++i)
        {
            const double candidate = colorDistance(color, palette[i]);
            if (candidate < distance)
            {
                best = i;
                distance = candidate;
            }
            if (!occupied[i] && free < 0)
            {
                free = i;
            }
        }
        if (free >= 0 && colorDistance(color, realize(free, color)) < distance)
        {
            best = free;
            palette[best] = realize(best, color);
            changes.push_back({best, color});
        }
        occupied[best] = true;
        indices.push_back(best);
    }
    return indices;
}

Gint interpretPrimitive(MetafileItem type, std::string_view payload)
{
    const std::optional<gks::MetafilePrimitive> primitive = gks::decodeMetafilePrimitive(type, payload);
    if (!primitive || (primitive->binding && !g_openSegment))
    {
        return invalidMetafileData();
    }
    if (g_opState != GWSAC && g_opState != GSGOP)
    {
        return reportError(GERROR_NOT_STATE_WSAC_SGOP, GFN_INTERPRET_METAFILE_ITEM, g_errFile);
    }

    if (!primitive->colors.empty())
    {
        bool valid = true;
        visitMetafileColors(primitive->value, [&](Gint index)
        {
            valid = valid && index >= 0 && static_cast<std::size_t>(index) < primitive->colors.size();
        });
        if (!valid)
        {
            return invalidMetafileData();
        }
    }

    // Stage each copy before publishing any part of this item.
    std::vector<std::vector<ReplayColor>> changes(g_gksState.numActiveWs);
    std::vector<PictureEntry> copies;
    copies.reserve(g_gksState.numActiveWs);
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        PictureEntry &entry = copies.emplace_back(
            PictureEntry{primitive->value, g_openSegment, primitive->binding, primitive->placement,
                primitive->pickIdentifier});
        if (!entry.binding && !isWiss(state))
        {
            if (primitive->colors.empty())
            {
                std::visit([&](auto &value) { limitMetafileColors(value, state.colorCount); }, entry.primitive);
            }
            else
            {
                remapMetafileColors(entry.primitive, stageReplayColors(state, primitive->colors, changes[i]));
            }
        }
        state.primitives.reserve(state.primitives.size() + 1);
    }
    for (Gint i = 0; i < g_gksState.numActiveWs; ++i)
    {
        GWSState &state = *findWorkstation(g_gksState.activeWs[i]);
        if (!isWiss(state) || g_openSegment)
        {
            for (const ReplayColor &change : changes[i])
            {
                state.colorTable[change.index] = change.requested;
                state.backend->setColor(change.index, change.requested);
                if (!recordMetafile(state, MetafileItem::Color, change.index, change.requested.red,
                        change.requested.green, change.requested.blue))
                {
                    return reportError(GERROR_IO_ERROR_WHILE_WRITING_WS, GFN_INTERPRET_METAFILE_ITEM, g_errFile);
                }
            }
            retainPictureEntry(state, std::move(copies[i]));
            drawSubmittedEntry(state);
        }
    }
    return presentImmediateOutput(GFN_INTERPRET_METAFILE_ITEM);
}

template<typename Bundle>
Gint applyMetafileBundle(Gint index, const Bundle &bundle,
    Gint (*setRepresentation)(Gint wsId, Gint bundleIndex, const Bundle *value))
{
    if (index < 1 || index > maxBundleIndex || bundle.color < 0)
    {
        return invalidMetafileData();
    }
    return forActiveWorkstations([&](Gint id) {
        Bundle realized = bundle;
        realized.color = realizeColorIndex(bundle.color, findWorkstation(id)->colorCount);
        return setRepresentation(id, index, &realized);
    });
}

Gint interpretBundleItem(MetafileItem type, std::istream &data, std::size_t length)
{
    Gint index = 0;
    if (!(data >> index))
    {
        return invalidMetafileData();
    }
    switch (type)
    {
    case MetafileItem::LineRepresentation:
    {
        Glnbundl bundle{};
        return metafileFields(data, bundle.type, bundle.width, bundle.color)
            && bundle.type != 0 && std::isfinite(bundle.width) && bundle.width >= 0
            ? applyMetafileBundle(index, bundle, gsetlinerep) : invalidMetafileData();
    }
    case MetafileItem::MarkerRepresentation:
    {
        Gmkbundl bundle{};
        return metafileFields(data, bundle.type, bundle.size, bundle.color)
            && bundle.type != 0 && std::isfinite(bundle.size) && bundle.size >= 0
            ? applyMetafileBundle(index, bundle, gsetmarkerrep) : invalidMetafileData();
    }
    case MetafileItem::TextRepresentation:
    {
        Gtxbundl bundle{};
        Gint precision = 0;
        if (!metafileFields(data, bundle.fp.font, precision, bundle.expansion,
                bundle.spacing, bundle.color)
            || precision < GP_STRING || precision > GP_STROKE || bundle.fp.font == 0
            || !std::isfinite(bundle.expansion) || bundle.expansion <= 0
            || !std::isfinite(bundle.spacing))
        {
            return invalidMetafileData();
        }
        bundle.fp.prec = static_cast<Gtxprec>(precision);
        return applyMetafileBundle(index, bundle, gsettextrep);
    }
    case MetafileItem::FillRepresentation:
    {
        Gflbundl bundle{};
        Gint interior = 0;
        if (!metafileFields(data, interior, bundle.style, bundle.color)
            || interior < GHOLLOW || interior > GHATCH)
        {
            return invalidMetafileData();
        }
        bundle.interior = static_cast<Gflinter>(interior);
        return applyMetafileBundle(index, bundle, gsetfillrep);
    }
    case MetafileItem::PatternRepresentation:
    {
        const std::optional<gks::IndexedPattern> pattern = gks::readMetafilePattern(data, length);
        if (!pattern || index < 1 || index > maxPatternIndex)
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) {
            GWSState &state = *findWorkstation(id);
            if (!supportsFillInterior(*findWorkstationType(state.type), GPATTERN))
            {
                return GERROR_NONE;
            }
            std::vector<Gint> mapped = pattern->colors;
            for (Gint &color : mapped)
            {
                color = realizeColorIndex(color, state.colorCount);
            }
            const Gptbundl bundle{pattern->dimensions, mapped.data()};
            return static_cast<GError>(gsetpatrep(id, index, mapped.size(), &bundle));
        });
    }
    default: return invalidMetafileData();
    }
}

Gint interpretWorkstationItem(MetafileItem type, std::istream &data)
{
    Gint first = 0, second = 0;
    switch (type)
    {
    case MetafileItem::Clear:
        if (!metafileFields(data, first) || (first != GCONDITIONALLY && first != GALWAYS))
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) { return gclearws(id, static_cast<Gclrflag>(first)); });
    case MetafileItem::Redraw:
        return gks::metafileAtEnd(data) ? forActiveWorkstations(gredrawsegws) : invalidMetafileData();
    case MetafileItem::Update:
        if (!metafileFields(data, first) || (first != GPOSTPONE && first != GPERFORM))
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) { return gupdatews(id, static_cast<Gregen>(first)); });
    case MetafileItem::Deferral:
        if (!metafileFields(data, first, second) || first < GASAP || first > GASTI
            || (second != GSUPPRESSED && second != GALLOWED))
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) {
            return gsetdeferst(id, static_cast<Gdefmode>(first), static_cast<Girgmode>(second));
        });
    case MetafileItem::Color:
    {
        Gcobundl color{};
        if (!metafileFields(data, first, color.red, color.green, color.blue) || first < 0
            || !isColorComponent(color.red) || !isColorComponent(color.green) || !isColorComponent(color.blue))
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) {
            return first < findWorkstation(id)->colorCount ? gsetcolorrep(id, first, &color) : GERROR_NONE;
        });
    }
    case MetafileItem::PhysicalViewport:
    {
        double meters = 0;
        Gfloat width = 0;
        Gfloat height = 0;
        if (!metafileFields(data, meters, width, height) || !std::isfinite(meters)
            || meters <= 0 || !(width >= 0 && width <= 1 && height >= 0 && height <= 1)
            || std::max(width, height) != 1)
        {
            return invalidMetafileData();
        }
        Glimit window{0, std::max(0.000001f, width), 0, std::max(0.000001f, height)};
        std::vector<std::pair<Gint, Glimit>> viewports;
        const Gint validation = forActiveWorkstations([&](Gint id) {
            const GWSState &state = *findWorkstation(id);
            const WorkstationType &type = *findWorkstationType(state.type);
            const Gdspsize &size = type.description.displaySpaceSize;
            const bool hpgl = state.type == GWSTYPE_HPGL || state.type == GWSTYPE_HPGL_LOCATOR;
            if (!hpgl && size.units != GDC_METERS)
            {
                return GERROR_NONE;
            }
            const double x = hpgl ? 1 / static_cast<double>(gks::hpglMetersPerStep)
                : (type.defaultViewport.xmax - type.defaultViewport.xmin) / size.device.x;
            const double y = hpgl ? x : (type.defaultViewport.ymax - type.defaultViewport.ymin) / size.device.y;
            const Glimit &bounds = state.deviceViewport;
            const double right = bounds.xmin + meters * window.xmax * x;
            const double top = bounds.ymin + meters * window.ymax * y;
            if (!(right <= bounds.xmax && top <= bounds.ymax))
            {
                return GERROR_WS_VIEWPORT_NOT_IN_DISPLAY;
            }
            const Glimit viewport{bounds.xmin, static_cast<Gfloat>(right), bounds.ymin,
                static_cast<Gfloat>(top)};
            if (!rectIsValid(&viewport))
            {
                return GERROR_INVALID_ITEM_CONTENT_DATA;
            }
            viewports.emplace_back(id, viewport);
            return GERROR_NONE;
        });
        if (validation != GERROR_NONE)
        {
            return reportError(static_cast<GError>(validation), GFN_INTERPRET_METAFILE_ITEM, g_errFile);
        }
        for (auto &[id, viewport] : viewports)
        {
            if (const Gint error = gsetwswindow(id, &window))
            {
                return error;
            }
            if (const Gint error = gsetwsviewport(id, &viewport))
            {
                return error;
            }
            if (const Gint error = gupdatews(id, GPERFORM))
            {
                return error;
            }
        }
        return GERROR_NONE;
    }
    case MetafileItem::Window:
    case MetafileItem::Viewport:
    {
        Glimit limits{};
        if (!metafileFields(data, limits.xmin, limits.xmax, limits.ymin, limits.ymax)
            || !rectIsValid(&limits))
        {
            return invalidMetafileData();
        }
        if (type == MetafileItem::Window)
        {
            return forActiveWorkstations([&](Gint id) { return gsetwswindow(id, &limits); });
        }
        const Gint validation = forActiveWorkstations([&](Gint id) {
            const Glimit &bounds = findWorkstation(id)->deviceViewport;
            return limits.xmin < bounds.xmin || limits.xmax > bounds.xmax
                || limits.ymin < bounds.ymin || limits.ymax > bounds.ymax
                ? GERROR_INVALID_ITEM_CONTENT_DATA : GERROR_NONE;
        });
        if (validation != GERROR_NONE)
        {
            return invalidMetafileData();
        }
        return forActiveWorkstations([&](Gint id) { return gsetwsviewport(id, &limits); });
    }
    default:
        return reportError(GERROR_FUNCTION_NOT_SUPPORTED, GFN_INTERPRET_METAFILE_ITEM, g_errFile);
    }
}

Gint interpretSegmentItem(MetafileItem type, std::istream &data)
{
    Gint name = 0, value = 0;
    switch (type)
    {
    case MetafileItem::CreateSegment:
        return metafileFields(data, name) ? gcreateseg(name) : invalidMetafileData();
    case MetafileItem::CloseSegment:
        return gks::metafileAtEnd(data) ? gcloseseg() : invalidMetafileData();
    case MetafileItem::RenameSegment:
        return metafileFields(data, name, value) ? grenameseg(name, value) : invalidMetafileData();
    case MetafileItem::DeleteSegment:
        return metafileFields(data, name) ? gdelseg(name) : invalidMetafileData();
    case MetafileItem::SegmentTransform:
    {
        Gfloat matrix[2][3]{};
        return metafileFields(data, name, matrix[0][0], matrix[0][1], matrix[0][2],
                matrix[1][0], matrix[1][1], matrix[1][2])
            ? gsetsegtran(name, matrix) : invalidMetafileData();
    }
    case MetafileItem::Detectability:
        return metafileFields(data, name, value) && (value == GDETECTABLE || value == GUNDETECTABLE)
            ? gsetdet(name, static_cast<Gsegdet>(value)) : invalidMetafileData();
    case MetafileItem::Visibility:
        return metafileFields(data, name, value) && (value == GVISIBLE || value == GINVISIBLE)
            ? gsetvis(name, static_cast<Gsegvis>(value)) : invalidMetafileData();
    case MetafileItem::Highlight:
        return metafileFields(data, name, value) && (value == GNORMAL || value == GHIGHLIGHTED)
            ? gsethighlight(name, static_cast<Gseghi>(value)) : invalidMetafileData();
    case MetafileItem::Priority:
    {
        Gfloat priority = 0;
        return metafileFields(data, name, priority) ? gsetsegpri(name, priority) : invalidMetafileData();
    }
    default:
        return reportError(GERROR_FUNCTION_NOT_SUPPORTED, GFN_INTERPRET_METAFILE_ITEM, g_errFile);
    }
}
} // namespace

Gint ginterpret(const Ggksmit *item, const Gchar *data)
{
    constexpr GFunction function = GFN_INTERPRET_METAFILE_ITEM;
    if (g_inErrorHandler)
    {
        return GERROR_IN_ERROR_HANDLER;
    }
    if (g_opState == GGKCL || g_opState == GGKOP)
    {
        return reportError(GERROR_NOT_STATE_WSOP_WSAC_SGOP, function, g_errFile);
    }
    if (!item)
    {
        return reportError(GERROR_INVALID_ITEM, function, g_errFile);
    }
    if (item->length < 0)
    {
        return reportError(GERROR_INVALID_ITEM_LENGTH, function, g_errFile);
    }
    if (item->length && !data)
    {
        return invalidMetafileData();
    }
    if (item->type < 0)
    {
        return reportError(GERROR_INVALID_ITEM_TYPE, function, g_errFile);
    }
    if (item->type > 100)
    {
        return reportError(GERROR_CANT_INTERPRET_ITEM, function, g_errFile);
    }
    try
    {
        const MetafileItem type = static_cast<MetafileItem>(item->type);
        const std::string_view payload(data ? data : "", static_cast<std::size_t>(item->length));
        if (type == MetafileItem::End)
        {
            return payload.empty() ? GERROR_NONE : invalidMetafileData();
        }
        if (type >= MetafileItem::Polyline && type <= MetafileItem::CellArray)
        {
            return interpretPrimitive(type, payload);
        }
        if (type == MetafileItem::Message)
        {
            if (payload.find('\0') != std::string_view::npos)
            {
                return invalidMetafileData();
            }
            const std::string message(payload);
            return forActiveWorkstations([&](Gint id) { return gmessage(id, message.c_str()); });
        }
        std::istringstream input{std::string(payload)};
        input.imbue(std::locale::classic());
        if (type >= MetafileItem::LineRepresentation && type <= MetafileItem::PatternRepresentation)
        {
            return interpretBundleItem(type, input, payload.size());
        }
        return type >= MetafileItem::CreateSegment ? interpretSegmentItem(type, input)
            : interpretWorkstationItem(type, input);
    }
    catch (const std::bad_alloc &)
    {
        return reportError(GERROR_GKS_STORAGE_OVERFLOW, function, g_errFile);
    }
}
