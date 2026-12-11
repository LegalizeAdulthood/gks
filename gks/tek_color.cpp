#include <gks/character_terminal.h>
#include <gks/segment_motion.h>
#include <gks/hardcopy.h>
#include <gks/gdp.h>
#include <gks/resident_segment_edit.h>
#include <gks/stroke_text.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/tek.h>
#include <gks/tek4105.h>
#include <gks/tek4107.h>
#include <gks/tek4111.h>
#include <gks/tek4112.h>
#include <gks/tek4113.h>
#include <gks/tek4114.h>
#include <gks/tek4115.h>
#include <gks/tek4116.h>
#include <gks/tek_coordinates.h>
#include <gks/tek4205.h>
#include <gks/tek4207.h>
#include <gks/tek_color_open.h>
#include <gks/tek_gin.h>
#include <gks/tek_parameters.h>
#include <gks/terminal_control.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>

// WDT 252 defaults in index order. Its second entry labeled 62 is 63.
constexpr std::array<Gcobundl, gks::tek4224ColorCount> gks::tek4224Colors{{
    {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 0.0f},
    {0.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f},
    {0.2f, 0.2f, 0.2f}, {0.33f, 0.33f, 0.33f}, {0.47f, 0.47f, 0.47f},
    {0.6f, 0.6f, 0.6f}, {0.73f, 0.73f, 0.73f}, {0.87f, 0.87f, 0.87f},
    {1.0f, 1.0f, 1.0f}, {0.80f, 0.80f, 1.00f}, {0.60f, 0.60f, 1.00f},
    {0.40f, 0.40f, 1.00f}, {0.20f, 0.20f, 1.00f}, {0.00f, 0.00f, 1.00f},
    {0.00f, 0.00f, 0.80f}, {0.00f, 0.00f, 0.60f}, {0.00f, 0.00f, 0.40f},
    {0.00f, 0.00f, 0.20f}, {0.75f, 0.79f, 1.00f}, {0.50f, 0.58f, 1.00f},
    {0.25f, 0.37f, 1.00f}, {0.00f, 0.16f, 1.00f}, {0.00f, 0.12f, 0.75f},
    {0.00f, 0.08f, 0.50f}, {0.00f, 0.04f, 0.25f}, {0.75f, 0.83f, 1.00f},
    {0.50f, 0.66f, 1.00f}, {0.25f, 0.49f, 1.00f}, {0.00f, 0.32f, 1.00f},
    {0.00f, 0.24f, 0.75f}, {0.00f, 0.16f, 0.50f}, {0.00f, 0.08f, 0.25f},
    {0.75f, 0.88f, 1.00f}, {0.50f, 0.75f, 1.00f}, {0.25f, 0.62f, 1.00f},
    {0.00f, 0.50f, 1.00f}, {0.00f, 0.38f, 0.75f}, {0.00f, 0.25f, 0.50f},
    {0.00f, 0.12f, 0.25f}, {0.75f, 0.92f, 1.00f}, {0.50f, 0.84f, 1.00f},
    {0.25f, 0.76f, 1.00f}, {0.00f, 0.68f, 1.00f}, {0.00f, 0.51f, 0.75f},
    {0.00f, 0.34f, 0.50f}, {0.00f, 0.17f, 0.69f}, {0.75f, 0.96f, 1.00f},
    {0.50f, 0.92f, 1.00f}, {0.25f, 0.88f, 1.00f}, {0.00f, 0.84f, 1.00f},
    {0.00f, 0.63f, 0.75f}, {0.00f, 0.42f, 0.50f}, {0.00f, 0.21f, 0.25f},
    {0.80f, 1.00f, 1.00f}, {0.60f, 1.00f, 1.00f}, {0.40f, 1.00f, 1.00f},
    {0.20f, 1.00f, 1.00f}, {0.00f, 1.00f, 1.00f}, {0.00f, 0.80f, 0.80f},
    {0.00f, 0.60f, 0.60f}, {0.00f, 0.40f, 0.40f}, {0.00f, 0.20f, 0.20f},
    {0.75f, 1.00f, 0.92f}, {0.50f, 1.00f, 0.84f}, {0.25f, 1.00f, 0.76f},
    {0.00f, 1.00f, 0.68f}, {0.00f, 0.75f, 0.51f}, {0.00f, 0.50f, 0.34f},
    {0.00f, 0.25f, 0.17f}, {0.75f, 1.00f, 0.83f}, {0.50f, 1.00f, 0.66f},
    {0.25f, 1.00f, 0.49f}, {0.00f, 1.00f, 0.32f}, {0.00f, 0.75f, 0.24f},
    {0.00f, 0.50f, 0.16f}, {0.00f, 0.25f, 0.08f}, {0.80f, 1.00f, 0.80f},
    {0.60f, 1.00f, 0.60f}, {0.40f, 1.00f, 0.40f}, {0.20f, 1.00f, 0.20f},
    {0.00f, 1.00f, 0.00f}, {0.00f, 0.80f, 0.00f}, {0.00f, 0.60f, 0.00f},
    {0.00f, 0.40f, 0.00f}, {0.00f, 0.20f, 0.00f}, {0.79f, 1.00f, 0.75f},
    {0.58f, 1.00f, 0.50f}, {0.37f, 1.00f, 0.25f}, {0.16f, 1.00f, 0.00f},
    {0.12f, 0.75f, 0.00f}, {0.08f, 0.50f, 0.00f}, {0.04f, 0.25f, 0.00f},
    {0.83f, 1.00f, 0.75f}, {0.66f, 1.00f, 0.50f}, {0.49f, 1.00f, 0.25f},
    {0.32f, 1.00f, 0.00f}, {0.24f, 0.88f, 0.00f}, {0.16f, 0.75f, 0.00f},
    {0.08f, 0.69f, 0.00f}, {0.88f, 1.00f, 0.75f}, {0.75f, 1.00f, 0.50f},
    {0.62f, 1.00f, 0.25f}, {0.50f, 1.00f, 0.00f}, {0.37f, 0.75f, 0.00f},
    {0.25f, 0.50f, 0.00f}, {0.12f, 0.25f, 0.00f}, {0.92f, 1.00f, 0.75f},
    {0.84f, 1.00f, 0.50f}, {0.76f, 1.00f, 0.25f}, {0.68f, 1.00f, 0.00f},
    {0.51f, 0.75f, 0.00f}, {0.34f, 0.50f, 0.00f}, {0.17f, 0.25f, 0.00f},
    {0.96f, 1.00f, 0.75f}, {0.92f, 1.00f, 0.50f}, {0.88f, 1.00f, 0.25f},
    {0.84f, 1.00f, 0.00f}, {0.63f, 0.75f, 0.00f}, {0.42f, 0.50f, 0.00f},
    {0.21f, 0.25f, 0.00f}, {1.00f, 1.00f, 0.80f}, {1.00f, 1.00f, 0.60f},
    {1.00f, 1.00f, 0.40f}, {1.00f, 1.00f, 0.20f}, {1.00f, 1.00f, 0.00f},
    {0.80f, 0.80f, 0.00f}, {0.60f, 0.60f, 0.00f}, {0.40f, 0.40f, 0.00f},
    {0.20f, 0.20f, 0.00f}, {1.00f, 0.96f, 0.75f}, {1.00f, 0.92f, 0.50f},
    {1.00f, 0.88f, 0.25f}, {1.00f, 0.84f, 0.00f}, {0.75f, 0.63f, 0.00f},
    {0.50f, 0.42f, 0.00f}, {0.25f, 0.21f, 0.00f}, {1.00f, 0.92f, 0.75f},
    {1.00f, 0.84f, 0.50f}, {1.00f, 0.76f, 0.25f}, {1.00f, 0.68f, 0.00f},
    {0.75f, 0.51f, 0.00f}, {0.50f, 0.34f, 0.00f}, {0.25f, 0.17f, 0.00f},
    {1.00f, 0.88f, 0.75f}, {1.00f, 0.75f, 0.50f}, {1.00f, 0.62f, 0.25f},
    {1.00f, 0.50f, 0.00f}, {0.75f, 0.38f, 0.00f}, {0.50f, 0.25f, 0.00f},
    {0.25f, 0.12f, 0.00f}, {1.00f, 0.83f, 0.75f}, {1.00f, 0.66f, 0.50f},
    {1.00f, 0.49f, 0.25f}, {1.00f, 0.32f, 0.00f}, {0.75f, 0.24f, 0.00f},
    {0.50f, 0.16f, 0.00f}, {0.25f, 0.08f, 0.00f}, {1.00f, 0.79f, 0.75f},
    {1.00f, 0.58f, 0.50f}, {1.00f, 0.37f, 0.25f}, {1.00f, 0.16f, 0.00f},
    {0.75f, 0.12f, 0.00f}, {0.50f, 0.08f, 0.00f}, {0.25f, 0.04f, 0.00f},
    {1.00f, 0.80f, 0.80f}, {1.00f, 0.60f, 0.60f}, {1.00f, 0.40f, 0.40f},
    {1.00f, 0.20f, 0.20f}, {1.00f, 0.00f, 0.00f}, {0.80f, 0.00f, 0.00f},
    {0.60f, 0.00f, 0.00f}, {0.40f, 0.00f, 0.00f}, {0.20f, 0.00f, 0.00f},
    {1.00f, 0.75f, 0.88f}, {1.00f, 0.50f, 0.75f}, {1.00f, 0.25f, 0.62f},
    {1.00f, 0.00f, 0.50f}, {0.75f, 0.00f, 0.38f}, {0.50f, 0.00f, 0.25f},
    {0.25f, 0.00f, 0.12f}, {1.00f, 0.80f, 1.00f}, {1.00f, 0.60f, 1.00f},
    {1.00f, 0.40f, 1.00f}, {1.00f, 0.20f, 1.00f}, {1.00f, 0.00f, 1.00f},
    {0.80f, 0.00f, 0.80f}, {0.60f, 0.00f, 0.60f}, {0.40f, 0.00f, 0.40f},
    {0.20f, 0.00f, 0.20f}, {0.96f, 0.75f, 1.00f}, {0.92f, 0.62f, 1.00f},
    {0.88f, 0.53f, 1.00f}, {0.84f, 0.00f, 1.00f}, {0.63f, 0.00f, 0.75f},
    {0.42f, 0.00f, 0.50f}, {0.21f, 0.00f, 0.25f}, {0.92f, 0.75f, 1.00f},
    {0.84f, 0.50f, 1.00f}, {0.76f, 0.25f, 1.00f}, {0.68f, 0.00f, 1.00f},
    {0.51f, 0.00f, 0.75f}, {0.34f, 0.00f, 0.50f}, {0.17f, 0.00f, 0.25f},
    {0.88f, 0.75f, 1.00f}, {0.75f, 0.50f, 1.00f}, {0.62f, 0.25f, 1.00f},
    {0.50f, 0.00f, 1.00f}, {0.38f, 0.00f, 0.75f}, {0.25f, 0.00f, 0.50f},
    {0.12f, 0.00f, 0.25f}, {0.83f, 0.75f, 1.00f}, {0.66f, 0.50f, 1.00f},
    {0.49f, 0.25f, 1.00f}, {0.32f, 0.00f, 1.00f}, {0.24f, 0.00f, 0.75f},
    {0.16f, 0.00f, 0.50f}, {0.08f, 0.00f, 0.25f}, {0.79f, 0.75f, 1.00f},
    {0.58f, 0.50f, 1.00f}, {0.37f, 0.25f, 1.00f}, {0.16f, 0.00f, 1.00f},
    {0.12f, 0.00f, 0.75f}, {0.08f, 0.00f, 0.50f}, {0.04f, 0.00f, 0.25f},
    {0.85f, 0.85f, 0.90f}, {0.70f, 0.70f, 0.80f}, {0.55f, 0.55f, 0.70f},
    {0.40f, 0.40f, 0.60f}, {0.25f, 0.25f, 0.50f}, {0.10f, 0.10f, 0.40f},
    {0.67f, 0.33f, 0.67f}, {0.33f, 0.33f, 0.67f}, {0.33f, 0.67f, 0.33f},
    {0.33f, 0.67f, 0.33f}, {0.67f, 0.67f, 0.33f}, {0.67f, 0.33f, 0.33f},
    {0.75f, 0.75f, 0.75f}, {0.50f, 0.50f, 0.50f}, {0.25f, 0.25f, 0.25f},
    {0.13f, 0.14f, 0.11f}, {0.94f, 0.88f, 0.81f}, {0.88f, 0.75f, 0.62f},
    {0.82f, 0.62f, 0.43f}, {0.76f, 0.50f, 0.24f}, {0.57f, 0.38f, 0.18f},
    {0.38f, 0.25f, 0.12f}, {0.19f, 0.12f, 0.06f}, {0.88f, 0.72f, 0.65f},
    {0.76f, 0.44f, 0.30f},
}};

constexpr std::array<Gcobundl, gks::tek4224ColorCount> gks::tek4225Colors = [] {
    std::array<Gcobundl, gks::tek4224ColorCount> colors = gks::tek4224Colors;
    // WDT 254 differs from WDT 252 at these seven entries.
    colors[52] = {0.00f, 0.17f, 0.25f};
    colors[103] = {0.24f, 0.75f, 0.00f};
    colors[104] = {0.16f, 0.50f, 0.00f};
    colors[105] = {0.08f, 0.25f, 0.00f};
    colors[197] = {0.92f, 0.50f, 1.00f};
    colors[198] = {0.88f, 0.25f, 1.00f};
    colors[239] = {0.33f, 0.67f, 0.67f};
    return colors;
}();

constexpr std::array<Gcobundl, 16> gks::tek4235Colors = [] {
    std::array<Gcobundl, 16> colors{};
    for (std::size_t index = 0; index < colors.size(); ++index)
    {
        colors[index] = gks::tek4225Colors[index];
    }
    return colors;
}();

constexpr std::array<Gcobundl, gks::tek4237ColorCount> gks::tek4237Colors = [] {
    // WDT 255 extends WDT 254 by one entry. GKS initializes the rest to black.
    std::array<Gcobundl, gks::tek4237ColorCount> colors{};
    for (std::size_t index = 0; index < gks::tek4225Colors.size(); ++index)
    {
        colors[index] = gks::tek4225Colors[index];
    }
    colors[256] = {0.38f, 0.22f, 0.15f};
    return colors;
}();

namespace
{
using gks::appendTekInteger;

void appendSegmentReal(double value, std::string &output)
{
    const double integer = std::round(value);
    if (std::abs(value - integer) < 1e-10)
    {
        appendTekInteger(static_cast<int>(integer), output);
        appendTekInteger(0, output);
        return;
    }

    int exponent = 0;
    const double fraction = std::frexp(value, &exponent);
    int mantissa = static_cast<int>(std::lround(std::ldexp(fraction, 15)));
    exponent -= 15;
    while (mantissa % 2 == 0)
    {
        mantissa /= 2;
        ++exponent;
    }
    appendTekInteger(mantissa, output);
    appendTekInteger(exponent, output);
}

struct ColorCoordinates
{
    int first;
    int second;
    int third;
};

ColorCoordinates toTektronixHls(const Gcobundl &color)
{
    const double red = color.red;
    const double green = color.green;
    const double blue = color.blue;
    const double max = std::max({red, green, blue});
    const double min = std::min({red, green, blue});
    const double chroma = max - min;
    const double lightness = (max + min) / 2.0;
    const int lightnessPercent = static_cast<int>(std::lround(lightness * 100.0));
    if (chroma == 0.0)
    {
        return {0, lightnessPercent, 0};
    }

    // The Tektronix hue wheel starts at blue, then red and green.
    double sector = 0.0;
    if (max == blue)
    {
        sector = (red - green) / chroma;
    }
    else if (max == red)
    {
        sector = 2.0 + (green - blue) / chroma;
    }
    else
    {
        sector = 4.0 + (blue - red) / chroma;
    }
    const int hue = (static_cast<int>(std::lround(sector * 60.0)) + 360) % 360;
    const double saturation = chroma / (2.0 * std::min(lightness, 1.0 - lightness));
    return {hue, lightnessPercent, static_cast<int>(std::lround(saturation * 100.0))};
}

ColorCoordinates toTektronixRgb(const Gcobundl &color)
{
    return {
        static_cast<int>(std::lround(color.red * 100.0)),
        static_cast<int>(std::lround(color.green * 100.0)),
        static_cast<int>(std::lround(color.blue * 100.0))
    };
}

ColorCoordinates toTek4115MachineRgb(const Gcobundl &color)
{
    return {
        static_cast<Gint>(std::lround(color.red * 255.0)),
        static_cast<Gint>(std::lround(color.green * 255.0)),
        static_cast<Gint>(std::lround(color.blue * 255.0))
    };
}

Gint fourBitRgbLevel(Gfloat value)
{
    return static_cast<Gint>(std::lround(value * 15));
}

ColorCoordinates toTek4111MachineRgb(const Gcobundl &color)
{
    // Repeat each 4-bit channel across the 8-bit Machine RGB parameter.
    return {17 * fourBitRgbLevel(color.red), 17 * fourBitRgbLevel(color.green),
        17 * fourBitRgbLevel(color.blue)};
}

ColorCoordinates toTek4113Rgb(const Gcobundl &color)
{
    return toTektronixRgb(gks::realizeTek4113Color(color));
}

Gint tek4112Gray(const Gcobundl &color)
{
    // The 4112 column of Figure 4-22 gives the input ranges for its gray inks.
    constexpr std::array<Gint, 15> minimums{0, 7, 14, 21, 27, 34, 41, 48,
        54, 61, 68, 75, 81, 88, 95};
    const Gint percent = static_cast<Gint>(std::lround(
        100 * (0.30 * color.red + 0.59 * color.green + 0.11 * color.blue)));
    const auto upper = std::upper_bound(minimums.begin(), minimums.end(), percent);
    if (upper == minimums.end())
    {
        return 100;
    }
    return upper == minimums.begin() + 1 ? 0 : (*(upper - 1) + *upper - 1) / 2;
}

ColorCoordinates toTek4112Gray(const Gcobundl &color)
{
    const Gint gray = tek4112Gray(color);
    return {gray, gray, gray};
}

struct TekColorProfile
{
    Gint width;
    Gint height;
    const Gcobundl *initialPalette;
    Gint colorCount;
    std::string_view initializeSurface;
    std::string_view setup;
    std::string_view restore;
    ColorCoordinates (*encodeColor)(const Gcobundl &color);
    Gint graphicGlyphWidth;
    Gint graphicGlyphHeight;
    std::string_view graphicTextSetup;
    Gint paletteSurface = 1;
    Gint dashedLineStyle = 3;
    Gint maxLineWidth = 1;
    std::size_t segmentMemoryBytes = 0;
    bool nativeCurves = false;
    bool nativeCurvePatterns = false;
    Gpoint normalizedViewport{};
    bool ginBypassConfigurable = false;
    bool escapeCoordinateDel = false;
    bool sizedGraphicText = false;
    bool nativeRasterCells = false;
    bool grayPalette = false;
    Gint graphicsPlanes = 0;
    Gint dialogPlanes = 0;
    bool markerNeedsOverstrike = false;
    std::string_view panelSetup{};
    bool savePixelRuns = false;
    Gint renewView = -1;
    std::string_view recoveryPrefix = "\x1f\x1f";
    std::string_view preservedRecoveryPrefix = "\x1f\x1f";
    std::string_view preservedPaletteMode{};
    std::string_view backgroundColorCommand{};
    std::string_view dialogSetup{};
    bool storageDisplay = false;
    bool queryResidentMemory = false;
    bool printableAsciiGraphtext = false;
    bool selectableCoordinateMode = false;
    bool graphTextPathSelectable = true;
    bool extendedPixelRuns = false;
    bool verifyPreservedSurface = false;
    gks::TekGinReport ginReport = gks::TekGinReport::Legacy;
    bool nativeRubberBand = false;
    bool ginPickFormatConfigurable = false;
    bool segmentHighlighting = false;
    bool segmentCopy = false;
    bool rasterPresets = false;
    bool extendedGraphtext = false;
    bool nativeCellRuns = false;
    Gint rasterCopierLimit = -1;
    bool videoHardcopy = false;
    bool colorHardcopyOption09 = false;
    bool standardColorHardcopy = false;
    Gint nativeViewCount = 0;
    bool advancedGin = false;
    bool compositeGinSpeed = false;
};

constexpr TekColorProfile tek4105 = [] {
    TekColorProfile profile{
        gks::tek4105Width, gks::tek4105Height, gks::tek4105Colors.data(), gks::tek4105ColorCount,
        "", "", "", toTektronixHls, 5, 7, {}
    };
    profile.rasterPresets = true;
    profile.rasterCopierLimit = 4;
    return profile;
}();

constexpr TekColorProfile tek4107 = [] {
    TekColorProfile profile{
        gks::tek4107Width, gks::tek4107Height, gks::tek4107Colors.data(), gks::tek4107ColorCount,
        "\x1bRD14", "\x1bTM111", "", toTektronixRgb, 7, 9, "\x1bMQ1\x1bMG1", -1, 7, 1, 256 * 1024, true
    };
    profile.nativeRubberBand = true;
    profile.rasterPresets = true;
    profile.rasterCopierLimit = 2;
    profile.advancedGin = true;
    return profile;
}();

constexpr TekColorProfile tek4111 = [] {
    TekColorProfile profile = tek4107;
    profile.advancedGin = false;
    profile.rasterCopierLimit = -1;
    profile.videoHardcopy = true;
    profile.standardColorHardcopy = true;
    profile.width = gks::tek4111Width;
    profile.height = gks::tek4111Height;
    profile.setup = "\x1bTM411\x1bRC1";
    profile.encodeColor = toTek4111MachineRgb;
    profile.graphicTextSetup = "\x1bMQ2\x1bMF0";
    profile.sizedGraphicText = true;
    profile.nativeRasterCells = true;
    profile.paletteSurface = 1;
    profile.preservedPaletteMode = "\x1bTM400";
    // Keep the smaller color-family wire budget within the 4111 display list.
    profile.segmentMemoryBytes = 256 * 1024;
    profile.nativeCurves = false;
    // SET VIEWPORT scales normalized screen coordinates by 5/16.
    profile.normalizedViewport = {3274.0f, 2455.0f};
    profile.ginBypassConfigurable = true;
    profile.escapeCoordinateDel = true;
    return profile;
}();

constexpr TekColorProfile tek4112 = [] {
    TekColorProfile profile{gks::tek4112Width, gks::tek4112Height, gks::tek4112Colors.data(),
        static_cast<Gint>(gks::tek4112Colors.size()), "", "\x1bRC1", "",
        toTek4112Gray, 7, 9, {}};
    profile.normalizedViewport = {4095.0f, 3071.0f};
    profile.escapeCoordinateDel = true;
    profile.grayPalette = true;
    profile.videoHardcopy = true;
    profile.nativeRubberBand = true;
    profile.segmentHighlighting = true;
    profile.backgroundColorCommand = "\x1bRB";
    profile.graphicsPlanes = gks::tek4112GraphicsPlanes;
    profile.dialogPlanes = gks::tek4112DialogPlanes;
    profile.ginBypassConfigurable = true;
    profile.dashedLineStyle = 4;
    profile.rasterPresets = true;
    profile.markerNeedsOverstrike = true;
    profile.nativeRasterCells = true;
    profile.savePixelRuns = true;
    // Leave room for compiled definitions and other uses of the base 32 KiB RAM.
    profile.segmentMemoryBytes = 8 * 1024;
    profile.renewView = 1;
    profile.recoveryPrefix = "\x1bKC\x1bNE0";
    profile.graphicTextSetup = "\x1bMQ2\x1bMF0";
    profile.sizedGraphicText = true;
    profile.panelSetup = "\x1bMS013";
    return profile;
}();

template<std::size_t Count>
constexpr TekColorProfile makeTek4113Profile(const std::array<Gcobundl, Count> &palette,
    Gint installedPlanes)
{
    TekColorProfile profile = tek4112;
    profile.width = gks::tek4113Width;
    profile.height = gks::tek4113Height;
    profile.initialPalette = palette.data();
    profile.colorCount = static_cast<Gint>(Count);
    profile.setup = "\x1bTM111\x1bRC1";
    profile.encodeColor = toTek4113Rgb;
    profile.grayPalette = false;
    profile.colorHardcopyOption09 = true;
    profile.printableAsciiGraphtext = true;
    profile.preservedPaletteMode = "\x1bTM100";
    profile.backgroundColorCommand = "\x1bTB";
    profile.dialogSetup = "\x1bLI100";
    profile.dialogPlanes = gks::tek4113DialogPlanes;
    profile.graphicsPlanes = installedPlanes - profile.dialogPlanes;
    return profile;
}

constexpr TekColorProfile tek4113 = makeTek4113Profile(gks::tek4113Colors, gks::tek4113InstalledPlanes);
constexpr TekColorProfile tek4113Option21 = makeTek4113Profile(gks::tek4113Option21Colors,
    gks::tek4113Option21InstalledPlanes);

constexpr std::array<Gcobundl, 2> tek4110StorageColors{{{0, 0, 0}, {1, 1, 1}}};

constexpr TekColorProfile makeTek4110StorageProfile(Gint width, Gint height,
    std::size_t refreshBudgetBytes)
{
    TekColorProfile profile{width, height, tek4110StorageColors.data(),
        static_cast<Gint>(tek4110StorageColors.size()), "", "", "", nullptr, 40, 60, "\x1bMQ2\x1bMF0"};
    profile.storageDisplay = true;
    profile.nativeRubberBand = true;
    profile.segmentHighlighting = true;
    profile.dashedLineStyle = 4;
    profile.maxLineWidth = 2;
    profile.ginBypassConfigurable = true;
    profile.segmentMemoryBytes = refreshBudgetBytes;
    profile.sizedGraphicText = true;
    profile.printableAsciiGraphtext = true;
    profile.escapeCoordinateDel = true;
    profile.recoveryPrefix = "\x1bKC";
    return profile;
}

// Keep a conservative wire budget for the refreshed picture.
constexpr std::size_t tek4110StorageRefreshBudgetBytes = 8 * 1024;
constexpr TekColorProfile tek4114 = makeTek4110StorageProfile(
    gks::tek4114Width, gks::tek4114Height, tek4110StorageRefreshBudgetBytes);
constexpr TekColorProfile tek4116 = [] {
    TekColorProfile profile = makeTek4110StorageProfile(
        gks::tek4116Width, gks::tek4116Height, tek4110StorageRefreshBudgetBytes);
    profile.queryResidentMemory = true;
    profile.ginReport = gks::TekGinReport::NativeLocator;
    profile.preservedRecoveryPrefix = "\x1bKC";
    return profile;
}();

template<std::size_t Count>
constexpr TekColorProfile makeTek4115Profile(const std::array<Gcobundl, Count> &palette,
    Gint planes)
{
    TekColorProfile profile = tek4113;
    profile.width = gks::tek4115Width;
    profile.height = gks::tek4115Height;
    profile.initialPalette = palette.data();
    profile.colorCount = static_cast<Gint>(Count);
    profile.setup = "\x1bTM411\x1bRC1\x1bSM\"1\x1bRF2";
    profile.preservedPaletteMode = "\x1bTM400";
    profile.selectableCoordinateMode = true;
    profile.encodeColor = toTek4115MachineRgb;
    profile.normalizedViewport = {4095.0f, 3276.0f};
    profile.graphicsPlanes = planes;
    profile.dialogPlanes = 0;
    profile.dialogSetup = "\x1bLS1\x1bLI100\x1bLM0";
    profile.nativeRasterCells = true;
    profile.savePixelRuns = true;
    profile.extendedPixelRuns = true;
    profile.preservedRecoveryPrefix = "\x1bKC";
    profile.graphTextPathSelectable = false;
    // Leave room for compiled definitions and the terminal's other consumers.
    profile.segmentMemoryBytes = 8 * 1024;
    return profile;
}

constexpr TekColorProfile tek4115 = makeTek4115Profile(gks::tek4115Colors, gks::tek4115Planes);
constexpr TekColorProfile tek4115Option22 = makeTek4115Profile(gks::tek4115Option22Colors,
    gks::tek4115Option22Planes);
constexpr TekColorProfile tek4115Option23 = makeTek4115Profile(gks::tek4115Option23Colors,
    gks::tek4115Option23Planes);

constexpr TekColorProfile tek4205 = [] {
    TekColorProfile profile{
        gks::tek4205Width, gks::tek4205Height, gks::tek4205Colors.data(), gks::tek4205ColorCount,
        // Give view 1 a four-bit surface and select RGB with opaque overlay.
        "\x1bRD14", "\x1bRC1\x1bTM110", "\x1bTM311", toTektronixRgb, 7, 9,
        "\x1bMQ1\x1bMG1", 1, 3, 1, 128 * 1024, true, true
    };
    profile.nativeRubberBand = true;
    profile.ginPickFormatConfigurable = true;
    profile.segmentHighlighting = true;
    profile.segmentCopy = true;
    profile.rasterPresets = true;
    profile.rasterCopierLimit = 4;
    profile.extendedGraphtext = true;
    profile.nativeCellRuns = true;
    profile.advancedGin = true;
    profile.compositeGinSpeed = true;
    return profile;
}();

constexpr TekColorProfile withSegmentMemory(TekColorProfile profile, std::size_t bytes)
{
    profile.segmentMemoryBytes = bytes;
    return profile;
}

constexpr TekColorProfile tek4207 = [] {
    TekColorProfile profile = withSegmentMemory(tek4205, 256 * 1024);
    profile.rasterCopierLimit = 6;
    profile.nativeViewCount = 64;
    profile.width = gks::tek4207Width;
    profile.height = gks::tek4207Height;
    return profile;
}();

constexpr TekColorProfile tek4208 = withSegmentMemory(tek4207, 512 * 1024);
// The 4209 shares Starlink's 4207/4208 command profile. Use the 4207 budget.
constexpr TekColorProfile tek4209 = withSegmentMemory(tek4207, 256 * 1024);

constexpr TekColorProfile tek4224 = [] {
    // The 4220 catalog allocates 3 MiB to the standard display list.
    TekColorProfile profile = withSegmentMemory(tek4207, 3 * 1024 * 1024);
    profile.nativeRubberBand = false;
    profile.segmentHighlighting = false;
    profile.segmentCopy = false;
    profile.rasterPresets = false;
    profile.extendedGraphtext = false;
    profile.nativeCellRuns = false;
    profile.nativeViewCount = 0;
    profile.advancedGin = false;
    profile.width = gks::tek4224Width;
    profile.height = gks::tek4224Height;
    profile.initializeSurface = "\x1bRD18";
    profile.preservedPaletteMode = "\x1bTM100";
    profile.verifyPreservedSurface = true;
    profile.initialPalette = gks::tek4224Colors.data();
    profile.colorCount = gks::tek4224ColorCount;
    profile.maxLineWidth = gks::tek4224MaxLineWidth;
    return profile;
}();

constexpr TekColorProfile tek4225 = [] {
    TekColorProfile profile = tek4224;
    profile.width = gks::tek4225Width;
    profile.height = gks::tek4225Height;
    profile.initialPalette = gks::tek4225Colors.data();
    profile.maxLineWidth = gks::tek4225MaxLineWidth;
    return profile;
}();

constexpr TekColorProfile tek4235 = [] {
    TekColorProfile profile = tek4225;
    profile.initializeSurface = "\x1bRD14";
    profile.initialPalette = gks::tek4235Colors.data();
    profile.colorCount = static_cast<Gint>(gks::tek4235Colors.size());
    return profile;
}();

constexpr TekColorProfile tek4237 = [] {
    TekColorProfile profile = tek4225;
    profile.initializeSurface = "\x1bRD1<";
    profile.initialPalette = gks::tek4237Colors.data();
    profile.colorCount = gks::tek4237ColorCount;
    return profile;
}();

constexpr TekColorProfile tek4235EightPlane = tek4225;
constexpr TekColorProfile tek4236 = tek4225;
constexpr TekColorProfile tek4237EightPlane = tek4225;

struct GraphicTextLayout
{
    Gpoint origin;
    Gpoint base;
    Gpoint up;
    Gint height;
    Gint pitch;
    Gint spacing;
    Gint rotation;
    Gint strokeFont;
    Gint slant;
    Gextent extent;

    Gpoint at(Gfloat x, Gfloat y) const
    {
        return {origin.x + x * base.x + y * up.x, origin.y + x * base.y + y * up.y};
    }
};

constexpr Gint downloadedFontNumber = 30000;

bool inside(const Gpoint &point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

constexpr Gpoint graphicTextDirections[]{{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
constexpr Gfloat graphicTextTolerance = 0.0001f;

struct GraphicTextDirection
{
    Gpoint base;
    Gint degrees;
};

std::optional<GraphicTextDirection> graphicTextDirection(const gks::Text &text, Gfloat scale,
    Gint height, Gint angleStep)
{
    if (!std::isfinite(text.base.x) || !std::isfinite(text.base.y))
    {
        return std::nullopt;
    }

    const double radiansPerDegree = std::acos(-1.0) / 180.0;
    const Gint steps = static_cast<Gint>(std::lround(
        std::atan2(text.base.y, text.base.x) / (angleStep * radiansPerDegree)));
    const Gint degrees = (steps * angleStep + 360) % 360;
    const double radians = degrees * radiansPerDegree;
    const Gpoint base = degrees % 90 == 0 ? graphicTextDirections[degrees / 90]
        : Gpoint{static_cast<Gfloat>(std::cos(radians)), static_cast<Gfloat>(std::sin(radians))};
    const Gpoint up{-base.y, base.x};
    if (std::abs(text.base.x * scale - base.x * height) <= graphicTextTolerance
        && std::abs(text.base.y * scale - base.y * height) <= graphicTextTolerance
        && std::abs(text.up.x * scale - up.x * height) <= graphicTextTolerance
        && std::abs(text.up.y * scale - up.y * height) <= graphicTextTolerance)
    {
        return GraphicTextDirection{base, degrees};
    }
    return std::nullopt;
}

std::optional<GraphicTextLayout> realizeGraphicText(const gks::Text &text,
    const Gtran &transform, const TekColorProfile &profile)
{
    const bool ukStroke = profile.extendedGraphtext && text.font.prec == GP_STROKE
        && (text.font.font == GTXF_TEK_UK || text.font.font == GTXF_TEK_UK_SLANTED);
    const Gint slant = ukStroke && text.font.font == GTXF_TEK_UK_SLANTED ? 30 : 0;
    // Use only glyphs covered by the profile's documented native metrics.
    if ((!ukStroke && (text.font.font != 1 || text.font.prec != GP_STRING))
        || text.expansion != 1 || text.spacing != 0 || text.path != GTP_RIGHT
        || text.string.empty() || text.string.size() > static_cast<std::size_t>(profile.width)
        || !std::all_of(text.string.begin(), text.string.end(),
            [&profile, ukStroke](unsigned char character)
            {
                if (ukStroke && character == '#')
                {
                    return true;
                }
                if (profile.printableAsciiGraphtext && !ukStroke)
                {
                    return character >= ' ' && character <= '~';
                }
                return character == ' ' || (character >= 'A' && character <= 'Z');
            }))
    {
        return std::nullopt;
    }

    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat requested = std::hypot(text.up.x, text.up.y) * scale;
    const Gint unitHeight = profile.graphicGlyphHeight;
    const bool scalable = profile.storageDisplay || ukStroke;
    const Gint heightStep = scalable ? 1 : unitHeight;
    const Gint maxHeight = scalable ? profile.height - 1 : 3 * unitHeight;
    if (!(requested >= heightStep - graphicTextTolerance
        && requested <= maxHeight + graphicTextTolerance))
    {
        return std::nullopt;
    }
    const Gint multiple = static_cast<Gint>(std::lround(requested / heightStep));
    const Gint height = multiple * heightStep;
    if (std::abs(requested - height) > graphicTextTolerance)
    {
        return std::nullopt;
    }

    const std::optional<GraphicTextDirection> direction =
        graphicTextDirection(text, scale, height, scalable ? 1 : 90);
    if (!direction)
    {
        return std::nullopt;
    }

    const Gpoint base = direction->base;
    const Gfloat shear = slant ? 0.577350269f : 0.0f;
    const Gpoint up{-base.y + shear * base.x, base.x + shear * base.y};
    Gint width = profile.graphicGlyphWidth * multiple;
    Gint spacing = multiple;
    if (ukStroke)
    {
        width = std::max(1, static_cast<Gint>(std::lround(39.0 * height / 59.0)));
        spacing = static_cast<Gint>(std::lround(12.0 * height / 59.0));
    }
    else if (profile.storageDisplay)
    {
        width = std::max(1, static_cast<Gint>(
            std::lround(static_cast<double>(height) * profile.graphicGlyphWidth / unitHeight)));
        spacing = static_cast<Gint>(std::lround(16.0 * height / unitHeight));
    }
    const Gint pitch = width + spacing;
    const Gint advance = pitch * static_cast<Gint>(text.string.size());
    const Gint right = advance - spacing;
    const Gfloat shiftX = text.alignment.hor == GAH_CENTER ? advance / 2.0f
        : text.alignment.hor == GAH_RIGHT ? static_cast<Gfloat>(advance) : 0.0f;
    Gfloat shiftY = 0;
    switch (text.alignment.ver)
    {
    case GAV_TOP:
    case GAV_CAP: shiftY = static_cast<Gfloat>(height); break;
    case GAV_HALF: shiftY = height / 2.0f; break;
    default: break;
    }
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{
        std::round(anchor.x - base.x * shiftX - up.x * shiftY),
        std::round(anchor.y - base.y * shiftX - up.y * shiftY)
    };
    GraphicTextLayout layout{origin, base, up, height, pitch, spacing, direction->degrees,
        ukStroke ? 3 : -1, slant, {}};
    const Gpoint corners[]{origin, layout.at(static_cast<Gfloat>(right), 0),
        layout.at(static_cast<Gfloat>(right), static_cast<Gfloat>(height)),
        layout.at(0, static_cast<Gfloat>(height))};
    const Glimit raster{0, static_cast<Gfloat>(profile.width - 1),
        0, static_cast<Gfloat>(profile.height - 1)};
    Gpoint ndc[4]{};
    const auto fromDevice = [&](const Gpoint &point) -> Gpoint
    {
        return {transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };
    for (int i = 0; i < 4; ++i)
    {
        ndc[i] = fromDevice(corners[i]);
        if (!inside(corners[i], raster) || !inside(ndc[i], transform.w)
            || (text.clip && !inside(ndc[i], *text.clip)))
        {
            return std::nullopt;
        }
    }
    const Gfloat concatX = shiftX == 0 ? static_cast<Gfloat>(advance) : shiftX;
    layout.extent = {fromDevice(layout.at(concatX, shiftY)),
        ndc[0], ndc[1], ndc[2], ndc[3]};
    return layout;
}

std::optional<GraphicTextLayout> realizeDownloadedGraphicText(const gks::Text &text,
    const Gtran &transform, const TekColorProfile &profile)
{
    if (text.font.font != GTXF_TEK_DOWNLOADED || text.font.prec != GP_STROKE
        || text.string != "A" || text.path != GTP_RIGHT || text.expansion != 1 || text.spacing != 0
        || (text.alignment.hor != GAH_LEFT && text.alignment.hor != GAH_NORMAL)
        || (text.alignment.ver != GAV_BASE && text.alignment.ver != GAV_NORMAL)
        || text.base.y != 0 || text.up.x != 0 || text.base.x != text.up.y)
    {
        return std::nullopt;
    }
    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat height = text.up.y * scale;
    const Gpoint origin = gks::mapWorkstationPoint(text.anchor, transform, scale);
    if (!(height >= 1 && height < profile.height) || std::abs(std::round(height) - height) > graphicTextTolerance
        || std::round(origin.x) != origin.x || std::round(origin.y) != origin.y)
    {
        return std::nullopt;
    }

    const Gextent extent = gks::strokeTextExtent(text);
    const Glimit raster{0, static_cast<Gfloat>(profile.width - 1),
        0, static_cast<Gfloat>(profile.height - 1)};
    const Gpoint corners[]{extent.corner_1, extent.corner_2, extent.corner_3, extent.corner_4};
    for (const Gpoint &corner : corners)
    {
        if (!inside(gks::mapWorkstationPoint(corner, transform, scale), raster)
            || !inside(corner, transform.w) || (text.clip && !inside(corner, *text.clip)))
        {
            return std::nullopt;
        }
    }
    const Gint width = std::max(1, static_cast<Gint>(
        std::lround((extent.concat.x - text.anchor.x) * scale)));
    return GraphicTextLayout{origin, {1, 0}, {0, 1}, static_cast<Gint>(std::lround(height)), width,
        0, 0, downloadedFontNumber, 0, extent};
}

Glimit panelBounds(const std::optional<Glimit> &clip, const Glimit &window)
{
    if (!clip)
    {
        return window;
    }
    return {std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
        std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)};
}

struct MappedCellPanel
{
    Gpoint lower;
    Gpoint upper;
};

std::optional<MappedCellPanel> mapCellPanel(const Grect &cell, const Glimit &bounds,
    const Gtran &transform, Gfloat scale)
{
    const auto [minX, maxX] = std::minmax(cell.ul.x, cell.lr.x);
    const auto [minY, maxY] = std::minmax(cell.ul.y, cell.lr.y);
    const Gpoint lower{std::max(minX, bounds.xmin), std::max(minY, bounds.ymin)};
    const Gpoint upper{std::min(maxX, bounds.xmax), std::min(maxY, bounds.ymax)};
    if (lower.x >= upper.x || lower.y >= upper.y)
    {
        return std::nullopt;
    }

    const Gpoint first = gks::mapWorkstationPoint(lower, transform, scale);
    const Gpoint last = gks::mapWorkstationPoint(upper, transform, scale);
    if (std::lround(first.x) == std::lround(last.x)
        || std::lround(first.y) == std::lround(last.y))
    {
        return std::nullopt;
    }
    return MappedCellPanel{first, last};
}

constexpr Gint cellRunColorCount = 1 << 4;

struct PixelCellRun
{
    Gint y;
    Gint left;
    Gint right;
    Gint color;
};

std::optional<PixelCellRun> pixelCellRun(const MappedCellPanel &cell, Gint color,
    const TekColorProfile &profile)
{
    const Gpoint &first = cell.lower;
    const Gpoint &last = cell.upper;
    if (first.x < 0 || first.y < 0 || last.x > profile.width || last.y > profile.height
        || std::round(first.x) != first.x || std::round(last.x) != last.x
        || std::round(first.y) != first.y || last.y - first.y != 1
        || color < 0 || color >= profile.colorCount || color >= cellRunColorCount)
    {
        return std::nullopt;
    }
    return PixelCellRun{static_cast<Gint>(first.y), static_cast<Gint>(first.x),
        static_cast<Gint>(last.x), color};
}

Gint tekLineStyle(Gint lineType, const TekColorProfile &profile)
{
    switch (lineType)
    {
    case GLN_DOTTED: return 1;
    case GLN_DASHDOT: return 2;
    case GLN_DASHED: return profile.dashedLineStyle;
    case GLN_TEK_PRESET_3:
    case GLN_TEK_PRESET_4:
    case GLN_TEK_PRESET_5:
    case GLN_TEK_PRESET_6:
    case GLN_TEK_PRESET_7:
        return profile.rasterPresets ? GLN_TEK_PRESET_3 + 3 - lineType : 0;
    default: return 0;
    }
}

Gint ginDeviceCode(gks::TekGinDevice device)
{
    switch (device)
    {
    case gks::TekGinDevice::Tablet0: return 8;
    case gks::TekGinDevice::Tablet1: return 16;
    case gks::TekGinDevice::Mouse: return 64;
    default: return 0;
    }
}

bool samePoint(Gipoint a, Gipoint b)
{
    return a.x == b.x && a.y == b.y;
}

bool validViewBounds(Gipoint lower, Gipoint upper, Gipoint limit)
{
    return lower.x >= 0 && lower.y >= 0 && lower.x < upper.x && lower.y < upper.y
        && upper.x <= limit.x && upper.y <= limit.y;
}

class TekColorProtocol : public gks::TerminalProtocol, public gks::TerminalHardcopy,
    public gks::SegmentMotionDevice
{
public:
    TekColorProtocol(const TekColorProfile &profile, bool interactive, bool extendedCoordinates,
        std::optional<gks::TekGinDevice> ginDevice)
        : profile(profile), interactive(interactive), extendedCoordinates(extendedCoordinates),
          ginDevice(ginDevice),
          palette(profile.initialPalette, profile.initialPalette + profile.colorCount),
          residentBudget(profile.segmentMemoryBytes),
          raster(profile.storageDisplay ? 0 : profile.width, profile.storageDisplay ? 0 : profile.height)
    {
    }

    GError validateCopy([[maybe_unused]] const gks::TerminalByteSink &sink,
        const Ghardcopy &request) const override
    {
        if (profile.videoHardcopy || profile.storageDisplay)
        {
            return validate4110Copy(request);
        }
        if (request.unit < 0 || request.unit > profile.rasterCopierLimit)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const bool color = request.unit == 1 || request.unit == 2;
        if (request.destination != (color ? GHC_COLOR_COPIER : GHC_PRINTER)
            || (request.unit == 0 && request.options != GHC_DIALOG_ONLY))
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (request.dimensions.x != 0 || request.copies != 1
            || request.paperOffset.x != 0 || request.paperOffset.y != 0
            || (request.options != 0 && request.options != GHC_POSITIVE
                && request.options != GHC_DIALOG_ONLY))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        return GERROR_NONE;
    }

    GError copyPicture(gks::TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, [[maybe_unused]] std::string &queuedInput) override
    {
        std::string commands;
        const std::optional<Gint> copierInterface = copyInterface(request);
        if (copierInterface && selectedCopier != copierInterface)
        {
            commands.append("\x1bQD");
            appendTekInteger(*copierInterface, commands);
        }
        commands.append("\x1bKH");
        appendTekInteger(copyMode(request), commands);
        if (!gks::writeTerminalBytes(sink, commands))
        {
            selectedCopier.reset();
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        selectedCopier = copierInterface;
        result.completion = GHC_SUBMITTED;
        result.pictureChanged = profile.storageDisplay && request.options == GHC_INCLUDE_REFRESH;
        return GERROR_NONE;
    }

    GError validate4110Copy(const Ghardcopy &request) const
    {
        if (request.dimensions.x != 0 || request.copies != 1
            || request.paperOffset.x != 0 || request.paperOffset.y != 0 || request.unit != 0)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (profile.storageDisplay)
        {
            if (request.destination != GHC_STORAGE_COPIER)
            {
                return GERROR_ESCAPE_NOT_SUPPORTED;
            }
            return request.options == GHC_STORAGE_ONLY || request.options == GHC_INCLUDE_REFRESH
                ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
        }
        const bool option09 = request.options & GHC_TEK_OPTION_09;
        if ((option09 && !profile.colorHardcopyOption09)
            || (request.destination != GHC_VIDEO_COPIER
                && !((option09 || profile.standardColorHardcopy)
                    && request.destination == GHC_COLOR_COPIER)))
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        return (request.options & ~(GHC_POSITIVE | GHC_TEK_OPTION_09)) == 0
            ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
    }

    std::optional<Gint> copyInterface(const Ghardcopy &request) const
    {
        if (profile.rasterCopierLimit >= 0)
        {
            return request.unit;
        }
        if (profile.standardColorHardcopy || (profile.colorHardcopyOption09
            && ((request.options & GHC_TEK_OPTION_09) || selectedCopier)))
        {
            return request.destination == GHC_COLOR_COPIER ? 1 : 0;
        }
        return std::nullopt;
    }

    Gint copyMode(const Ghardcopy &request) const
    {
        if (profile.storageDisplay)
        {
            return request.options == GHC_STORAGE_ONLY ? 1 : 0;
        }
        if (request.options & GHC_DIALOG_ONLY)
        {
            return 3;
        }
        return request.options & GHC_POSITIVE ? 2 : 0;
    }

    GError writeGinControls(const Gtekgincontrols &controls, std::string &output) const
    {
        if (!profile.advancedGin || extendedCoordinates || preserving || graphicsInputArmed || activeResidentId)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }

        constexpr Gint allOptions = GTEK_GIN_PICK_APERTURE | GTEK_GIN_CURSOR_SPEED
            | GTEK_GIN_CURSOR_COLOR | GTEK_GIN_STROKE_INTERVAL;
        const auto validSpeed = [](Gint speed) { return speed >= 1 && speed <= 12; };
        const auto validComponent = [](Gfloat value) { return value >= 0.0f && value <= 1.0f; };
        if (controls.options <= 0 || (controls.options & ~allOptions)
            || ((controls.options & GTEK_GIN_PICK_APERTURE)
                && (controls.apertureWidth < 0 || controls.apertureWidth > 4095))
            || ((controls.options & GTEK_GIN_CURSOR_SPEED)
                && (!validSpeed(controls.normalSpeed) || !validSpeed(controls.shiftedSpeed)
                    || (controls.highPressureSpeed != 0 && (!profile.compositeGinSpeed
                        || !validSpeed(controls.highPressureSpeed)))))
            || ((controls.options & GTEK_GIN_CURSOR_COLOR)
                && (!validComponent(controls.cursorColor.red) || !validComponent(controls.cursorColor.green)
                    || !validComponent(controls.cursorColor.blue)))
            || ((controls.options & GTEK_GIN_STROKE_INTERVAL)
                && (controls.strokeInterval < 0 || controls.strokeInterval > 32767)))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        appendGinControls(controls, ginControls, output);
        return GERROR_NONE;
    }

    void rememberGinControls(const Gtekgincontrols &controls)
    {
        if (controls.options & GTEK_GIN_PICK_APERTURE)
        {
            ginControls.apertureWidth = controls.apertureWidth;
        }
        if (controls.options & GTEK_GIN_CURSOR_SPEED)
        {
            ginControls.normalSpeed = controls.normalSpeed;
            ginControls.shiftedSpeed = controls.shiftedSpeed;
            ginControls.highPressureSpeed = controls.highPressureSpeed;
        }
        if (controls.options & GTEK_GIN_CURSOR_COLOR)
        {
            ginControls.cursorColor = controls.cursorColor;
        }
        if (controls.options & GTEK_GIN_STROKE_INTERVAL)
        {
            ginControls.strokeInterval = controls.strokeInterval;
        }
        ginControls.options |= controls.options;
    }

    GError copyPixels(const Gpixelcopy &request, bool &changed, std::string &output)
    {
        // The 4200 reference specifies this encoding for 4205/07/08/09.
        if (!profile.nativeCellRuns || preserving || activeResidentId)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (!gks::validRasterCopy(request, {profile.width, profile.height}))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        appendPixelOperations(output);
        output.append("\x1bRX");
        appendTekInteger(1, output);
        appendAddress({static_cast<Gfloat>(request.destination.x),
            static_cast<Gfloat>(request.destination.y - request.dimensions.y + 1)}, output);
        appendAddress({static_cast<Gfloat>(request.source.x),
            static_cast<Gfloat>(request.source.y - request.dimensions.y + 1)}, output);
        appendAddress({static_cast<Gfloat>(request.source.x + request.dimensions.x - 1),
            static_cast<Gfloat>(request.source.y)}, output);
        raster.copyRectangle(request);
        changed = true;
        return GERROR_NONE;
    }

    GError setNativeView(const Gteknativeview &view, std::string &output)
    {
        if (profile.nativeViewCount == 0 || preserving || extendedCoordinates || graphicsInputArmed
            || activeResidentId != 0)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (view.view < 1 || view.view > profile.nativeViewCount || view.surface != 1
            || !validViewBounds(view.windowLower, view.windowUpper, {profile.width - 1, profile.height - 1})
            || !validViewBounds(view.viewportLower, view.viewportUpper, {4095, 3071})
            || view.wipeIndex < 0 || view.wipeIndex >= profile.colorCount
            || view.borderIndex < 0 || view.borderIndex >= profile.colorCount
            || view.visibility < 0 || view.visibility > 2 || view.priority < 1 || view.priority > 4)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }

        const std::size_t before = output.size();
        if (view.view != currentView)
        {
            appendViewSelection(view.view, output);
        }
        const std::map<Gint, Gteknativeview>::const_iterator existing = nativeViews.find(view.view);
        appendNativeView(view, existing == nativeViews.end() ? nullptr : &existing->second, output);
        appendSurfacePresentation(view, activeView(), output);
        if (output.size() != before)
        {
            pendingNativeView = view;
            raster.invalidate();
        }
        return GERROR_NONE;
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return profile.nativeRasterCells && format == GPIXEL_INDEX;
    }

    bool supportsPixelReadback() const override { return !profile.storageDisplay; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return !activeView() && raster.read(upperLeft, dimensions, colors, stride);
    }

    bool canReadPixelsFromStream(bool inputActive, bool outputPending) const override
    {
        return profile.nativeRasterCells && !preserving && !inputActive && !outputPending;
    }

    bool readDevicePixelsFromStream(gks::TerminalByteSink &sink, const Gpixelread &request,
        Gint *pixels, [[maybe_unused]] std::string &queuedInput) const override
    {
        return readNativePixels(sink, request.upperLeft, request.dimensions,
            pixels, request.dimensions.x);
    }

    bool readPixelsFromStream(gks::TerminalByteSink &sink, Gipoint upperLeft,
        Gipoint dimensions, Gint *colors, std::size_t stride) const override
    {
        return readNativePixels(sink, upperLeft, dimensions, colors, stride, true);
    }

    bool readNativePixels(gks::TerminalByteSink &sink, Gipoint upperLeft,
        Gipoint dimensions, Gint *colors, std::size_t stride, bool preferShadow = false) const
    {
        if (!colors || upperLeft.x < 0 || upperLeft.y < 0 || upperLeft.y >= profile.height
            || dimensions.x <= 0 || dimensions.y <= 0
            || dimensions.x > profile.width - upperLeft.x || dimensions.y > upperLeft.y + 1
            || stride < static_cast<std::size_t>(dimensions.x))
        {
            return false;
        }
        if (preferShadow && raster.read(upperLeft, dimensions, colors, stride))
        {
            return true;
        }

        std::string command;
        appendPixelOperations(command);
        if (pixelTransferFraming.select(true))
        {
            // The 4115 SAVE and 4111 COPY follow the configured pixel writing factors.
            if (!profile.savePixelRuns || profile.extendedPixelRuns)
            {
                command.append("\x1bRT110");
            }
            command.append("\x1bNT0");
        }
        disableReportBypass(command);
        const std::array<Gint, 4> bounds{upperLeft.x, upperLeft.y - dimensions.y + 1,
            upperLeft.x + dimensions.x - 1, upperLeft.y};
        appendPixelViewport(bounds, command);

        appendPixelReadCommand(command);
        const bool written = gks::writeTerminalBytes(sink, command);
        completePixelTransferState(written);
        const std::size_t width = static_cast<std::size_t>(dimensions.x);
        const std::size_t area = width * dimensions.y;
        std::string reply;
        const bool received = written && (profile.savePixelRuns
            ? readSavedPixelRuns(sink, area, reply) : readPixelReply(sink, area, reply));
        const bool reset = gks::writeTerminalBytes(sink, "\x1bNE0");
        if (!received || !reset)
        {
            return false;
        }

        if (profile.savePixelRuns)
        {
            return decodeSavedPixelRuns(reply, dimensions, colors, stride);
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            const char *first = reply.data() + row * width;
            std::transform(first, first + width, colors + row * stride,
                [](unsigned char pixel) { return static_cast<Gint>(pixel & 0x0f); });
        }
        return true;
    }

    bool writeOutput(gks::TerminalByteSink &sink, std::string_view bytes) override
    {
        if (std::exchange(awaitingPreservedSurface, false))
        {
            return gks::writeTerminalBytes(sink, bytes) && checkPreservedSurface(sink);
        }
        if (awaitingResidentMemory)
        {
            awaitingResidentMemory = false;
            const bool written = gks::writeTerminalBytes(sink, bytes);
            residentBudget = written ? readResidentMemory(sink, residentBudget) : 0;
            return written;
        }
        if (!pageBoundary)
        {
            return gks::writeTerminalBytes(sink, bytes);
        }

        const std::size_t boundary = *pageBoundary;
        std::string query;
        if (pixelTransferFraming.select(true))
        {
            query.append("\x1bNT0");
        }
        disableReportBypass(query);
        query.append("\x1b\x05");
        return gks::writeTerminalBytes(sink, bytes.substr(0, boundary))
            && gks::writeTerminalBytes(sink, query) && readPageStatus(sink)
            && gks::writeTerminalBytes(sink, bytes.substr(boundary));
    }

    void outputCompleted(bool written) override
    {
        if (pendingNativeView && written)
        {
            currentView = pendingNativeView->view;
            nativeViews.insert_or_assign(currentView, *pendingNativeView);
        }
        pendingNativeView.reset();
        residentOutputOffset.reset();
        pageBoundary.reset();
        raster.outputCompleted(written);
        lineColor.outputCompleted(written);
        lineStyle.outputCompleted(written);
        lineWidth.outputCompleted(written);
        storageWritingMode.outputCompleted(written);
        markerSymbol.outputCompleted(written);
        graphicsOverstrike.outputCompleted(written);
        panelPattern.outputCompleted(written);
        panelMode.outputCompleted(written);
        curveSmoothness.outputCompleted(written);
        paletteInputMode.outputCompleted(written);
        ginSignatures.outputCompleted(written);
        ginPickFormat.outputCompleted(written);
        completePixelTransferState(written);
        textState.initialized.outputCompleted(written);
        textState.rotation.outputCompleted(written);
        textState.geometry.outputCompleted(written);
        textState.precision.outputCompleted(written);
        textState.font.outputCompleted(written);
        textState.slant.outputCompleted(written);
        textState.color.outputCompleted(written);
        downloadedGlyphHeight.outputCompleted(written);
        if (written || downloadedGlyphQueued)
        {
            downloadedGlyphInterrupted = !written;
        }
        downloadedGlyphQueued = false;
    }

    void open(std::string &output) override
    {
        configure(output, true);
        if (profile.queryResidentMemory && interactive)
        {
            if (pixelTransferFraming.select(true))
            {
                output.append("\x1bNT0");
            }
            disableReportBypass(output);
            // Omit the non-GIN report signature, then query free segment memory.
            output.append("\x1bIS#00\x1bIQ2M");
            awaitingResidentMemory = true;
        }
    }

    bool openPreserving(std::string &output) override
    {
        preserving = true;
        awaitingPreservedSurface = interactive && profile.verifyPreservedSurface;
        paletteOverrides.assign(palette.size(), false);
        configurePreservedSurface(output);
        return true;
    }

    std::optional<gks::ResidentSegmentIdRange> residentSegmentIds() const override
    {
        if (residentBudget == 0 || preserving)
        {
            return std::nullopt;
        }
        return gks::ResidentSegmentIdRange{11, 32767};
    }

    Gint residentPickIdLimit() const override
    {
        return interactive && profile.nativeRubberBand && !preserving && !extendedCoordinates ? 32767 : 0;
    }

    void selectResidentPickId(Gint id, std::string &output) override
    {
        if (activeResidentId && id != residentPickId)
        {
            output.append("\x1bMI");
            appendTekInteger(id, output);
            residentPickId = id;
        }
    }

    bool beginResidentSegment(const Gsegattr &attributes, std::string &output) override
    {
        if (!residentOutputOffset)
        {
            residentOutputOffset = output.size();
        }
        if (!residentMemoryOwned)
        {
            output.append("\x1bSK!");
            residentMemoryOwned = true;
        }
        if (profile.storageDisplay)
        {
            selectStorageWritingMode(true, output);
            lineWidth = {};
        }
        output.append("\x1bSP");
        appendAddress(residentPivot(), output);
        output.append("\x1bSO");
        appendTekInteger(attributes.seg, output);
        activeResidentId = attributes.seg;
        residentPickId = 1;
        residentUsesRasterCells = false;
        activeResidentDetectability = attributes.det;
        activeResidentHighlighting = attributes.hilight;
        lineColor = {};
        lineStyle = {};
        markerSymbol = {};
        panelPattern = {};
        textState = {};
        return true;
    }

    bool endResidentSegment(std::string &output) override
    {
        output.append("\x1bSC");
        // Set a distinct priority in the same order as the host replay.
        output.append("\x1bSS");
        appendTekInteger(activeResidentId, output);
        const Gint priority = static_cast<Gint>(residentSegments.size());
        appendTekInteger(priority, output);
        residentSegments.emplace(activeResidentId, priority);
        appendResidentDetectability(activeResidentId, activeResidentDetectability, output);
        if (profile.segmentHighlighting && activeResidentHighlighting == GHIGHLIGHTED)
        {
            appendResidentHighlighting(activeResidentId, activeResidentHighlighting, output);
        }
        activeResidentId = 0;
        if (profile.storageDisplay)
        {
            selectStorageWritingMode(false, output);
            lineWidth = {};
            lineStyle = {};
            markerSymbol = {};
            textState = {};
        }
        residentDefinitionBytes = output.size() - *residentOutputOffset;
        if (!residentUsesRasterCells && residentDefinitionBytes <= residentBudget)
        {
            return true;
        }
        output.resize(*residentOutputOffset);
        return false;
    }

    bool redisplayResidentSegments(std::string &output) override
    {
        if (residentSegments.empty())
        {
            return false;
        }
        appendRenewView(output);
        return true;
    }

    bool editResidentSegment(const gks::ResidentSegmentEdit &edit, std::string &output) override
    {
        const std::map<Gint, Gint>::iterator segment = residentSegments.find(edit.id);
        if (segment == residentSegments.end())
        {
            return false;
        }
        switch (edit.kind)
        {
        case gks::ResidentSegmentEditKind::Delete:
            output.append("\x1bSK");
            appendTekInteger(edit.id, output);
            residentSegments.erase(segment);
            break;
        case gks::ResidentSegmentEditKind::Visibility:
            output.append("\x1bSV");
            appendTekInteger(edit.id, output);
            appendTekInteger(edit.visibility == GVISIBLE ? 1 : 0, output);
            break;
        case gks::ResidentSegmentEditKind::Priority:
            return setResidentPriorities(edit.priorityOrder, output);
        case gks::ResidentSegmentEditKind::Detectability:
            appendResidentDetectability(edit.id, edit.detectability, output);
            return true;
        case gks::ResidentSegmentEditKind::Copy:
            return copyResidentSegment(edit.id, output);
        case gks::ResidentSegmentEditKind::Highlighting:
            if (!profile.segmentHighlighting)
            {
                return false;
            }
            appendResidentHighlighting(edit.id, edit.highlighting, output);
            raster.invalidate();
            return true;
        case gks::ResidentSegmentEditKind::Transform:
            if (!setResidentImageTransform(edit, output))
            {
                return false;
            }
            break;
        }
        appendRenewView(output);
        raster.invalidate();
        return true;
    }

    void resynchronize(std::string &output) override
    {
        selectedCopier.reset();
        output.append(preserving ? profile.preservedRecoveryPrefix : profile.recoveryPrefix);
        if (downloadedGlyphInterrupted)
        {
            output.append("\x1bSU");
            deleteDownloadedFont(output);
        }
        if (residentMemoryOwned)
        {
            deleteResidentSegments(output);
        }
        if (usedPanel)
        {
            // Terminate a panel whose End Panel command may have been lost.
            output.append("\x1bLE");
        }
        if (preserving)
        {
            configurePreservedSurface(output);
        }
        else
        {
            configure(output, false);
            restoreNativeViews(output);
            appendGinControls(ginControls, {}, output);
        }
    }

    bool motionAvailable() const override
    {
        // Resident definitions use refresh writing. The host schedules only
        // directly stored marks whose deflection follows the command stream.
        return profile.storageDisplay && activeResidentId == 0 && !graphicsInputArmed
            && !extendedCoordinates;
    }

    std::optional<Gint> motionPen(Gint color) const override
    {
        return color == 1 ? std::optional<Gint>{1} : std::nullopt;
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!(point.x >= 0 && point.x <= profile.width - 1.0f
            && point.y >= 0 && point.y <= profile.height - 1.0f))
        {
            return std::nullopt;
        }
        const Gipoint address = roundedAddress(point);
        return Gpoint{static_cast<Gfloat>(address.x), static_cast<Gfloat>(address.y)};
    }

    Gfloat motionPadding() const override { return 16.0f; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        return type == GMK_DOT ? gks::MotionMarker::Dot : gks::MotionMarker::Unknown;
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, Gfloat widthScale) override
    {
        if (!prepareDisplayPrimitive(colorIndex, output))
        {
            return;
        }
        raster.invalidate();
        appendLineWidth(widthScale, output);
        appendLineStyle(tekLineStyle(lineType, profile), output);
        appendLineColor(colorIndex, output);
        // Resident memory admission counts the full command stream. Keep
        // that estimate independent of compression during segment definition.
        if (!extendedCoordinates || activeResidentId != 0)
        {
            appendVectorPath(devicePoints, output);
            return;
        }

        std::string absolute;
        appendVectorPath(devicePoints, absolute);
        const std::optional<std::string> relative = extendedRelativePath(devicePoints);
        output.append(relative && relative->size() < absolute.size() ? *relative : absolute);
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        if (curve.identifier != GGDP_ARC || stroke.width > 1)
        {
            return false;
        }
        const std::optional<CurveAddresses> points = curvePoints(curve, transform, clip);
        if (!points)
        {
            return false;
        }
        raster.invalidate();
        appendLineStyle(tekLineStyle(stroke.type, profile), output);
        appendLineColor(realizeFillColor(stroke.color), output);
        appendCurve(*points, 1, false, 0, output);
        return true;
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area, std::string &output) override
    {
        const bool patterned = profile.nativeCurvePatterns && area.interior == GPATTERN
            && gks::isTekColorPanelPattern(area.styleIndex);
        if (area.indexedPattern || (area.interior != GHOLLOW && area.interior != GSOLID && !patterned))
        {
            return false;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const std::optional<CurveAddresses> points = curvePoints(curve, transform, clip);
        if (!points)
        {
            return false;
        }
        raster.invalidate();
        appendLineStyle(0, output);
        const Gint color = realizeFillColor(area.colorIndex);
        appendLineColor(color, output);
        const Gint option = curve.identifier == GGDP_CHORD ? 2 : curve.identifier == GGDP_SECTOR ? 3 : 1;
        appendCurve(*points, option, area.interior != GHOLLOW,
            patterned ? area.styleIndex : -color, output);
        return true;
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        // These models share the fixed-size marker definitions.
        Gint markerNumber;
        switch (type)
        {
        case GMK_DOT: markerNumber = 0; break;
        case GMK_PLUS: markerNumber = 2; break;
        case GMK_STAR: markerNumber = 3; break;
        case GMK_CIRCLE: markerNumber = 4; break;
        case GMK_DIAGONAL_CROSS: markerNumber = 5; break;
        case GMK_TEK_SMALL_PLUS: markerNumber = 1; break;
        case GMK_TEK_SQUARE: markerNumber = 6; break;
        case GMK_TEK_DOTTED_DIAMOND: markerNumber = 7; break;
        case GMK_TEK_SQUARE_DOT: markerNumber = 8; break;
        case GMK_TEK_HATCHED_DIAMOND: markerNumber = 9; break;
        case GMK_TEK_INVERSE_PLUS: markerNumber = 10; break;
        default: return false;
        }
        const bool standard = type >= GMK_DOT && type <= GMK_DIAGONAL_CROSS;
        if (!standard && !profile.rasterPresets)
        {
            return false;
        }
        if (!prepareDisplayPrimitive(colorIndex, output))
        {
            return true;
        }
        if (profile.markerNeedsOverstrike && graphicsOverstrike.select(true))
        {
            output.append("\x1bMG1");
        }
        appendLineWidth(1.0f, output);
        appendLineColor(colorIndex, output);
        raster.invalidate();
        if (markerSymbol.select(markerNumber))
        {
            output.append("\x1bMM");
            appendTekInteger(markerNumber, output);
        }
        output.append("\x1bLH");
        appendAddress(deviceCenter, output);
        return true;
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        std::optional<GraphicTextLayout> layout = realizeGraphicText(text, transform, profile);
        if (profile.extendedGraphtext && !preserving && !activeResidentId
            && text.font.font == GTXF_TEK_DOWNLOADED)
        {
            layout = realizeDownloadedGraphicText(text, transform, profile);
        }
        if (!layout)
        {
            return false;
        }
        extent = layout->extent;
        if (output && prepareDisplayPrimitive(text.colorIndex, *output))
        {
            appendLineWidth(1.0f, *output);
            raster.invalidate();
            // RW, RA and TG establish the view and palette. The 4205 also
            // needs string precision and overstrike. The 4105's MG command
            // applies to alphatext, so its Graphic Text setup is empty.
            const bool firstText = textState.initialized.select(true);
            if (firstText)
            {
                output->append(profile.graphicTextSetup);
                if (!profile.storageDisplay && profile.graphTextPathSelectable)
                {
                    output->append("\x1bMN0");
                }
            }
            if (layout->strokeFont == downloadedFontNumber)
            {
                downloadGlyph(*layout, *output);
            }
            if (profile.extendedGraphtext)
            {
                selectGraphicTextFont(*layout, firstText, *output);
            }
            if (textState.rotation.select(layout->rotation))
            {
                output->append("\x1bMR");
                appendTekInteger(layout->rotation, *output);
                output->push_back('0');
            }
            const bool sizeExplicit = profile.sizedGraphicText || layout->strokeFont >= 0;
            const Gint spacing = sizeExplicit ? layout->spacing : 0;
            const Gint width = sizeExplicit ? layout->pitch - spacing : 0;
            if (textState.geometry.select({width, layout->height, spacing}))
            {
                output->append("\x1bMC");
                appendTekInteger(width, *output);
                appendTekInteger(layout->height, *output);
                appendTekInteger(spacing, *output);
            }
            if (!profile.storageDisplay && textState.color.select(text.colorIndex))
            {
                output->append("\x1bMT");
                appendTekInteger(text.colorIndex, *output);
            }

            // Position each glyph explicitly. The terminal's cursor
            // advance cannot accumulate error in our realized spacing.
            Gfloat x = 0;
            for (char character : text.string)
            {
                output->append("\x1bLF");
                appendAddress(layout->at(x, 0), *output);
                output->append("\x1bLT");
                gks::appendTekString(std::string_view{&character, 1}, *output);
                x += static_cast<Gfloat>(layout->pitch);
            }
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    Gint realizeFillColor(Gint colorIndex) const override
    {
        return colorIndex >= 0 && colorIndex < profile.colorCount ? colorIndex : 1;
    }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (profile.storageDisplay || area.indexedPattern || realizeFillColor(area.colorIndex) != area.colorIndex)
        {
            return false;
        }

        const bool patterned = area.interior == GPATTERN && gks::isTekColorPanelPattern(area.styleIndex);
        if (area.interior != GSOLID && !patterned)
        {
            return false;
        }

        const Glimit bounds = panelBounds(area.clip, transform.w);
        const Gint pattern = patterned ? area.styleIndex : -area.colorIndex;
        if (std::all_of(area.points.begin(), area.points.end(),
                [&](const Gpoint &point) { return inside(point, bounds); }))
        {
            appendMappedPanel(area.points, transform, pattern, area.colorIndex, output);
        }
        else if (patterned || (&profile == &tek4107 && area.points.size() == 3))
        {
            // A clipped triangle is a single contour. Other solid polygons
            // retain the scanline fallback for disconnected intersections.
            appendMappedPanel(gks::clipFillContour(area.points, bounds), transform,
                pattern, area.colorIndex, output);
        }
        else
        {
            return false;
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        if (profile.storageDisplay)
        {
            appendStorageCells(array, transform, output);
            return;
        }
        if (profile.nativeRasterCells)
        {
            appendRasterCells(array, transform, output);
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const Grect &rectangle = array.rectangle;
        if (!(scale > 0) || !std::isfinite(scale)
            || !std::isfinite(rectangle.ul.x) || !std::isfinite(rectangle.ul.y)
            || !std::isfinite(rectangle.lr.x) || !std::isfinite(rectangle.lr.y))
        {
            return;
        }

        const Glimit bounds = panelBounds(array.clip, transform.w);
        if (bounds.xmin >= bounds.xmax || bounds.ymin >= bounds.ymax)
        {
            return;
        }

        if (profile.nativeCellRuns && !preserving && !activeResidentId && !activeView()
            && appendRasterCellRuns(array, transform, bounds, scale, output))
        {
            return;
        }

        // Group each horizontal color run before clipping its edge-free panel.
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            Guint first = 0;
            while (first < array.dimensions.x_dim)
            {
                const Gint color = array.colorAt(first, row);
                Guint end = first + 1;
                while (end < array.dimensions.x_dim && array.colorAt(end, row) == color)
                {
                    ++end;
                }
                Grect run = array.cellRectangle(first, row);
                run.lr.x = array.cellRectangle(end - 1, row).lr.x;
                appendCellPanel(run, color, bounds, transform, scale, output);
                first = end;
            }
        }
    }

    bool supportsStrokeText() const override { return true; }

    bool fillTextContour(const std::vector<Gpoint> &devicePoints, Gint colorIndex,
        std::string &output) override
    {
        if (profile.storageDisplay || colorIndex < 0 || colorIndex >= profile.colorCount)
        {
            return false;
        }

        raster.invalidate();
        appendPanel(devicePoints, -colorIndex, colorIndex, output);
        return true;
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        if (!profile.encodeColor)
        {
            return;
        }
        const ColorCoordinates previous = profile.encodeColor(palette[index]);
        const ColorCoordinates desired = profile.encodeColor(color);
        palette[index] = color;
        if (previous.first != desired.first || previous.second != desired.second
            || previous.third != desired.third || (preserving && !paletteOverrides[index]))
        {
            if (preserving)
            {
                paletteOverrides[index] = true;
                selectPreservedPaletteMode(output);
            }
            appendPalette(index, 1, output);
        }
    }

    void clear(std::string &output) override
    {
        if (!residentSegments.empty() || activeResidentId != 0)
        {
            deleteResidentSegments(output);
        }
        raster.clear();
        lineColor = {};
        markerSymbol = {};
        panelPattern = {};
        textState = {};
        if (lineStyle.current() != 0)
        {
            lineStyle = {};
        }
        if (profile.storageDisplay)
        {
            if (lineWidth.current() != 0)
            {
                lineWidth = {};
            }
            if (interactive)
            {
                // Cancel GIN so the readiness query returns the non-GIN report.
                output.append("\x1bKC");
            }
        }
        output.append("\x1b\x0c");
        if (profile.storageDisplay && interactive)
        {
            pageBoundary = output.size();
        }
    }

    bool supportsRequests() const override { return interactive; }
    bool supportsContinuousInput() const override { return interactive; }
    bool staysArmedAfterTrigger() const override { return nativePickEventActive; }

    void pollInput(std::string &output) override
    {
        if (gin.pollNativePick(output))
        {
            graphicsInputArmed = true;
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (lineStyle.current() != 0)
        {
            lineStyle = {};
        }
        const bool graphics = gks::usesGraphicsCursor(prompt.function);
        dialogActive = !graphics;
        if (dialogActive)
        {
            textState = {};
        }
        dialogEcho = dialogActive && prompt.echo == GECHO;
        dialogLabel = {};
        echoedLength = 0;
        const gks::TekGinReport report = prepareGin(prompt, graphics, output);
        // The 4010 report drops the two low bits. Newer reports use window units.
        const Gfloat scale = report == gks::TekGinReport::Legacy ? 4.0f : 1.0f;
        gin.begin(prompt.function, {scale, scale}, output, false, report, ginFunction, prompt.mode);
        if (report == gks::TekGinReport::NativePick && prompt.mode == GSAMPLE)
        {
            graphicsInputArmed = false;
        }
        if (!dialogActive)
        {
            return;
        }

        output.append("\x1bKA1\x1f");
        if (dialogEcho)
        {
            output.append("\x1bLV1");
            switch (prompt.function)
            {
            case GFN_REQUEST_CHOICE: dialogLabel = "Choice: "; break;
            case GFN_REQUEST_VALUATOR: dialogLabel = "Value: "; break;
            case GFN_REQUEST_STRING: dialogLabel = "String: "; break;
            default: break;
            }
            echoInput(prompt.initialText, prompt.initialText.size(), output);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        std::optional<gks::InputEvent> event = gin.decode(bytes, output);
        if (graphicsInputArmed && event && !nativePickEventActive)
        {
            if (event->kind == gks::InputEventKind::Position)
            {
                // A stroke point may already have armed the next 4010 GIN report.
                graphicsInputArmed = !gin.hasPendingTrigger();
            }
            else if (event->kind == gks::InputEventKind::Trigger)
            {
                graphicsInputArmed = false;
            }
        }
        return event;
    }

    void echoInput(std::string_view text, std::size_t cursor, std::string &output) override
    {
        if (!dialogEcho)
        {
            return;
        }
        output.push_back('\r');
        output.append(dialogLabel);
        output.append(text);
        const std::size_t written = std::max(echoedLength, text.size());
        output.append(written - text.size(), ' ');
        output.append(written - std::min(cursor, text.size()), '\b');
        echoedLength = text.size();
    }

    void endInput(std::string &output) override
    {
        if (dialogActive)
        {
            output.append("\x1bLV0\x1bKA0\x1f");
        }
        else if (ginAreaActive || nativeGinActive)
        {
            if (graphicsInputArmed)
            {
                output.append("\x1bKC");
            }
            if (rubberBandActive)
            {
                appendGinParameter("\x1bIR", ginFunction, 0, output);
            }
            if (ginAreaActive)
            {
                appendGinWindow({0, 0}, {4095, 4095}, output);
            }
        }
        else if (profile.ginBypassConfigurable && graphicsInputArmed)
        {
            output.append("\x1bKC");
        }
        else
        {
            output.push_back('\x1f');
        }
        graphicsInputArmed = false;
        rubberBandActive = false;
        ginAreaActive = false;
        nativeGinActive = false;
        nativePickEventActive = false;
        dialogActive = false;
        dialogEcho = false;
    }

    void close(std::string &output) override
    {
        output.push_back('\x1f');
        if (preserving)
        {
            return;
        }
        if (downloadedFontOwned)
        {
            deleteDownloadedFont(output);
        }
        output.append(profile.restore);
        if (interactive)
        {
            output.append("\x1bKA1");
        }
        output.append("\x1bLV1\x1b%!1");
    }

private:
    void appendGinControls(const Gtekgincontrols &desired, const Gtekgincontrols &current,
        std::string &output) const
    {
        if ((desired.options & GTEK_GIN_PICK_APERTURE)
            && (!(current.options & GTEK_GIN_PICK_APERTURE) || current.apertureWidth != desired.apertureWidth))
        {
            output.append("\x1bIA");
            appendTekInteger(desired.apertureWidth, output);
        }
        if ((desired.options & GTEK_GIN_CURSOR_SPEED)
            && (!(current.options & GTEK_GIN_CURSOR_SPEED) || current.normalSpeed != desired.normalSpeed
                || current.shiftedSpeed != desired.shiftedSpeed || current.highPressureSpeed != desired.highPressureSpeed))
        {
            output.append("\x1bIJ");
            appendTekInteger(desired.normalSpeed, output);
            appendTekInteger(desired.shiftedSpeed + 12 * desired.highPressureSpeed, output);
        }
        if (desired.options & GTEK_GIN_CURSOR_COLOR)
        {
            const ColorCoordinates oldColor = profile.encodeColor(current.cursorColor);
            const ColorCoordinates newColor = profile.encodeColor(desired.cursorColor);
            if (!(current.options & GTEK_GIN_CURSOR_COLOR) || oldColor.first != newColor.first
                || oldColor.second != newColor.second || oldColor.third != newColor.third)
            {
                output.append("\x1bTC");
                appendColorMix(newColor, output);
            }
        }
    }

    const Gteknativeview *activeView() const
    {
        const std::map<Gint, Gteknativeview>::const_iterator view = nativeViews.find(currentView);
        return view == nativeViews.end() ? nullptr : &view->second;
    }

    static void appendViewSelection(Gint view, std::string &output)
    {
        output.append("\x1bRC");
        appendTekInteger(view, output);
    }

    void appendViewBounds(std::string_view command, Gipoint lower, Gipoint upper, std::string &output) const
    {
        output.append(command);
        appendAddress({static_cast<Gfloat>(lower.x), static_cast<Gfloat>(lower.y)}, output);
        appendAddress({static_cast<Gfloat>(upper.x), static_cast<Gfloat>(upper.y)}, output);
    }

    void appendNativeView(const Gteknativeview &view, const Gteknativeview *previous,
        std::string &output) const
    {
        if (!previous || !samePoint(view.windowLower, previous->windowLower)
            || !samePoint(view.windowUpper, previous->windowUpper))
        {
            appendViewBounds("\x1bRW", view.windowLower, view.windowUpper, output);
        }
        if (!previous || !samePoint(view.viewportLower, previous->viewportLower)
            || !samePoint(view.viewportUpper, previous->viewportUpper))
        {
            appendViewBounds("\x1bRV", view.viewportLower, view.viewportUpper, output);
        }
        if (!previous || view.surface != previous->surface || view.wipeIndex != previous->wipeIndex
            || view.borderIndex != previous->borderIndex)
        {
            output.append("\x1bRA");
            appendTekInteger(view.surface, output);
            appendTekInteger(view.wipeIndex, output);
            appendTekInteger(view.borderIndex, output);
        }
    }

    static void appendSurfacePresentation(const Gteknativeview &view, const Gteknativeview *previous,
        std::string &output)
    {
        if (!previous || view.visibility != previous->visibility)
        {
            output.append("\x1bRI2");
            appendTekInteger(view.surface, output);
            appendTekInteger(view.visibility, output);
        }
        if (!previous || view.priority != previous->priority)
        {
            output.append("\x1bRN2");
            appendTekInteger(view.surface, output);
            appendTekInteger(view.priority, output);
        }
    }

    void restoreNativeViews(std::string &output) const
    {
        if (nativeViews.empty())
        {
            return;
        }
        for (const std::pair<const Gint, Gteknativeview> &view : nativeViews)
        {
            appendViewSelection(view.first, output);
            appendNativeView(view.second, nullptr, output);
        }
        appendViewSelection(currentView, output);
        appendSurfacePresentation(*activeView(), nullptr, output);
    }

    void appendGinWindow(Gpoint lower, Gpoint upper, std::string &output) const
    {
        output.append("\x1bIW");
        appendAddress(lower, output);
        appendAddress(upper, output);
    }

    static void appendGinParameter(std::string_view command, Gint function, Gint value,
        std::string &output)
    {
        output.append(command);
        appendTekInteger(function, output);
        appendTekInteger(value, output);
    }

    void appendGinArea(const Gpoint &lower, const Gpoint &upper, std::string &output)
    {
        const Gteknativeview *view = activeView();
        const bool currentWindow = view && lower.x == view->windowLower.x && lower.y == view->windowLower.y
            && upper.x == view->windowUpper.x && upper.y == view->windowUpper.y;
        if (!currentWindow)
        {
            appendGinWindow(lower, upper, output);
        }
        // Map the full GIN device area into the active view or requested echo area.
        appendGinParameter("\x1bIV", ginFunction, currentWindow ? 0 : -1, output);
        appendAddress({0, 0}, output);
        appendAddress({4095, 4095}, output);
        ginAreaActive = true;
    }

    Glimit ginBounds(const Glimit &area) const
    {
        const Gteknativeview *view = activeView();
        const Gipoint lower = view ? view->windowLower : Gipoint{0, 0};
        const Gipoint upper = view ? view->windowUpper : Gipoint{profile.width - 1, profile.height - 1};
        return {std::max(static_cast<Gfloat>(lower.x), std::ceil(area.xmin)),
            std::min(static_cast<Gfloat>(upper.x), std::floor(area.xmax)),
            std::max(static_cast<Gfloat>(lower.y), std::ceil(area.ymin)),
            std::min(static_cast<Gfloat>(upper.y), std::floor(area.ymax))};
    }

    gks::TekGinReport prepareGin(const gks::InputPrompt &prompt, bool graphics, std::string &output)
    {
        using gks::TekGinReport;
        graphicsInputArmed = graphics;
        if (!graphics)
        {
            return TekGinReport::Legacy;
        }
        const Gint device = ginDevice ? ginDeviceCode(*ginDevice) : 0;
        const bool configured = ginDevice && !prompt.continuous && !extendedCoordinates;
        const bool nativeStroke = configured && prompt.function == GFN_REQUEST_STROKE && device != 0;
        const bool nativeLocator = configured && prompt.function == GFN_REQUEST_LOCATOR;
        const bool nativePick = prompt.function == GFN_REQUEST_PICK
            && prompt.residentPick && residentPickIdLimit() > 0;
        nativePickEventActive = nativePick && prompt.mode == GEVENT;
        ginFunction = nativePick ? device + 1 : nativeStroke ? device + 2 : nativeLocator ? device : 0;
        rubberBandActive = beginRubberBand(prompt, output);
        nativeGinActive = nativeLocator || nativeStroke || nativePick || rubberBandActive;
        if (profile.ginBypassConfigurable || nativeGinActive)
        {
            // Disable the report bypass in a host connection that does not echo.
            disableReportBypass(output);
        }

        if ((nativeStroke || nativeLocator) && !ginAreaActive)
        {
            const Glimit bounds = ginBounds(prompt.area);
            if (bounds.xmin < bounds.xmax && bounds.ymin < bounds.ymax)
            {
                appendGinArea({bounds.xmin, bounds.ymin}, {bounds.xmax, bounds.ymax}, output);
            }
        }
        if (nativePick && profile.ginPickFormatConfigurable && ginPickFormat.select(true))
        {
            output.append("\x1bIK0");
        }
        if (nativeStroke)
        {
            appendGinParameter("\x1bIF", ginFunction, prompt.nativeStrokeDistance, output);
            appendTekInteger(ginControls.strokeInterval, output);
        }
        const TekGinReport report = nativePick ? TekGinReport::NativePick
            : nativeStroke ? TekGinReport::NativeStroke
            : nativeLocator || rubberBandActive ? TekGinReport::NativeLocator
            : extendedCoordinates ? TekGinReport::Extended : profile.ginReport;
        if (report == TekGinReport::NativeLocator || report == TekGinReport::NativeStroke
            || report == TekGinReport::NativePick)
        {
            if (ginSignatures.select(ginFunction))
            {
                gks::TekGin::appendNativeSignatures(ginFunction, output);
            }
            if (pixelTransferFraming.select(true))
            {
                output.append("\x1bNT0");
            }
        }
        if (rubberBandActive)
        {
            appendGinParameter("\x1bIR", ginFunction, 2, output);
        }
        return report;
    }

    bool beginRubberBand(const gks::InputPrompt &prompt, std::string &output)
    {
        if (!profile.nativeRubberBand || preserving || extendedCoordinates
            || prompt.function != GFN_REQUEST_LOCATOR || prompt.promptEchoType != 4
            || prompt.continuous || prompt.echo != GECHO
            || !prompt.initialPosition || !prompt.locatorEchoLine)
        {
            return false;
        }

        const Glimit bounds = ginBounds(prompt.area);
        const Gpoint lower{bounds.xmin, bounds.ymin};
        const Gpoint upper{bounds.xmax, bounds.ymax};
        const Gpoint &anchor = *prompt.initialPosition;
        if (lower.x >= upper.x || lower.y >= upper.y
            || !(anchor.x >= lower.x && anchor.x <= upper.x
                && anchor.y >= lower.y && anchor.y <= upper.y))
        {
            return false;
        }

        const Glnbundl &line = *prompt.locatorEchoLine;
        appendLineColor(line.color, output);
        appendLineStyle(tekLineStyle(line.type, profile), output);
        appendLineWidth(line.width, output);
        appendGinArea(lower, upper, output);
        output.append("\x1bIX");
        appendTekInteger(ginFunction, output);
        appendAddress(anchor, output);
        appendGinParameter("\x1bII", ginFunction, 0, output);
        return true;
    }

    static void appendResidentDetectability(Gint id, Gsegdet detectability, std::string &output)
    {
        output.append("\x1bSD");
        appendTekInteger(id, output);
        appendTekInteger(detectability == GDETECTABLE ? 1 : 0, output);
    }

    Gpoint residentPivot() const
    {
        return {static_cast<Gfloat>(profile.width / 2), static_cast<Gfloat>(profile.height / 2)};
    }

    bool setResidentImageTransform(const gks::ResidentSegmentEdit &edit, std::string &output) const
    {
        const gks::ResidentImageTransform &matrix = edit.imageTransform;
        const double scaleX = std::hypot(matrix.xx, matrix.yx);
        const double scaleY = std::hypot(matrix.xy, matrix.yy);
        const double determinant = matrix.xx * matrix.yy - matrix.xy * matrix.yx;
        const double dot = matrix.xx * matrix.xy + matrix.yx * matrix.yy;
        if (!(determinant > 0 && std::abs(dot) <= 1e-6 * scaleX * scaleY
                && scaleX >= 1.0 / 32768 && scaleX <= 32767
                && scaleY >= 1.0 / 32768 && scaleY <= 32767))
        {
            return false;
        }

        const Gpoint pivot = residentPivot();
        const double x = matrix.xx * pivot.x + matrix.xy * pivot.y + matrix.tx;
        const double y = matrix.yx * pivot.x + matrix.yy * pivot.y + matrix.ty;
        if (!(x >= 0 && x <= 4095 && y >= 0 && y <= 4095))
        {
            return false;
        }

        const double angle = std::atan2(matrix.yx, matrix.xx) * 180 / std::acos(-1.0);
        output.append("\x1bSI");
        appendTekInteger(edit.id, output);
        appendSegmentReal(scaleX, output);
        appendSegmentReal(scaleY, output);
        appendSegmentReal(angle, output);
        appendAddress({static_cast<Gfloat>(x), static_cast<Gfloat>(y)}, output);
        return true;
    }

    bool setResidentPriorities(const std::vector<Gint> &order, std::string &output)
    {
        const bool complete = order.size() == residentSegments.size()
            && std::all_of(order.begin(), order.end(), [this](Gint id)
            {
                return residentSegments.find(id) != residentSegments.end();
            });
        if (!complete)
        {
            return false;
        }

        const std::size_t previousSize = output.size();
        for (std::size_t index = 0; index < order.size(); ++index)
        {
            const Gint id = order[index];
            const Gint priority = static_cast<Gint>(index);
            Gint &current = residentSegments.at(id);
            if (current != priority)
            {
                output.append("\x1bSS");
                appendTekInteger(id, output);
                appendTekInteger(priority, output);
                current = priority;
            }
        }
        if (output.size() != previousSize)
        {
            appendRenewView(output);
            raster.invalidate();
        }
        return true;
    }

    bool copyResidentSegment(Gint source, std::string &output)
    {
        if (!profile.segmentCopy || usingResidentCopy || activeResidentId
            || residentDefinitionBytes > residentBudget / 2)
        {
            return false;
        }
        const auto top = std::max_element(residentSegments.begin(), residentSegments.end(),
            [](const std::pair<const Gint, Gint> &first, const std::pair<const Gint, Gint> &second) {
                return first.second < second.second;
            });
        constexpr Gint copyId = 10; // Host segment IDs start at 11.
        output.append("\x1bSP");
        appendAddress(residentPivot(), output);
        output.append("\x1bSO");
        appendTekInteger(copyId, output);
        output.append("\x1bLK");
        appendTekInteger(source, output);
        output.append("\x1bSC\x1bSS");
        appendTekInteger(copyId, output);
        appendTekInteger(top->second + 1, output);
        output.append("\x1bSD");
        appendTekInteger(copyId, output);
        appendTekInteger(0, output);
        appendRenewView(output);
        usingResidentCopy = true;
        lineColor = {};
        lineStyle = {};
        raster.invalidate();
        return true;
    }

    static void appendResidentHighlighting(Gint id, Gseghi highlighting, std::string &output)
    {
        output.append("\x1bSH");
        appendTekInteger(id, output);
        appendTekInteger(highlighting == GHIGHLIGHTED ? 1 : 0, output);
    }

    void appendRenewView(std::string &output) const
    {
        // Refresh segments appear and change immediately on the storage tube.
        if (profile.storageDisplay)
        {
            return;
        }

        output.append("\x1bKN");
        appendTekInteger(profile.renewView, output);
    }

    void deleteResidentSegments(std::string &output)
    {
        output.append("\x1bSK!");
        residentSegments.clear();
        activeResidentId = 0;
        residentDefinitionBytes = 0;
        usingResidentCopy = false;
        residentOutputOffset.reset();
    }

    struct CurveAddresses
    {
        std::array<Gpoint, 5> points;
        Gint count;
    };

    std::optional<CurveAddresses> curvePoints(const gks::GdpPath &curve,
        const Gtran &transform, const Glimit *clip) const
    {
        // Firmware expands curves inside a segment. Budget explicit vectors
        // there so retained definitions account for their geometry.
        if (!profile.nativeCurves || activeResidentId || curve.identifier > GGDP_CIRCLE
            || !gks::gdpBoundsWithin(curve, transform.w) || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return std::nullopt;
        }
        const std::optional<gks::AxisAlignedGdp> circle = gks::axisAlignedGdp(curve);
        if (!circle || std::abs(circle->radiusX - circle->radiusY)
            > 8 * std::numeric_limits<Gfloat>::epsilon() * circle->radiusX)
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const double radius = circle->radiusX * scale;
        if (radius < 2 || center.x - radius < 0 || center.y - radius < 0
            || center.x + radius > profile.width - 1 || center.y + radius > profile.height - 1)
        {
            return std::nullopt;
        }

        CurveAddresses addresses{{curve.start, curve.through, curve.end}, 3};
        if (curve.identifier == GGDP_CIRCLE)
        {
            const Gpoint firstQuarter{curve.center.x + curve.axisY.x, curve.center.y + curve.axisY.y};
            const Gpoint thirdQuarter{curve.center.x - curve.axisY.x, curve.center.y - curve.axisY.y};
            addresses = {{curve.start, firstQuarter, curve.through, thirdQuarter, curve.start}, 5};
        }
        for (Gint index = 0; index < addresses.count; ++index)
        {
            Gpoint &point = addresses.points[index];
            point = gks::mapWorkstationPoint(point, transform, scale);
            point = {std::round(point.x), std::round(point.y)};
        }
        for (Gint index = 0; index + 2 < addresses.count; index += 2)
        {
            const Gpoint first = addresses.points[index];
            const Gpoint second = addresses.points[index + 1];
            const Gpoint third = addresses.points[index + 2];
            if ((second.x - first.x) * (third.y - first.y)
                == (second.y - first.y) * (third.x - first.x))
            {
                return std::nullopt;
            }
        }
        return addresses;
    }

    void appendCurve(const CurveAddresses &addresses, Gint option,
        bool filled, Gint pattern, std::string &output)
    {
        appendLineWidth(1, output);
        if (curveSmoothness.select(true))
        {
            output.append("\x1bUG");
            appendSegmentReal(0, output);
        }
        if (filled)
        {
            if (panelPattern.select(pattern))
            {
                output.append("\x1bMP");
                appendTekInteger(pattern, output);
            }
            output.append("\x1bLP");
            appendAddress(addresses.points[0], output);
            appendTekInteger(0, output);
        }
        else
        {
            output.append("\x1bLF");
            appendAddress(addresses.points[0], output);
        }
        output.append("\x1bUC");
        appendTekInteger(option, output);
        appendTekInteger(addresses.count - 1, output);
        for (Gint index = 1; index < addresses.count; ++index)
        {
            appendAddress(addresses.points[index], output);
        }
        if (filled)
        {
            output.append("\x1bLE");
            usedPanel = true;
        }
    }

    void appendPixelReadCommand(std::string &output) const
    {
        if (profile.savePixelRuns)
        {
            // The original 4112 saves its pixel viewport as one or more RL commands.
            output.append("\x1bNE1A>\x1bJV");
            gks::appendTekString("RUN", output);
            appendTekInteger(-1, output);
            gks::appendTekString({}, output);
            gks::appendTekString("H0:", output);
        }
        else
        {
            // COPY PX:1 returns one normalized byte per pixel to H0:.
            output.append("\x1bNE1G>\x1bJC4PX:103H0:");
        }
    }

    template<std::size_t Size>
    static bool readFixedReport(gks::TerminalByteSink &sink, std::array<char, Size> &report,
        std::chrono::seconds timeout)
    {
        std::size_t used = 0;
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + timeout;
        while (used < report.size() && std::chrono::steady_clock::now() < deadline)
        {
            const std::size_t remaining = report.size() - used;
            const gks::TerminalReadResult read = sink.readSome(report.data() + used, remaining);
            if (read.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (read.status != gks::TerminalReadStatus::Data || !read.count || read.count > remaining)
            {
                return false;
            }
            used += read.count;
        }
        return used == report.size();
    }

    bool readPageStatus(gks::TerminalByteSink &sink) const
    {
        std::array<char, 5> report{};
        return readFixedReport(sink, report, std::chrono::seconds{5})
            && report.front() >= ' ' && report.front() <= '?'
            && gin.decodePosition(std::string_view{report.data() + 1, 4}).has_value();
    }

    static std::string readSettings(gks::TerminalByteSink &sink, std::string_view opcode)
    {
        std::string query = "\x1bIQ";
        query.append(opcode);
        if (!gks::writeTerminalBytes(sink, query))
        {
            return {};
        }

        constexpr std::size_t maxReport = 96;
        std::string report;
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds{2};
        while (report.size() < maxReport && std::chrono::steady_clock::now() < deadline)
        {
            char byte = 0;
            const gks::TerminalReadResult result = sink.readSome(&byte, 1);
            if (result.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (result.status != gks::TerminalReadStatus::Data || result.count != 1)
            {
                break;
            }
            if (byte != '\r' && byte != '\n')
            {
                report.push_back(byte);
            }
            else if (!report.empty())
            {
                // A non-GIN signature character can precede the two-letter opcode.
                const std::size_t offset = report.find(opcode);
                return offset <= 1 ? report.substr(offset + opcode.size()) : std::string{};
            }
        }
        return {};
    }

    bool checkPreservedSurface(gks::TerminalByteSink &sink) const
    {
        constexpr std::size_t integerSize = 3;
        const std::string view = readSettings(sink, "RA");
        const std::string_view attributes{view};
        const std::size_t surface = static_cast<std::size_t>(profile.paletteSurface);
        if (attributes.size() != 3 * integerSize ||
            decodeUnsignedReportInteger(attributes.substr(0, integerSize)) != surface)
        {
            return false;
        }

        const std::string definitions = readSettings(sink, "RD");
        const std::string_view planes{definitions};
        const std::optional<std::size_t> count = decodeUnsignedReportInteger(planes.substr(0, integerSize));
        if (!count || *count < surface || planes.size() != (*count + 1) * integerSize)
        {
            return false;
        }
        const std::optional<std::size_t> depth =
            decodeUnsignedReportInteger(planes.substr(surface * integerSize, integerSize));
        return depth && *depth <= 12 && (1 << *depth) == profile.colorCount;
    }

    static std::optional<std::size_t> decodeUnsignedReportInteger(std::string_view bytes)
    {
        if (bytes.size() != 3 || bytes[0] < ' ' || bytes[0] > '_' || bytes[1] < ' ' || bytes[1] > '_'
            || bytes[2] < '0' || bytes[2] > '?')
        {
            return std::nullopt;
        }
        return (bytes[0] - ' ') * 1024 + (bytes[1] - ' ') * 16 + (bytes[2] - '0');
    }

    static std::size_t readResidentMemory(gks::TerminalByteSink &sink, std::size_t budget)
    {
        std::array<char, 8> report{};
        if (!readFixedReport(sink, report, std::chrono::seconds{2})
            || report[0] != '2' || report[1] != 'M')
        {
            return 0;
        }
        const std::optional<std::size_t> available = decodeUnsignedReportInteger({report.data() + 2, 3});
        const std::optional<std::size_t> contiguous = decodeUnsignedReportInteger({report.data() + 5, 3});
        // The 4110 command reference reports both quantities in 16-byte units.
        return std::min({budget, available.value_or(0) * 16, contiguous.value_or(0) * 16});
    }

    static bool readSavedPixelRuns(gks::TerminalByteSink &sink, std::size_t pixels,
        std::string &reply)
    {
        // Allow one full int+ and RL header per pixel, plus framing.
        const std::size_t limit = pixels * 8 + 16;
        std::array<char, 256> chunk{};
        constexpr std::chrono::seconds idleLimit{2};
        std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + idleLimit;
        while (reply.size() < limit && std::chrono::steady_clock::now() < deadline)
        {
            const gks::TerminalReadResult read = sink.readSome(chunk.data(), chunk.size());
            if (read.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (read.status != gks::TerminalReadStatus::Data || !read.count || read.count > chunk.size())
            {
                return false;
            }
            deadline = std::chrono::steady_clock::now() + idleLimit;
            const std::string_view received(chunk.data(), read.count);
            const std::size_t eof = received.find('\x1e');
            reply.append(received.substr(0, eof));
            if (eof != std::string_view::npos)
            {
                return reply.size() <= limit;
            }
        }
        return false;
    }

    bool decodeSavedPixelRuns(std::string_view reply, Gipoint dimensions,
        Gint *colors, std::size_t stride) const
    {
        const std::size_t width = static_cast<std::size_t>(dimensions.x);
        std::vector<Gint> pixels(width * dimensions.y);
        std::size_t offset = 0;
        const unsigned int mask = (1u << profile.graphicsPlanes) - 1;
        while (!reply.empty())
        {
            if (reply.substr(0, 3) != "\x1bRL")
            {
                return false;
            }
            reply.remove_prefix(3);
            const std::optional<unsigned int> runs = gks::takeTekUnsigned(reply);
            if (!runs || *runs > reply.size())
            {
                return false;
            }
            for (unsigned int run = 0; run < *runs; ++run)
            {
                const int packedBytes = profile.extendedPixelRuns ? 6 : 3;
                const std::optional<unsigned int> code = gks::takeTekUnsigned(reply, packedBytes);
                if (!code)
                {
                    return false;
                }
                const std::size_t count = *code >> profile.graphicsPlanes;
                if (count > pixels.size() - offset)
                {
                    return false;
                }
                std::fill_n(pixels.data() + offset, count, static_cast<Gint>(*code & mask));
                offset += count;
            }
        }
        if (offset != pixels.size())
        {
            return false;
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            std::copy_n(pixels.data() + row * width, width, colors + row * stride);
        }
        return true;
    }

    static bool readPixelReply(gks::TerminalByteSink &sink, std::size_t pixels, std::string &reply)
    {
        reply.resize(pixels + 1);
        std::size_t offset = 0;
        while (offset < reply.size())
        {
            const std::size_t remaining = reply.size() - offset;
            const gks::TerminalReadResult read = sink.readSome(reply.data() + offset, remaining);
            if (read.status != gks::TerminalReadStatus::Data || !read.count || read.count > remaining)
            {
                return false;
            }
            offset += read.count;
        }
        return reply.back() == '~';
    }

    static void deleteDownloadedFont(std::string &output)
    {
        output.append("\x1bSZ");
        appendTekInteger(downloadedFontNumber, output);
        appendTekInteger(-1, output);
    }

    void downloadGlyph(const GraphicTextLayout &layout, std::string &output) const
    {
        if (!downloadedGlyphHeight.select(layout.height))
        {
            return;
        }
        downloadedFontOwned = true;
        downloadedGlyphQueued = true;
        if (!downloadedGlyphInterrupted)
        {
            deleteDownloadedFont(output);
        }
        // Define outside the workstation's view using the host stroke shape.
        constexpr Gpoint pivot{0, 3500};
        output.append("\x1bSP");
        appendAddress(pivot, output);
        output.append("\x1bSG");
        appendTekInteger(downloadedFontNumber, output);
        appendTekInteger(layout.pitch, output);
        appendTekInteger(layout.height, output);
        output.append("\x1bST");
        appendTekInteger(downloadedFontNumber, output);
        appendTekInteger('A', output);
        const Gfloat height = static_cast<Gfloat>(layout.height);
        const gks::Text glyph{pivot, {height, 0}, {0, height}, "A", {},
            {GAH_LEFT, GAV_BASE}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
        gks::forEachTextStroke(glyph, [&](const std::vector<Gpoint> &points)
        {
            appendVectorPath(points, output);
        });
        output.append("\x1bSU");
    }

    void selectGraphicTextFont(const GraphicTextLayout &layout, bool firstText,
        std::string &output) const
    {
        const bool stroke = layout.strokeFont >= 0;
        if (textState.precision.select(stroke ? 2 : 1) && (stroke || !firstText))
        {
            output.append(stroke ? "\x1bMQ2" : "\x1bMQ1");
        }
        if (stroke && textState.font.select(layout.strokeFont))
        {
            output.append("\x1bMF");
            appendTekInteger(layout.strokeFont, output);
        }
        if ((stroke || textState.slant.current()) && textState.slant.select(layout.slant))
        {
            output.append("\x1bMA");
            appendTekInteger(layout.slant, output);
            output.push_back('0');
        }
    }

    void appendPixelOperations(std::string &output) const
    {
        if (pixelOperations.select(true))
        {
            // Select surface 1 and replace its pixels.
            output.append("\x1bRU1;");
            appendTekInteger(profile.graphicsPlanes ? profile.graphicsPlanes : 4, output);
        }
    }

    void appendPixelViewport(const std::array<Gint, 4> &bounds, std::string &output) const
    {
        if (pixelViewport.select(bounds))
        {
            output.append("\x1bRS");
            appendAddress({static_cast<Gfloat>(bounds[0]), static_cast<Gfloat>(bounds[1])}, output);
            appendAddress({static_cast<Gfloat>(bounds[2]), static_cast<Gfloat>(bounds[3])}, output);
        }
    }

    void disableReportBypass(std::string &output) const
    {
        if (ginBypassDisabled.select(true))
        {
            output.append("\x1bNU0");
        }
    }

    void completePixelTransferState(bool written) const
    {
        pixelOperations.outputCompleted(written);
        pixelTransferFraming.outputCompleted(written);
        pixelViewport.outputCompleted(written);
        ginBypassDisabled.outputCompleted(written);
    }

    void appendStorageCells(const gks::CellArray &array, const Gtran &transform,
        std::string &output)
    {
        if (activeResidentId != 0)
        {
            residentUsesRasterCells = true;
            return;
        }

        gks::forEachRasterCell(array, transform, {profile.width, profile.height},
            [&](const gks::CellPixelRect &cell, Gint color) {
                if (!prepareDisplayPrimitive(color, output))
                {
                    return;
                }
                appendLineWidth(1.0f, output);
                appendLineStyle(0, output);
                for (Gint row = cell.top; row < cell.bottom; ++row)
                {
                    const Gfloat y = static_cast<Gfloat>(profile.height - 1 - row);
                    output.append("\x1bLF");
                    appendAddress({static_cast<Gfloat>(cell.left), y}, output);
                    output.append("\x1bLG");
                    appendAddress({static_cast<Gfloat>(cell.right - 1), y}, output);
                }
            });
    }

    void appendRasterCells(const gks::CellArray &array, const Gtran &transform,
        std::string &output)
    {
        gks::forEachRasterCell(array, transform, {profile.width, profile.height},
            [&](const gks::CellPixelRect &cell, Gint color)
            {
                if (activeResidentId)
                {
                    // Pixel operations bypass the display list.
                    residentUsesRasterCells = true;
                    return;
                }
                appendPixelOperations(output);
                const Gint bottom = profile.height - cell.bottom;
                const Gint top = profile.height - cell.top;
                output.append("\x1bRR");
                appendAddress({static_cast<Gfloat>(cell.left), static_cast<Gfloat>(bottom)}, output);
                appendAddress({static_cast<Gfloat>(cell.right - 1), static_cast<Gfloat>(top - 1)}, output);
                appendTekInteger(color, output);
                raster.fill(cell.left, bottom, cell.right, top, color);
            });
    }

    bool appendRasterCellRuns(const gks::CellArray &array, const Gtran &transform,
        const Glimit &bounds, Gfloat scale, std::string &output)
    {
        std::vector<PixelCellRun> runs;
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const std::optional<MappedCellPanel> panel =
                    mapCellPanel(array.cellRectangle(column, row), bounds, transform, scale);
                if (!panel)
                {
                    continue;
                }
                const std::optional<PixelCellRun> run =
                    pixelCellRun(*panel, array.colorAt(column, row), profile);
                if (!run)
                {
                    return false;
                }
                runs.push_back(*run);
            }
        }
        if (runs.size() < 2)
        {
            return false;
        }

        std::sort(runs.begin(), runs.end(), [](const PixelCellRun &first, const PixelCellRun &second)
        {
            return first.y == second.y ? first.left < second.left : first.y > second.y;
        });
        appendPixelOperations(output);
        appendPixelViewport({0, 0, profile.width - 1, profile.height - 1}, output);
        std::size_t start = 0;
        while (start < runs.size())
        {
            std::size_t end = start + 1;
            while (end < runs.size() && runs[end].y == runs[start].y
                && runs[end].left == runs[end - 1].right)
            {
                ++end;
            }
            appendPixelRunRow(runs, start, end, output);
            start = end;
        }
        return true;
    }

    void appendPixelRunRow(const std::vector<PixelCellRun> &runs, std::size_t start,
        std::size_t end, std::string &output)
    {
        const PixelCellRun &row = runs[start];
        output.append("\x1bRH");
        appendAddress({static_cast<Gfloat>(row.left), static_cast<Gfloat>(row.y)}, output);
        std::string codes;
        Gint count = 0;
        while (start < end)
        {
            const PixelCellRun &first = runs[start];
            std::size_t next = start + 1;
            while (next < end && runs[next].color == first.color)
            {
                ++next;
            }
            const Gint right = runs[next - 1].right;
            appendTekInteger((right - first.left) * cellRunColorCount + first.color, codes);
            raster.fill(first.left, row.y, right, row.y + 1, first.color);
            ++count;
            start = next;
        }
        output.append("\x1bRL");
        appendTekInteger(count, output);
        output.append(codes);
    }

    void appendCellPanel(const Grect &cell, Gint colorIndex, const Glimit &bounds,
        const Gtran &transform, Gfloat scale, std::string &output)
    {
        const std::optional<MappedCellPanel> panel = mapCellPanel(cell, bounds, transform, scale);
        if (!panel)
        {
            return;
        }

        const Gpoint &first = panel->lower;
        const Gpoint &last = panel->upper;
        appendPanel({first, {last.x, first.y}, last, {first.x, last.y}},
            -colorIndex, colorIndex, output);
        recordCell(first, last, colorIndex);
    }

    void appendMappedPanel(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint pattern, Gint colorIndex, std::string &output)
    {
        if (points.size() < 3)
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        std::vector<Gpoint> devicePoints;
        devicePoints.reserve(points.size());
        for (const Gpoint &point : points)
        {
            devicePoints.push_back(gks::mapWorkstationPoint(point, transform, scale));
        }
        raster.invalidate();
        appendPanel(devicePoints, pattern, colorIndex, output);
    }

    void appendPanel(const std::vector<Gpoint> &devicePoints, Gint pattern,
        Gint colorIndex, std::string &output)
    {
        if (!profile.panelSetup.empty() && panelMode.select(true))
        {
            output.append(profile.panelSetup);
        }
        appendLineWidth(1.0f, output);
        appendLineStyle(0, output);
        appendLineColor(colorIndex, output);
        if (panelPattern.select(pattern))
        {
            output.append("\x1bMP");
            // A nonpositive fill pattern selects a solid surface color.
            appendTekInteger(pattern, output);
        }
        gks::TekCoordinateEncoder addresses(true, profile.escapeCoordinateDel);
        output.append("\x1bLP");
        appendAddress(devicePoints.front(), output, &addresses);
        appendTekInteger(0, output);
        appendDrawCommands(devicePoints, output, addresses);
        output.append("\x1bLE");
        usedPanel = true;
    }

    static Gipoint roundedAddress(const Gpoint &point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    static std::optional<std::string> extendedRelativePath(const std::vector<Gpoint> &points)
    {
        // In 4115 coordinate mode 1, GS selects an absolute move followed
        // by relative draws. US ends the run without changing the XY format.
        std::string output(1, '\x1d');
        Gipoint previous = roundedAddress(points.front());
        gks::appendTek4115Coordinate(previous, output);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            const Gipoint next = roundedAddress(points[i]);
            const std::int64_t dx = static_cast<std::int64_t>(next.x) - previous.x;
            const std::int64_t dy = static_cast<std::int64_t>(next.y) - previous.y;
            if (std::min(dx, dy) < std::numeric_limits<Gint>::min()
                || std::max(dx, dy) > std::numeric_limits<Gint>::max())
            {
                return std::nullopt;
            }
            gks::appendTek4115Coordinate({static_cast<Gint>(dx), static_cast<Gint>(dy)}, output);
            previous = next;
        }
        output.push_back('\x1f');
        return output;
    }

    void appendAddress(const Gpoint &point, std::string &output,
        gks::TekCoordinateEncoder *addresses = nullptr) const
    {
        const Gipoint address = roundedAddress(point);
        if (extendedCoordinates)
        {
            gks::appendTek4115Coordinate(address, output);
        }
        else if (addresses && activeResidentId == 0)
        {
            addresses->append(address.x, address.y, output);
        }
        else
        {
            gks::appendTekCoordinate(address.x, address.y, true, profile.escapeCoordinateDel, output);
        }
    }

    void appendVectorPath(const std::vector<Gpoint> &devicePoints, std::string &output) const
    {
        // A new path seeds the address fields after any intervening commands
        // and never relies on fields from an earlier transport write.
        gks::TekCoordinateEncoder addresses(true, profile.escapeCoordinateDel);
        output.append("\x1bLF");
        appendAddress(devicePoints.front(), output, &addresses);
        appendDrawCommands(devicePoints, output, addresses);
    }

    void appendDrawCommands(const std::vector<Gpoint> &devicePoints, std::string &output,
        gks::TekCoordinateEncoder &addresses) const
    {
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.append("\x1bLG");
            appendAddress(devicePoints[i], output, &addresses);
        }
    }

    void selectStorageWritingMode(bool refresh, std::string &output) const
    {
        if (storageWritingMode.select(refresh))
        {
            // Segment -2 sets the mode for newly defined segments.
            output.append("\x1bSM\"");
            appendTekInteger(refresh ? 2 : 1, output);
        }
    }

    bool prepareDisplayPrimitive(Gint colorIndex, std::string &output) const
    {
        if (!profile.storageDisplay)
        {
            return true;
        }
        if (colorIndex == 0)
        {
            return false;
        }
        selectStorageWritingMode(activeResidentId != 0, output);
        return true;
    }

    void appendLineWidth(Gfloat width, std::string &output) const
    {
        if (profile.maxLineWidth == 1)
        {
            return;
        }

        const Gint pixels = static_cast<Gint>(std::clamp(std::round(width),
            1.0f, static_cast<Gfloat>(profile.maxLineWidth)));
        const Gint nativeWidth = profile.storageDisplay ? pixels - 1 : pixels;
        if (lineWidth.select(nativeWidth))
        {
            output.append("\x1bMW");
            appendTekInteger(nativeWidth, output);
        }
    }

    void appendLineStyle(Gint style, std::string &output)
    {
        if (lineStyle.select(style))
        {
            output.append("\x1bMV");
            appendTekInteger(style, output);
        }
    }

    void appendLineColor(Gint colorIndex, std::string &output)
    {
        if (!profile.storageDisplay && lineColor.select(colorIndex))
        {
            output.append("\x1bML");
            appendTekInteger(colorIndex, output);
        }
    }

    void selectPreservedPaletteMode(std::string &output)
    {
        if (!profile.preservedPaletteMode.empty() && paletteInputMode.select(true))
        {
            output.append(profile.preservedPaletteMode);
        }
    }

    void appendCoordinateMode(std::string &output) const
    {
        if (profile.selectableCoordinateMode)
        {
            output.append(extendedCoordinates ? "\x1bUX16" : "\x1bUX03");
        }
    }

    void configurePreservedSurface(std::string &output)
    {
        // SELECT CODE enters TEK syntax without redefining the active view or surface.
        output.append("\x1b%!0");
        appendCoordinateMode(output);
        for (Gint index = 0; index < profile.colorCount; ++index)
        {
            if (paletteOverrides[index])
            {
                selectPreservedPaletteMode(output);
                appendPalette(index, 1, output);
            }
        }
    }

    void configureSurfaces(std::string &output) const
    {
        if (!profile.graphicsPlanes)
        {
            output.append(profile.initializeSurface);
            return;
        }

        output.append("\x1bRD");
        appendTekInteger(profile.dialogPlanes ? 2 : 1, output);
        appendTekInteger(profile.graphicsPlanes, output);
        if (profile.dialogPlanes)
        {
            appendTekInteger(profile.dialogPlanes, output);
            // Assign the dialog to surface 2 and place it in front of view 1.
            output.append("\x1bLS2\x1bRN42112");
        }
        output.append(profile.dialogSetup);
    }

    void configure(std::string &output, bool initializeSurface)
    {
        output.append("\x1b%!0\x1bLV0");
        if (profile.storageDisplay)
        {
            output.append("\x1bKA0");
            selectStorageWritingMode(false, output);
            appendLineWidth(1.0f, output);
            appendLineStyle(0, output);
            return;
        }
        if (interactive || profile.graphicsPlanes)
        {
            output.append("\x1bKA0");
        }
        appendCoordinateMode(output);
        if (initializeSurface)
        {
            configureSurfaces(output);
        }
        output.append(profile.setup);
        if (profile.normalizedViewport.x > 0)
        {
            output.append("\x1bRV");
            appendAddress({0.0f, 0.0f}, output);
            appendAddress(profile.normalizedViewport, output);
        }
        output.append("\x1bRW");
        appendAddress({0.0f, 0.0f}, output);
        appendAddress({profile.width - 1.0f, profile.height - 1.0f}, output);
        appendLineWidth(1.0f, output);
        appendLineStyle(0, output);
        output.append("\x1bRA100");
        // Bound each palette write to the size of a four-plane map.
        constexpr Gint entriesPerCommand = 16;
        for (Gint first = 0; first < profile.colorCount; first += entriesPerCommand)
        {
            appendPalette(first, std::min(entriesPerCommand, profile.colorCount - first), output);
        }
    }

    void appendColorMix(const ColorCoordinates &color, std::string &output) const
    {
        appendTekInteger(color.first, output);
        if (!profile.grayPalette)
        {
            appendTekInteger(color.second, output);
            appendTekInteger(color.third, output);
        }
    }

    void appendPalette(Gint first, Gint count, std::string &output) const
    {
        const Gint end = first + count;
        if (first == 0 && !profile.backgroundColorCommand.empty())
        {
            output.append(profile.backgroundColorCommand);
            appendColorMix(profile.encodeColor(palette[first]), output);
            ++first;
        }
        if (first == end)
        {
            return;
        }
        output.append(profile.grayPalette ? "\x1bRG" : "\x1bTG");
        appendTekInteger(profile.paletteSurface, output);
        appendTekInteger((profile.grayPalette ? 2 : 4) * (end - first), output);
        for (Gint index = first; index < end; ++index)
        {
            appendTekInteger(index, output);
            appendColorMix(profile.encodeColor(palette[index]), output);
        }
    }

    void recordCell(const Gpoint &first, const Gpoint &last, Gint color)
    {
        raster.fill(static_cast<Gint>(std::lround(first.x)),
            static_cast<Gint>(std::lround(first.y)), static_cast<Gint>(std::lround(last.x)),
            static_cast<Gint>(std::lround(last.y)), color);
    }
    const TekColorProfile &profile;
    std::optional<Gint> selectedCopier;
    bool interactive;
    bool extendedCoordinates;
    const std::optional<gks::TekGinDevice> ginDevice;
    std::vector<Gcobundl> palette;
    std::vector<bool> paletteOverrides;
    std::size_t residentBudget;
    bool awaitingResidentMemory = false;
    bool awaitingPreservedSurface = false;
    bool preserving = false;
    Gint currentView = 1;
    std::map<Gint, Gteknativeview> nativeViews;
    std::optional<Gteknativeview> pendingNativeView;
    bool residentMemoryOwned = false;
    std::map<Gint, Gint> residentSegments;
    std::size_t residentDefinitionBytes = 0;
    bool usingResidentCopy = false;
    Gint activeResidentId = 0;
    bool residentUsesRasterCells = false;
    Gseghi activeResidentHighlighting = GNORMAL;
    Gsegdet activeResidentDetectability = GUNDETECTABLE;
    std::optional<std::size_t> residentOutputOffset;
    std::optional<std::size_t> pageBoundary;
    mutable gks::TerminalRasterShadow raster;
    bool usedPanel = false;
    gks::TerminalAttribute<Gint> lineColor;
    gks::TerminalAttribute<Gint> lineStyle;
    mutable gks::TerminalAttribute<Gint> lineWidth;
    mutable gks::TerminalAttribute<bool> storageWritingMode;
    gks::TerminalAttribute<Gint> markerSymbol;
    gks::TerminalAttribute<bool> graphicsOverstrike;
    gks::TerminalAttribute<Gint> panelPattern;
    gks::TerminalAttribute<bool> panelMode;
    gks::TerminalAttribute<bool> curveSmoothness;
    gks::TerminalAttribute<bool> paletteInputMode;
    mutable gks::TerminalAttribute<bool> pixelOperations;
    mutable gks::TerminalAttribute<bool> pixelTransferFraming;
    mutable gks::TerminalAttribute<std::array<Gint, 4>> pixelViewport;
    mutable gks::TerminalAttribute<bool> ginBypassDisabled;
    gks::TerminalAttribute<Gint> ginSignatures;
    gks::TerminalAttribute<bool> ginPickFormat;
    struct GraphicTextState
    {
        gks::TerminalAttribute<bool> initialized;
        gks::TerminalAttribute<Gint> rotation;
        gks::TerminalAttribute<std::array<Gint, 3>> geometry;
        gks::TerminalAttribute<Gint> precision;
        gks::TerminalAttribute<Gint> font;
        gks::TerminalAttribute<Gint> slant;
        gks::TerminalAttribute<Gint> color;
    };
    mutable GraphicTextState textState;
    mutable gks::TerminalAttribute<Gint> downloadedGlyphHeight;
    mutable bool downloadedFontOwned = false;
    mutable bool downloadedGlyphQueued = false;
    bool downloadedGlyphInterrupted = false;
    gks::TekGin gin;
    bool graphicsInputArmed = false;
    Gtekgincontrols ginControls{};
    Gint residentPickId = 1;
    bool rubberBandActive = false;
    bool ginAreaActive = false;
    bool nativeGinActive = false;
    bool nativePickEventActive = false;
    Gint ginFunction = 0;
    bool dialogActive = false;
    bool dialogEcho = false;
    std::string_view dialogLabel;
    std::size_t echoedLength = 0;
};
std::unique_ptr<gks::Workstation> openTekColor(
    std::unique_ptr<gks::TerminalByteSink> sink, const TekColorProfile &profile,
    gks::TerminalOpenMode mode = gks::TerminalOpenMode::Standard, bool extendedCoordinates = false,
    std::optional<gks::TekGinDevice> ginDevice = std::nullopt)
{
    const bool interactive = sink && sink->supportsRead();
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<TekColorProtocol>(profile, interactive, extendedCoordinates, ginDevice),
        std::nullopt, mode);
}
} // namespace

Gcobundl gks::realizeTek4105Color(const Gcobundl &color)
{
    const ColorCoordinates encoded = toTektronixHls(color);
    // Convert the terminal's blue-origin hue back to red-origin HSL.
    const double hueSector = ((encoded.first + 240) % 360) / 30.0;
    const double lightness = encoded.second / 100.0;
    const double amplitude = encoded.third / 100.0 * std::min(lightness, 1.0 - lightness);
    const auto component = [&](double offset) -> Gfloat {
        const double position = std::fmod(offset + hueSector, 12.0);
        const double fraction = std::max(-1.0, std::min({position - 3.0, 9.0 - position, 1.0}));
        return static_cast<Gfloat>(lightness - amplitude * fraction);
    };
    return {component(0.0), component(8.0), component(4.0)};
}

Gcobundl gks::realizeTek4111Color(const Gcobundl &color)
{
    return {fourBitRgbLevel(color.red) / 15.0f, fourBitRgbLevel(color.green) / 15.0f,
        fourBitRgbLevel(color.blue) / 15.0f};
}

Gcobundl gks::realizeTek4113Color(const Gcobundl &color)
{
    return realizeTek4111Color(color);
}

Gcobundl gks::realizeTek4112Color(const Gcobundl &color)
{
    const Gfloat gray = tek4112Gray(color) / 100.0f;
    return {gray, gray, gray};
}

Gcobundl gks::realizeTek4115Color(const Gcobundl &color)
{
    const ColorCoordinates encoded = toTek4115MachineRgb(color);
    return {encoded.first / 255.0f, encoded.second / 255.0f, encoded.third / 255.0f};
}

Gcobundl gks::realizeTek4205Color(const Gcobundl &color)
{
    const ColorCoordinates encoded = toTektronixRgb(color);
    return {encoded.first / 100.0f, encoded.second / 100.0f, encoded.third / 100.0f};
}

namespace
{
const TekColorProfile *colorProfileForModel(Gwstype type)
{
    switch (type)
    {
    case GWSTYPE_TEK4105: return &tek4105;
    case GWSTYPE_TEK4107: return &tek4107;
    case GWSTYPE_TEK4111: return &tek4111;
    case GWSTYPE_TEK4112: return &tek4112;
    case GWSTYPE_TEK4113: return &tek4113;
    case GWSTYPE_TEK4113_OPTION21: return &tek4113Option21;
    case GWSTYPE_TEK4114: return &tek4114;
    case GWSTYPE_TEK4115: return &tek4115;
    case GWSTYPE_TEK4115_OPTION22: return &tek4115Option22;
    case GWSTYPE_TEK4115_OPTION23: return &tek4115Option23;
    case GWSTYPE_TEK4116: return &tek4116;
    case GWSTYPE_TEK4205: return &tek4205;
    case GWSTYPE_TEK4207: return &tek4207;
    case GWSTYPE_TEK4208: return &tek4208;
    case GWSTYPE_TEK4209: return &tek4209;
    case GWSTYPE_TEK4224: return &tek4224;
    case GWSTYPE_TEK4225: return &tek4225;
    case GWSTYPE_TEK4235: return &tek4235;
    case GWSTYPE_TEK4235_8PLANE: return &tek4235EightPlane;
    case GWSTYPE_TEK4236: return &tek4236;
    case GWSTYPE_TEK4237: return &tek4237;
    case GWSTYPE_TEK4237_8PLANE: return &tek4237EightPlane;
    default: return nullptr;
    }
}

bool supportsGinDevice(const TekColorProfile &profile, Gwstype type, gks::TekGinDevice device)
{
    using gks::TekGinDevice;
    if (!profile.nativeRubberBand)
    {
        return false;
    }
    switch (device)
    {
    case TekGinDevice::Keyboard: return true;
    case TekGinDevice::Thumbwheels: return profile.escapeCoordinateDel;
    case TekGinDevice::Tablet0:
    case TekGinDevice::Tablet1: return type != GWSTYPE_TEK4205;
    case TekGinDevice::Mouse:
        return type == GWSTYPE_TEK4205 || type == GWSTYPE_TEK4207
            || type == GWSTYPE_TEK4208 || type == GWSTYPE_TEK4209;
    }
    return false;
}

std::optional<gks::TekGinDevice> parseGinDevice(std::string_view name)
{
    using gks::TekGinDevice;
    constexpr std::array<std::pair<std::string_view, TekGinDevice>, 5> choices{{
        {"keyboard", TekGinDevice::Keyboard}, {"thumbwheels", TekGinDevice::Thumbwheels},
        {"tablet0", TekGinDevice::Tablet0}, {"tablet1", TekGinDevice::Tablet1},
        {"mouse", TekGinDevice::Mouse}
    }};
    const auto selected = std::find_if(choices.begin(), choices.end(),
        [name](const auto &choice) { return choice.first == name; });
    return selected == choices.end() ? std::nullopt
        : std::optional<TekGinDevice>{selected->second};
}

std::unique_ptr<gks::Workstation> openColorModel(const Gconn *connection, Gwstype type,
    gks::TerminalOpenMode mode)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    if (!profile || !connection)
    {
        return nullptr;
    }
    constexpr std::string_view inputPrefix = "tek-gin:";
    std::string_view address{connection};
    if (address.substr(0, inputPrefix.size()) == inputPrefix)
    {
        address.remove_prefix(inputPrefix.size());
        const std::size_t separator = address.find('|');
        const std::optional<gks::TekGinDevice> device = parseGinDevice(address.substr(0, separator));
        if (separator == std::string_view::npos || separator + 1 == address.size()
            || !device || !supportsGinDevice(*profile, type, *device)
            || mode != gks::TerminalOpenMode::Standard)
        {
            return nullptr;
        }
        address.remove_prefix(separator + 1);
        constexpr std::string_view duplexPrefix = "duplex:";
        if (address.substr(0, duplexPrefix.size()) != duplexPrefix)
        {
            return nullptr;
        }
        std::unique_ptr<gks::TerminalByteSink> sink = gks::openTerminalByteStream(address.data());
        return sink && sink->supportsRead()
            ? openTekColor(std::move(sink), *profile, mode, false, device) : nullptr;
    }
    constexpr std::string_view extendedPrefix = "tek32:";
    const bool extended = profile->selectableCoordinateMode
        && address.substr(0, extendedPrefix.size()) == extendedPrefix;
    if (extended)
    {
        address.remove_prefix(extendedPrefix.size());
    }
    return openTekColor(gks::openTerminalByteStream(address.data()), *profile, mode, extended);
}
}

bool gks::tekSupportsSegmentCopy(Gwstype type)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile && profile->segmentCopy;
}

bool gks::tekSupportsSegmentHighlighting(Gwstype type)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile && profile->segmentHighlighting;
}

Gintlist gks::tekColorLineTypes(Gwstype type)
{
    static Gint standard[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT};
    static Gint dashed3[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_TEK_PRESET_4, GLN_TEK_PRESET_5, GLN_TEK_PRESET_6, GLN_TEK_PRESET_7};
    static Gint dashed4[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_TEK_PRESET_3, GLN_TEK_PRESET_5, GLN_TEK_PRESET_6, GLN_TEK_PRESET_7};
    static Gint dashed7[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_TEK_PRESET_3, GLN_TEK_PRESET_4, GLN_TEK_PRESET_5, GLN_TEK_PRESET_6};
    const TekColorProfile *profile = colorProfileForModel(type);
    if (!profile || !profile->rasterPresets)
    {
        return {static_cast<Gint>(std::size(standard)), standard};
    }
    switch (profile->dashedLineStyle)
    {
    case 4: return {static_cast<Gint>(std::size(dashed4)), dashed4};
    case 7: return {static_cast<Gint>(std::size(dashed7)), dashed7};
    default: return {static_cast<Gint>(std::size(dashed3)), dashed3};
    }
}

Gintlist gks::tekColorMarkerTypes(Gwstype type)
{
    static Gint markers[]{GMK_DOT, GMK_PLUS, GMK_STAR, GMK_CIRCLE, GMK_DIAGONAL_CROSS,
        GMK_TEK_SMALL_PLUS, GMK_TEK_SQUARE, GMK_TEK_DOTTED_DIAMOND,
        GMK_TEK_SQUARE_DOT, GMK_TEK_HATCHED_DIAMOND, GMK_TEK_INVERSE_PLUS};
    const TekColorProfile *profile = colorProfileForModel(type);
    return {profile && profile->rasterPresets ? static_cast<Gint>(std::size(markers)) : 5,
        markers};
}

Gtxfac gks::tekColorTextFacilities(Gwstype type)
{
    Gtxfac facilities = terminalTextFacilities();
    const TekColorProfile *profile = colorProfileForModel(type);
    if (profile && profile->extendedGraphtext)
    {
        static std::vector<Gtxfp> fonts = [] {
            const Gtxfac standard = terminalTextFacilities();
            std::vector<Gtxfp> result(standard.fp_list, standard.fp_list + standard.fps);
            result.push_back({GTXF_TEK_UK, GP_STROKE});
            result.push_back({GTXF_TEK_UK_SLANTED, GP_STROKE});
            result.push_back({GTXF_TEK_DOWNLOADED, GP_STROKE});
            return result;
        }();
        facilities.fp_list = fonts.data();
        facilities.fps = static_cast<Gint>(fonts.size());
    }
    return facilities;
}

GError gks::setTekGinControls(Workstation &workstation, const Gtekgincontrols &controls)
{
    TekColorProtocol *protocol = dynamic_cast<TekColorProtocol *>(characterTerminalProtocol(workstation));
    if (!protocol)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    const GError status = writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->writeGinControls(controls, output);
    });
    if (status == GERROR_NONE)
    {
        protocol->rememberGinControls(controls);
    }
    return status;
}

GError gks::copyTekPixels(Workstation &display, const Gpixelcopy &request, bool &changed)
{
    TekColorProtocol *target = dynamic_cast<TekColorProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->copyPixels(request, changed, output); });
}

GError gks::setTekNativeView(Workstation &workstation, const Gteknativeview &view)
{
    TekColorProtocol *protocol = dynamic_cast<TekColorProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->setNativeView(view, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

bool gks::tekSupportsNativeRubberBand(Gwstype type)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile && profile->nativeRubberBand;
}

std::unique_ptr<gks::Workstation> gks::openTekColorWithGinDevice(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type, TekGinDevice device)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile && supportsGinDevice(*profile, type, device) && sink && sink->supportsRead()
        ? openTekColor(std::move(sink), *profile, TerminalOpenMode::Standard, false, device) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openTekColorForModel(const Gconn *connection, Gwstype type)
{
    return openColorModel(connection, type, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openTekColorPreserving(const Gconn *connection, Gwstype type)
{
    return openColorModel(connection, type, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openTekColorPreservingWithSink(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile ? openTekColor(std::move(sink), *profile, TerminalOpenMode::PreservePicture) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openTek4113WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type)
{
    return openTekColor(std::move(sink), type == GWSTYPE_TEK4113_OPTION21 ? tek4113Option21 : tek4113);
}

std::unique_ptr<gks::Workstation> gks::openTek4115WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gwstype type, bool extendedCoordinates, TerminalOpenMode mode)
{
    const TekColorProfile *profile = colorProfileForModel(type);
    return profile && profile->selectableCoordinateMode
        ? openTekColor(std::move(sink), *profile, mode, extendedCoordinates)
        : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openTek4116WithSink(std::unique_ptr<TerminalByteSink> sink,
    TerminalOpenMode mode)
{
    return openTekColor(std::move(sink), tek4116, mode);
}

std::unique_ptr<gks::Workstation> gks::openTek4114WithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4114);
}

std::unique_ptr<gks::Workstation> gks::openTek4105(const Gconn *connection)
{
    return openTek4105WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4105WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4105);
}

std::unique_ptr<gks::Workstation> gks::openTek4107(const Gconn *connection)
{
    return openTekColorForModel(connection, GWSTYPE_TEK4107);
}

std::unique_ptr<gks::Workstation> gks::openTek4107WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4107);
}

std::unique_ptr<gks::Workstation> gks::openTek4111WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4111);
}

std::unique_ptr<gks::Workstation> gks::openTek4112WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4112);
}

std::unique_ptr<gks::Workstation> gks::openTek4205(const Gconn *connection)
{
    return openTekColorForModel(connection, GWSTYPE_TEK4205);
}

std::unique_ptr<gks::Workstation> gks::openTek4205WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4205);
}

std::unique_ptr<gks::Workstation> gks::openTek4237(const Gconn *connection)
{
    return openTek4237WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4237WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4237);
}

std::unique_ptr<gks::Workstation> gks::openTek4235(const Gconn *connection)
{
    return openTek4235WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4235WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4235);
}

std::unique_ptr<gks::Workstation> gks::openTek4235EightPlane(const Gconn *connection)
{
    return openTek4225(connection);
}

std::unique_ptr<gks::Workstation> gks::openTek4225(const Gconn *connection)
{
    return openTek4225WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4225WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4225);
}

std::unique_ptr<gks::Workstation> gks::openTek4224(const Gconn *connection)
{
    return openTek4224WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4224WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4224);
}

std::unique_ptr<gks::Workstation> gks::openTek4207(const Gconn *connection)
{
    return openTekColorForModel(connection, GWSTYPE_TEK4207);
}

std::unique_ptr<gks::Workstation> gks::openTek4207WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openTekColor(std::move(sink), tek4207);
}
