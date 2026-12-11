#include <gks/character_terminal.h>
#include <gks/hardcopy.h>
#include <gks/gdp.h>
#include <gks/marker.h>
#include <gks/regis.h>
#include <gks/regis_capture.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/terminal_control.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <charconv>
#include <limits>

namespace
{
constexpr std::string_view enterRegis = "\x1bP1p";
constexpr std::string_view leaveRegis = "\x1b\\";
constexpr Gint vt240ItalicFont = 5; // The corresponding shared Roman italic stroke font.
constexpr Gint vt240NumericFont = 10;
constexpr Gint numericAlphabet = 3;

struct RegisBitmapGlyph
{
    char code;
    std::string_view rows;
};

// GKS numeric annotation glyphs. ReGIS L expects the upper row first
// and the high bit on the left of each 8-by-10 cell.
constexpr std::array<RegisBitmapGlyph, 15> numericGlyphs{{
    {' ', "00,00,00,00,00,00,00,00,00,00"},
    {'+', "00,00,18,18,7E,18,18,00,00,00"},
    {'-', "00,00,00,00,7E,00,00,00,00,00"},
    {'*', "00,00,00,66,3C,66,00,00,00,00"},
    {'.', "00,00,00,00,00,00,18,18,00,00"},
    {'0', "00,3C,66,66,66,66,66,3C,00,00"},
    {'1', "00,18,38,18,18,18,18,7E,00,00"},
    {'2', "00,3C,66,06,0C,18,30,7E,00,00"},
    {'3', "00,3C,66,06,1C,06,66,3C,00,00"},
    {'4', "00,0C,1C,3C,6C,7E,0C,0C,00,00"},
    {'5', "00,7E,60,60,7C,06,66,3C,00,00"},
    {'6', "00,1C,30,60,7C,66,66,3C,00,00"},
    {'7', "00,7E,06,0C,18,30,30,30,00,00"},
    {'8', "00,3C,66,66,3C,66,66,3C,00,00"},
    {'9', "00,3C,66,66,3E,06,0C,38,00,00"}
}};

std::size_t numericGlyphIndex(char code)
{
    const auto glyph = std::find_if(numericGlyphs.begin(), numericGlyphs.end(),
        [code](const RegisBitmapGlyph &entry) { return entry.code == code; });
    return static_cast<std::size_t>(glyph - numericGlyphs.begin());
}

std::string_view linePattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return "11110000";
    case GLN_DOTTED: return "10001000";
    case GLN_DASHDOT: return "11101000";
    default: return "11111111";
    }
}

Gint vt240Intensity(const Gcobundl &color)
{
    const Gfloat lightness = 0.30f * color.red + 0.59f * color.green + 0.11f * color.blue;
    return std::clamp(static_cast<Gint>(std::lround(lightness * 100.0f)) / 25, 0, 3);
}

Gint vt330Intensity(const Gcobundl &color)
{
    const Gfloat lightness = 0.30f * color.red + 0.59f * color.green + 0.11f * color.blue;
    return std::clamp(static_cast<Gint>(lightness * 4.0f), 0, 3);
}

Gint gigiIntensity(const Gcobundl &color)
{
    const Gcobundl realized = gks::realizeGigiColor(color);
    return static_cast<Gint>(realized.blue + 2 * realized.red + 4 * realized.green);
}

enum class InteractiveReport { None, KeyPrefixed, SelectOneShot, Vk100 };
enum class Hardcopy { None, Decwriter, Monochrome, Color };

struct RegisProfile
{
    Gint width;
    Gint height;
    Gint (*intensity)(const Gcobundl &color);
    std::array<Gint, 4> lightness;
    bool polygonFill;
    InteractiveReport interactiveReport;
    const Gcobundl *colorDefaults = nullptr;
    std::size_t mapSize = 4;
    Gcobundl (*realizeColor)(const Gcobundl &color) = nullptr;
    Gint scanLinePitch = 2;
    bool pixelVectorsUseAddressUnits = false;
    std::string_view frame = enterRegis;
    std::string_view textOptions = "T(S1,D0,I0)";
    std::string_view initialWriteOptions = "W(R)";
    bool fixedColors = false;
    Gint colorGroupWidth = 1;
    bool nativePointAndCircleMarkers = false;
    bool nativeCurves = false;
    bool curvedFills = false;
    bool arcFills = false;
    std::size_t polygonVertexLimit = 0;
    Gint sixelColors = 0;
    bool sixelDrawingPage = false;
    bool graphicsTextCells = false;
    bool vt125Glyphs = false;
    bool verticalStipple = false;
    bool macrographs = false;
    Hardcopy hardcopy = Hardcopy::None;
    bool locatorRubberBandLine = false;
    bool locatorRubberBandRectangle = false;
};

struct RegisTextCell
{
    Gint size;
    Gint displayWidth;
    Gint glyphWidth;
    Gint logicalHeight;
};

std::optional<RegisTextCell> regisTextCell(const RegisProfile &profile, Gfloat physicalHeight)
{
    // The original S1-only profiles share the documented size-1 metrics.
    const Gint firstSize = profile.graphicsTextCells ? 0 : 1;
    const Gint lastSize = profile.graphicsTextCells ? 16 : 1;
    for (Gint size = firstSize; size <= lastSize; ++size)
    {
        const Gint widthScale = std::max(size, 1);
        const Gint logicalHeight = size < 2 ? 10 * (size + 1) : 15 * size;
        if (logicalHeight % profile.scanLinePitch == 0
            && std::abs(physicalHeight - logicalHeight / profile.scanLinePitch) <= 0.0001f)
        {
            return RegisTextCell{size, 9 * widthScale, 8 * widthScale, logicalHeight};
        }
    }
    return std::nullopt;
}

struct RegisTextWidths
{
    Gint display;
    Gint glyph;
    Gint advance;
    bool standard;
};

std::optional<RegisTextWidths> regisTextWidths(const RegisProfile &profile,
    const RegisTextCell &cell, const gks::Text &text)
{
    if (text.expansion == 1 && text.spacing == 0)
    {
        return RegisTextWidths{cell.displayWidth, cell.glyphWidth, cell.displayWidth, true};
    }
    if (!profile.graphicsTextCells)
    {
        return std::nullopt;
    }
    const Gfloat expanded = cell.glyphWidth * text.expansion;
    const Gfloat spacing = text.spacing * (cell.logicalHeight / profile.scanLinePitch);
    if (!(expanded >= 8 && expanded <= profile.width && spacing >= 0 && spacing <= profile.width))
    {
        return std::nullopt;
    }
    const Gint glyph = static_cast<Gint>(std::lround(expanded));
    const Gint extra = static_cast<Gint>(std::lround(spacing));
    if (glyph % 8 || std::abs(expanded - glyph) > 0.0001f
        || std::abs(spacing - extra) > 0.0001f)
    {
        return std::nullopt;
    }
    const Gint display = glyph + cell.displayWidth - cell.glyphWidth;
    return RegisTextWidths{display, glyph, display + extra, false};
}

struct RegisTextAxes
{
    Gpoint base;
    Gpoint up;
    Gint clockwiseDegrees;

    Gpoint at(const Gpoint &origin, Gfloat x, Gfloat y) const
    {
        return {origin.x + x * base.x + y * up.x, origin.y + x * base.y + y * up.y};
    }
};

std::optional<RegisTextAxes> regisTextAxes(const RegisProfile &profile,
    const gks::Text &text, Gfloat height, Gfloat scale)
{
    constexpr std::array<RegisTextAxes, 4> axes{{
        {{1, 0}, {0, 1}, 0}, {{0, -1}, {1, 0}, 90},
        {{-1, 0}, {0, -1}, 180}, {{0, 1}, {-1, 0}, 270}
    }};
    for (const RegisTextAxes &direction : axes)
    {
        if (!profile.graphicsTextCells && direction.clockwiseDegrees != 0)
        {
            break;
        }
        if (std::abs(text.base.x * scale - direction.base.x * height) <= 0.0001f
            && std::abs(text.base.y * scale - direction.base.y * height) <= 0.0001f
            && std::abs(text.up.x * scale - direction.up.x * height) <= 0.0001f
            && std::abs(text.up.y * scale - direction.up.y * height) <= 0.0001f)
        {
            return direction;
        }
    }
    return std::nullopt;
}

Gpoint regisTextAdvance(Gtxpath path, Gfloat horizontal, Gfloat vertical)
{
    switch (path)
    {
    case GTP_LEFT: return {-horizontal, 0};
    case GTP_UP: return {0, vertical};
    case GTP_DOWN: return {0, -vertical};
    default: return {horizontal, 0};
    }
}

std::string regisRelativeCoordinate(Gint value)
{
    if (value == 0)
    {
        return {};
    }
    return (value > 0 ? "+" : "") + std::to_string(value);
}

std::string regisTextSize(const RegisTextCell &cell, const RegisTextWidths &widths)
{
    if (widths.standard)
    {
        return "S" + std::to_string(cell.size);
    }
    const std::string height = std::to_string(cell.logicalHeight);
    return "S[" + std::to_string(widths.display) + "," + height
        + "],U[" + std::to_string(widths.glyph) + "," + height + "]";
}

struct RegisTextPlacement
{
    Gpoint topLeft;
    Gpoint advance;
    Gextent extent;
};

std::optional<RegisTextPlacement> regisTextPlacement(const gks::Text &text,
    const Gtran &transform, const RegisTextAxes &axes, const RegisTextCell &cell,
    const RegisTextWidths &widths, Gint scanLinePitch, Gfloat scale, bool italic)
{
    const Gfloat cellHeight = static_cast<Gfloat>(cell.logicalHeight / scanLinePitch);
    const Gfloat extra = static_cast<Gfloat>(widths.advance - widths.display);
    const Gpoint advance = regisTextAdvance(text.path, static_cast<Gfloat>(widths.advance),
        cellHeight + extra);
    const Gfloat count = static_cast<Gfloat>(text.string.size());
    const Gpoint last{(count - 1) * advance.x, (count - 1) * advance.y};
    const Glimit box{std::min(0.0f, last.x), std::max(0.0f, last.x) + widths.display,
        std::min(0.0f, last.y), std::max(0.0f, last.y) + cellHeight};
    Gtxhor horizontal = text.alignment.hor;
    if (horizontal == GAH_NORMAL)
    {
        horizontal = text.path == GTP_LEFT ? GAH_RIGHT
            : advance.y == 0 ? GAH_LEFT : GAH_CENTER;
    }
    const Gfloat reference = horizontal == GAH_CENTER ? (box.xmin + box.xmax) / 2
        : horizontal == GAH_RIGHT ? box.xmax : box.xmin;
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    Gpoint origin = axes.at(anchor, -reference, -box.ymin);
    origin = {std::round(origin.x), std::round(origin.y)};
    const auto toNdc = [&](const Gpoint &point) -> Gpoint
    {
        return {transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };
    // ReGIS pivots at the top left of the cell. Right italic can extend
    // left at the bottom, so round the logical-row shear outward.
    constexpr Gfloat tanItalicSlant = 0.414214f;
    const Gfloat overhang = italic
        ? std::ceil(tanItalicSlant * (cell.logicalHeight - scanLinePitch)) : 0;
    const std::array<Gpoint, 4> corners{{
        axes.at(origin, box.xmin - overhang, box.ymin),
        axes.at(origin, box.xmax, box.ymin),
        axes.at(origin, box.xmax, box.ymax),
        axes.at(origin, box.xmin - overhang, box.ymax)
    }};
    const auto inBounds = [](const Gpoint &point, const Glimit &bounds)
    {
        return point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax;
    };
    std::array<Gpoint, 4> ndc{};
    for (std::size_t index = 0; index < corners.size(); ++index)
    {
        ndc[index] = toNdc(corners[index]);
        if (!inBounds(ndc[index], transform.w) || (text.clip && !inBounds(ndc[index], *text.clip)))
        {
            return std::nullopt;
        }
    }
    const Gpoint next = axes.at(origin, count * advance.x, count * advance.y);
    const Gpoint topLeft = axes.at(origin, 0, cellHeight - 1);
    return RegisTextPlacement{topLeft, advance, {toNdc(next), ndc[0], ndc[1], ndc[2], ndc[3]}};
}

constexpr RegisProfile vt125 = [] {
    RegisProfile profile{gks::vt125Width, gks::vt125Height,
        gks::vt125Intensity, {0, 25, 50, 75}, false, InteractiveReport::None};
    profile.nativeCurves = true;
    profile.hardcopy = Hardcopy::Decwriter;
    profile.vt125Glyphs = true;
    profile.macrographs = true;
    return profile;
}();
constexpr RegisProfile vt125ExternalColor = [] {
    RegisProfile profile = vt125;
    profile.colorDefaults = gks::vt125ExternalColors.data();
    profile.realizeColor = gks::realizeVT125ExternalColor;
    return profile;
}();

constexpr RegisProfile vt240 = [] {
    RegisProfile profile{gks::vt240Width, gks::vt240Height,
        vt240Intensity, {0, 33, 67, 100}, true, InteractiveReport::KeyPrefixed};
    profile.nativeCurves = true;
    profile.curvedFills = true;
    profile.arcFills = true;
    profile.polygonVertexLimit = 256;
    profile.pixelVectorsUseAddressUnits = true;
    profile.sixelColors = 4;
    profile.graphicsTextCells = true;
    profile.verticalStipple = true;
    profile.macrographs = true;
    profile.hardcopy = Hardcopy::Monochrome;
    return profile;
}();

constexpr RegisProfile vt241 = [] {
    RegisProfile profile = vt240;
    profile.colorDefaults = gks::vt241Colors.data();
    profile.realizeColor = gks::realizeVT241Color;
    profile.hardcopy = Hardcopy::Color;
    return profile;
}();

constexpr RegisProfile vt330 = [] {
    RegisProfile profile = vt240;
    profile.arcFills = true;
    profile.verticalStipple = false;
    profile.polygonVertexLimit = 0;
    profile.sixelColors = 4;
    profile.sixelDrawingPage = true;
    profile.graphicsTextCells = true;
    profile.width = gks::vt330Width;
    profile.height = gks::vt330Height;
    profile.scanLinePitch = 1;
    profile.intensity = vt330Intensity;
    profile.interactiveReport = InteractiveReport::SelectOneShot;
    profile.locatorRubberBandLine = true;
    profile.locatorRubberBandRectangle = true;
    return profile;
}();

constexpr RegisProfile vt340 = [] {
    RegisProfile profile = vt330;
    profile.sixelColors = static_cast<Gint>(gks::vt340Colors.size());
    profile.colorDefaults = gks::vt340Colors.data();
    profile.realizeColor = gks::realizeVT340Color;
    profile.mapSize = gks::vt340Colors.size();
    profile.hardcopy = Hardcopy::Color;
    return profile;
}();

constexpr RegisProfile gigi = [] {
    RegisProfile profile = vt125;
    profile.width = gks::gigiWidth;
    profile.height = gks::gigiHeight;
    profile.intensity = gigiIntensity;
    profile.colorDefaults = gks::gigiColors.data();
    profile.mapSize = gks::gigiColors.size();
    profile.fixedColors = true;
    profile.vt125Glyphs = false;
    profile.macrographs = false;
    profile.colorGroupWidth = 12;
    profile.hardcopy = Hardcopy::None;
    profile.nativePointAndCircleMarkers = true;
    profile.interactiveReport = InteractiveReport::Vk100;
    profile.frame = "\x1bPp;";
    profile.textOptions = "T(S1,D0,I0,A0)";
    profile.initialWriteOptions = "W(V,A0,S0,N0)";
    return profile;
}();

std::string encodeColorMapValue(const Gcobundl &rgb)
{
    // Setting the alternate color also derives the monochrome value on VT340.
    const Gfloat high = std::max({rgb.red, rgb.green, rgb.blue});
    const Gfloat low = std::min({rgb.red, rgb.green, rgb.blue});
    const Gfloat chroma = high - low;
    const Gfloat lightness = (high + low) / 2;
    Gint hue = 0;
    Gint saturation = 0;
    if (chroma > 0)
    {
        // ReGIS locates blue at zero, red at 120 and green at 240.
        const Gfloat sector = high == rgb.red ? 2 + (rgb.green - rgb.blue) / chroma
            : high == rgb.green ? 4 + (rgb.blue - rgb.red) / chroma
            : (rgb.red - rgb.green) / chroma;
        hue = (360 + static_cast<Gint>(std::lround(60 * sector))) % 360;
        saturation = static_cast<Gint>(std::lround(100 * chroma /
            (1 - std::abs(2 * lightness - 1))));
    }
    return "AH" + std::to_string(hue)
        + "L" + std::to_string(std::lround(100 * lightness))
        + "S" + std::to_string(saturation);
}

bool parseCoordinate(std::string_view field, Gfloat &value)
{
    const char *end = field.data() + field.size();
    const std::from_chars_result result = std::from_chars(field.data(), end, value, std::chars_format::fixed);
    return result.ec == std::errc{} && result.ptr == end;
}

bool waitForAnsiCursorReport(std::string &bytes)
{
    constexpr std::string_view digits = "0123456789";
    while (bytes.compare(0, 2, "\x1b[") == 0)
    {
        const std::size_t separator = bytes.find_first_not_of(digits, 2);
        if (separator == std::string::npos)
        {
            return true;
        }
        if (separator == 2 || bytes[separator] != ';')
        {
            return false;
        }
        const std::size_t end = bytes.find_first_not_of(digits, separator + 1);
        if (end == std::string::npos)
        {
            return true;
        }
        if (end == separator + 1 || bytes[end] != 'R')
        {
            return false;
        }
        bytes.erase(0, end + 1);
    }
    return false;
}

constexpr Gint vt125MemoryHeight = 256;
constexpr Gdisplayview defaultVt125View{{0, vt125MemoryHeight - 1}, {1, 1}};

void appendVt125Scale(Gipoint zoom, std::string &output)
{
    output.append("S(S(X").append(std::to_string(zoom.x));
    output.append("Y").append(std::to_string(zoom.y)).append("))");
}

void appendVt125View(const Gdisplayview &view, const Gdisplayview *previous, std::string &output)
{
    if (!previous || view.zoom.x != previous->zoom.x || view.zoom.y != previous->zoom.y)
    {
        appendVt125Scale(view.zoom, output);
    }
    if (!previous || view.upperLeft.x != previous->upperLeft.x || view.upperLeft.y != previous->upperLeft.y)
    {
        const Gint rowAddress = 2 * (vt125MemoryHeight - 1 - view.upperLeft.y);
        output += "S[" + std::to_string(view.upperLeft.x) + ',' + std::to_string(rowAddress) + ']';
    }
}

void appendDrawingPage(Gint index, std::string &output)
{
    output.append("P(P").append(std::to_string(index)).push_back(')');
}

void appendDisplayPage(Gint index, std::string &output)
{
    output.append("S(P").append(std::to_string(index)).push_back(')');
}

constexpr Gregiswrite defaultRegisWrite{GREGIS_REPLACE, 3, {}, {}};

bool sameWriteTable(const Gregiswrite &a, const Gregiswrite &b)
{
    return std::equal(std::begin(a.patternOne), std::end(a.patternOne), std::begin(b.patternOne))
        && std::equal(std::begin(a.patternZero), std::end(a.patternZero), std::begin(b.patternZero));
}

Gint regisWritePlanes(Gint previous, Gint next, Gint mask)
{
    return (previous & ~mask) | (next & mask);
}

void appendRegisWriteTable(const Gregiswrite &settings, std::string &output)
{
    output += "W(W";
    for (Gint index = 0; index < 4; ++index)
    {
        const Gint on = regisWritePlanes(index, settings.patternOne[index], settings.planeMask);
        const Gint off = regisWritePlanes(index, settings.patternZero[index], settings.planeMask);
        output += std::to_string(index) + "(P" + std::to_string(on) + ",N" + std::to_string(off) + ')';
    }
    output += ')';
}

void appendRegisWrite(const Gregiswrite &desired, const Gregiswrite &current, std::string &output)
{
    if (desired.mode == GREGIS_CUSTOM)
    {
        if (current.mode != desired.mode || current.planeMask != desired.planeMask
            || !sameWriteTable(desired, current))
        {
            appendRegisWriteTable(desired, output);
        }
        return;
    }
    if (current.planeMask != desired.planeMask || current.mode == GREGIS_CUSTOM)
    {
        output += "W(F" + std::to_string(desired.planeMask) + ')';
    }
    if (current.mode != desired.mode)
    {
        constexpr std::array<std::string_view, 3> modes{"W(R)", "W(E)", "W(C)"};
        output.append(modes[desired.mode]);
    }
}

class RegisProtocol : public gks::TerminalProtocol, public gks::TerminalHardcopy,
    public gks::TerminalDisplayView
{
public:
    RegisProtocol(const RegisProfile &profile, bool interactive, bool secondPage = false)
        : profile(profile), interactive(interactive), raster(profile.width, profile.height),
          palette(profile.fixedColors ? 0 : profile.mapSize),
          paletteOverrides(palette.size()),
          fixedPalette(profile.fixedColors ? profile.mapSize : 0)
    {
        if (secondPage)
        {
            inactivePage.emplace(profile.width, profile.height);
        }
        for (std::size_t index = 0; index < fixedPalette.size(); ++index)
        {
            fixedPalette[index] = profile.intensity(profile.colorDefaults[index]);
        }
        constexpr std::array<Gint, 4> defaultLevels{0, 3, 1, 2};
        for (std::size_t index = 0; index < palette.size(); ++index)
        {
            palette[index] = profile.colorDefaults ? encodeColorMapValue(profile.realizeColor(profile.colorDefaults[index]))
                : "L" + std::to_string(profile.lightness[defaultLevels[index]]);
        }
    }

    GError setWriteBlink(const Ggigiblink &settings, std::string &output)
    {
        if (&profile != &gigi || preserving || graphics)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (settings.enabled != 0 && settings.enabled != 1)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const bool enabled = settings.enabled != 0;
        if (enabled != gigiBlink)
        {
            output.append(profile.frame);
            output.append(enabled ? "W(A1)" : "W(A0)");
            output.append(leaveRegis);
            pendingGigiBlink = enabled;
        }
        return GERROR_NONE;
    }

    GError setWriteControls(const Gregiswrite &desired, std::string &output)
    {
        const bool vt125Model = profile.hardcopy == Hardcopy::Decwriter;
        if ((!vt125Model && &profile != &vt240 && &profile != &vt241) || preserving || graphics)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (desired.mode < GREGIS_REPLACE || desired.mode > GREGIS_CUSTOM
            || desired.planeMask < 0 || desired.planeMask > 3)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (desired.mode == GREGIS_CUSTOM)
        {
            if (!vt125Model)
            {
                return GERROR_ESCAPE_NOT_SUPPORTED;
            }
            const auto validIndex = [](Gint index) { return index >= 0 && index <= 3; };
            if (!std::all_of(std::begin(desired.patternOne), std::end(desired.patternOne), validIndex)
                || !std::all_of(std::begin(desired.patternZero), std::end(desired.patternZero), validIndex))
            {
                return GERROR_INVALID_ESCAPE_DATA;
            }
        }
        std::string commands;
        appendRegisWrite(desired, writeControls, commands);
        if (!commands.empty())
        {
            output.append(profile.frame);
            output += commands;
            output.append(leaveRegis);
            pendingWrite = desired;
        }
        return GERROR_NONE;
    }

    GError setPages(const Gdisplaypages &desired, std::string &output)
    {
        if (!inactivePage || preserving || graphics)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (desired.drawing < 0 || desired.drawing > 1 || desired.displayed < 0 || desired.displayed > 1)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (desired.drawing == pages.drawing && desired.displayed == pages.displayed)
        {
            return GERROR_NONE;
        }
        output.append(profile.frame);
        if (desired.drawing != pages.drawing)
        {
            appendDrawingPage(desired.drawing, output);
        }
        if (desired.displayed != pages.displayed)
        {
            appendDisplayPage(desired.displayed, output);
        }
        output.append(leaveRegis);
        pendingPages = desired;
        return GERROR_NONE;
    }

    GError scrollBitmap(const Gdisplayscroll &request, bool &changed, std::string &output)
    {
        if ((&profile != &vt240 && &profile != &vt241) || graphics)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const Gipoint delta = request.delta;
        if (delta.x < -profile.width || delta.x > profile.width
            || delta.y < -profile.height || delta.y > profile.height)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (delta.x == 0 && delta.y == 0)
        {
            return GERROR_NONE;
        }
        const auto relative = [](Gint value)
        {
            return value >= 0 ? "+" + std::to_string(value) : std::to_string(value);
        };
        output.append(profile.frame);
        output += "S[" + relative(-delta.x) + ',' + relative(profile.scanLinePitch * delta.y) + ']';
        output.append(leaveRegis);
        raster.scroll(delta);
        changed = true;
        return GERROR_NONE;
    }

    GError setDisplayView(const Gdisplayview &view, std::string &output) override
    {
        if (profile.hardcopy != Hardcopy::Decwriter || preserving || graphics)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (view.zoom.x < 1 || view.zoom.x > 2 || view.zoom.y < 1 || view.zoom.y > 2
            || view.upperLeft.x < 0 || view.upperLeft.x >= profile.width
            || view.upperLeft.y < 0 || view.upperLeft.y >= vt125MemoryHeight)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const Gdisplayview current = vt125View.value_or(defaultVt125View);
        std::string changes;
        appendVt125View(view, &current, changes);
        if (!changes.empty())
        {
            output.append(profile.frame);
            output += changes;
            output.append(leaveRegis);
            pendingVt125View = view;
        }
        return GERROR_NONE;
    }

    bool supportsRequests() const override { return interactive; }
    bool supportsContinuousInput() const override { return interactive; }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        graphics = gks::usesGraphicsCursor(prompt.function);
        stroke = prompt.function == GFN_REQUEST_STROKE;
        echo = prompt.echo == GECHO;
        awaitingPosition = false;
        trigger = false;
        cursor = {std::clamp((prompt.area.xmin + prompt.area.xmax) / 2,
                      0.0f, static_cast<Gfloat>(profile.width - 1)),
            std::clamp((prompt.area.ymin + prompt.area.ymax) / 2,
                0.0f, static_cast<Gfloat>(profile.height - 1))};
        // DEC interactive reporting displays crosshairs and only a local
        // keystroke can release it. Keep nonblocking and no-echo input host driven.
        const bool rubberBand = prompt.function == GFN_REQUEST_LOCATOR
            && (prompt.promptEchoType == 4 || prompt.promptEchoType == 5);
        if (rubberBand && prompt.initialPosition)
        {
            cursor = {std::clamp(prompt.initialPosition->x, 0.0f, profile.width - 1.0f),
                std::clamp(prompt.initialPosition->y, 0.0f, profile.height - 1.0f)};
        }
        nativeRubberBand = rubberBand && !drawingHidden() && canUseNativeRubberBand(prompt)
            ? prompt.promptEchoType : 0;
        nativeReport = graphics && echo && !prompt.continuous && (!rubberBand || nativeRubberBand)
            && profile.interactiveReport != InteractiveReport::None;
        if (nativeReport)
        {
            requestInteractivePosition(output);
        }
        else if (graphics && echo)
        {
            positionCursor(false, output);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (!graphics)
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (trigger)
        {
            trigger = false;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if ((profile.interactiveReport == InteractiveReport::Vk100 && waitForAnsiCursorReport(bytes))
            || bytes.empty())
        {
            return std::nullopt;
        }
        if (bytes.front() == '\x03')
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (awaitingPosition)
        {
            if (nativeReport && profile.interactiveReport == InteractiveReport::Vk100
                && bytes.front() == '\r')
            {
                // DEL in host-initiated locator mode reports CR by itself.
                bytes.erase(0, 1);
                awaitingPosition = false;
                return InputEvent{InputEventKind::Break, {}};
            }
            return decodePosition(bytes, output);
        }
        if (bytes.front() == '\x1b')
        {
            return moveCursor(bytes, output);
        }
        const char key = bytes.front();
        bytes.erase(0, 1);
        if (key == '\r' || key == '\n' || key == ' ')
        {
            finishPosition = !stroke || key != ' ';
            awaitingPosition = true;
            positionCursor(true, output);
        }
        return InputEvent{InputEventKind::Key, {}, key};
    }

    void setInputEcho(GFunction request, const std::optional<gks::InputEcho> &frame,
        std::string &output) override
    {
        if (request != GFN_REQUEST_LOCATOR || nativeRubberBand)
        {
            return;
        }
        std::string next;
        if (frame && frame->paths.size() == 1)
        {
            const gks::EchoPath &path = frame->paths.front();
            if (path.line.width <= 1 && !path.filled)
            {
                next = makeLocatorEcho(path, frame->area);
            }
        }
        if (next != locatorEcho)
        {
            output += locatorEcho;
            output += next;
            locatorEcho = std::move(next);
        }
    }

    void endInput(std::string &output) override
    {
        setInputEcho(GFN_REQUEST_LOCATOR, std::nullopt, output);
        if (nativeRubberBand)
        {
            output.append(profile.frame);
            output.append("S(C(I0))P(E)");
        }
        if (graphics)
        {
            output.append(leaveRegis);
            if (drawingHidden())
            {
                output.append(profile.frame);
                appendDrawingPage(pages.drawing, output);
                output.append(leaveRegis);
            }
        }
        nativeRubberBand = 0;
        graphics = false;
        awaitingPosition = false;
        trigger = false;
    }

    void open(std::string &output) override
    {
        configure(output);
        clear(output);
    }

    bool openPreserving(std::string &output) override
    {
        preserving = true;
        configure(output);
        return true;
    }

    void outputCompleted(bool written) override
    {
        if (written && pendingVt125View)
        {
            vt125View = pendingVt125View;
        }
        pendingVt125View.reset();
        raster.outputCompleted(written);
        if (pendingPages && written)
        {
            if (pendingPages->drawing != pages.drawing)
            {
                std::swap(raster, *inactivePage);
            }
            pages = *pendingPages;
        }
        pendingPages.reset();
        if (pendingWrite && written)
        {
            writeControls = *pendingWrite;
        }
        pendingWrite.reset();
        if (pendingGigiBlink && written)
        {
            gigiBlink = *pendingGigiBlink;
            gigiBlinkUsed = gigiBlinkUsed || gigiBlink;
        }
        pendingGigiBlink.reset();
        intensity.outputCompleted(written);
        background.outputCompleted(written);
        pattern.outputCompleted(written);
        textAlphabet.outputCompleted(written);
        stippleMask.outputCompleted(written);
        cachedMacrograph.outputCompleted(written);
        sixelFixedOrigin.outputCompleted(written);
        if (!written)
        {
            previousVector.clear();
        }
        for (gks::TerminalAttribute<bool> &glyph : loadedNumericGlyphs)
        {
            glyph.outputCompleted(written);
        }
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        if (profile.fixedColors)
        {
            fixedPalette[index] = profile.intensity(color);
            return;
        }

        const std::string desired = profile.colorDefaults ? encodeColorMapValue(profile.realizeColor(color))
            : "L" + std::to_string(profile.lightness[profile.intensity(color)]);
        if (palette[index] != desired || (preserving && !paletteOverrides[index]))
        {
            palette[index] = desired;
            paletteOverrides[index] = true;
            output.append(profile.frame);
            appendMapEntry(index, output);
            output.append(leaveRegis);
        }
    }
    void clear(std::string &output) override
    {
        locatorEcho.clear();
        raster.clear();
        if (drawingHidden())
        {
            // Shade the drawing page in place. Screen erase targets the visible screen.
            beginShadedFill(0, output);
            appendShadedSpan(0, profile.width - 1, profile.height - 1, 0, output);
            output.append(leaveRegis);
            return;
        }
        output.append(profile.frame);
        if (profile.fixedColors)
        {
            selectBackground(output);
        }
        else if (preserving)
        {
            output.append("S(I0)");
        }
        output.append("S(E)");
        output.append(leaveRegis);
    }

    void resynchronize(std::string &output) override
    {
        output.append(leaveRegis);
        configure(output);
    }

    void close(std::string &output) override
    {
        const bool resetPages = pages.drawing != 0 || pages.displayed != 0;
        const bool resetWrite = writeControls.mode != GREGIS_REPLACE || writeControls.planeMask != 3;
        if (resetPages || vt125View || macrographOwned || resetWrite || gigiBlink)
        {
            output.append(profile.frame);
        }
        if (gigiBlink)
        {
            output.append("W(A0)");
        }
        if (resetWrite)
        {
            appendRegisWrite(defaultRegisWrite, writeControls, output);
        }
        if (resetPages)
        {
            appendDrawingPage(0, output);
            appendDisplayPage(0, output);
        }
        if (vt125View)
        {
            appendVt125View(defaultVt125View, &*vt125View, output);
        }
        if (macrographOwned)
        {
            output.append("@:Z@;");
        }
        output.append(leaveRegis);
        if (usedFixedSixelOrigin)
        {
            output.append("\x1b[?80l");
        }
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint colorIndex, std::string &output,
        [[maybe_unused]] Gfloat widthScale) override
    {
        raster.invalidate();
        appendVector(points, lineType, colorIndex, output);
    }

    void appendVector(const std::vector<Gpoint> &points, Gint lineType,
        Gint colorIndex, std::string &output) const
    {
        beginVector(points.front(), lineType, colorIndex, output);
        const bool cacheCandidate = profile.macrographs && !preserving
            && points.size() >= 4 && points.size() <= 40;
        std::string vector{"V"};
        if (profile.nativePointAndCircleMarkers && points.size() == 2
            && std::lround(points.front().x) == std::lround(points.back().x)
            && std::lround(points.front().y) == std::lround(points.back().y))
        {
            vector.append("[]");
        }
        else
        {
            for (std::size_t index = 1; index < points.size(); ++index)
            {
                appendVectorPosition(points[index - 1], points[index], vector);
            }
            const std::string pixels = pixelVectorPath(points);
            if (!pixels.empty() && pixels.size() < vector.size())
            {
                vector = pixels;
            }
        }
        if (cacheCandidate)
        {
            appendVectorMacrograph(vector, output);
        }
        else
        {
            output.append(vector);
        }
        output.append(leaveRegis);
    }

    void appendVectorMacrograph(const std::string &vector, std::string &output) const
    {
        // A normal open can borrow one bounded slot. Only absolute vector
        // endpoints are stored, so the preceding position and pen state
        // still come from the current primitive.
        constexpr std::size_t minimumBytes = 24;
        constexpr std::size_t maximumBytes = 256;
        if (!profile.macrographs || preserving
            || vector.size() < minimumBytes || vector.size() > maximumBytes)
        {
            output.append(vector);
            return;
        }
        if (cachedMacrograph.current() == vector)
        {
            output.append("@Z");
            return;
        }
        if (previousVector == vector)
        {
            cachedMacrograph.select(vector);
            output.append("@:Z").append(vector).append("@;@Z");
            macrographOwned = true;
            return;
        }
        previousVector = vector;
        output.append(vector);
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        return stroke.width <= 1 && appendGdp(curve, transform, clip, stroke, false, output);
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform, const gks::FillArea &area,
        std::string &output) override
    {
        if (area.interior == GSOLID && shadeCircle(curve, transform, area, output))
        {
            return true;
        }
        const bool circularArcFill = curve.identifier == GGDP_CHORD || curve.identifier == GGDP_SECTOR;
        if (area.interior != GHOLLOW && (area.interior != GSOLID || !profile.curvedFills
                || (circularArcFill && !profile.arcFills)))
        {
            return false;
        }
        return appendGdp(curve, transform, area.clip ? &*area.clip : nullptr,
            {GLN_SOLID, area.colorIndex, 1}, area.interior == GSOLID, output);
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT && !(profile.nativePointAndCircleMarkers && type == GMK_CIRCLE))
        {
            return false;
        }
        if (!profile.nativePointAndCircleMarkers)
        {
            polyline({point, point}, GLN_SOLID, colorIndex, output, 1.0f);
            return true;
        }
        raster.invalidate();
        beginVector(point, GLN_SOLID, colorIndex, output);
        if (type == GMK_DOT)
        {
            output.append("V[]");
        }
        else
        {
            output.append("C[+" + std::to_string(static_cast<Gint>(gks::nominalMarkerRadius)) + "]");
        }
        output.append(leaveRegis);
        return true;
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat height = std::hypot(text.up.x, text.up.y) * scale;
        const std::optional<RegisTextCell> cell = regisTextCell(profile, height);
        const std::optional<RegisTextAxes> axes = regisTextAxes(profile, text, height, scale);
        const bool italic = profile.graphicsTextCells && text.font.font == vt240ItalicFont;
        const bool bitmap = (profile.graphicsTextCells || profile.vt125Glyphs)
            && text.font.font == vt240NumericFont;
        if ((text.font.font != 1 && !italic && !bitmap) || text.font.prec != GP_STRING || text.alignment.ver != GAV_BOTTOM
            || (!profile.graphicsTextCells && text.path != GTP_RIGHT) || !cell || !axes
            || (italic && (text.path != GTP_RIGHT || axes->clockwiseDegrees != 0))
            || text.string.empty() || text.string.size() > 80
            || !std::all_of(text.string.begin(), text.string.end(),
                [](char character) { return character >= ' ' && character <= '~'; }))
        {
            return false;
        }

        if (bitmap && (preserving || text.path != GTP_RIGHT || axes->clockwiseDegrees != 0
                || !std::all_of(text.string.begin(), text.string.end(), [](char character) {
                    return numericGlyphIndex(character) != numericGlyphs.size();
                })))
        {
            return false;
        }
        const std::optional<RegisTextWidths> widths = regisTextWidths(profile, *cell, text);
        if (!widths)
        {
            return false;
        }
        const std::optional<RegisTextPlacement> placement = regisTextPlacement(text, transform,
            *axes, *cell, *widths, profile.scanLinePitch, scale, italic);
        if (!placement)
        {
            return false;
        }
        extent = placement->extent;
        if (output)
        {
            raster.invalidate();
            output->append(profile.frame);
            selectIntensity(text.colorIndex, *output);
            selectPattern(GLN_SOLID, *output);
            if (profile.graphicsTextCells || (profile.vt125Glyphs && (bitmap || usedVt125Alphabet)))
            {
                selectTextAlphabet(bitmap, text.string, *output);
            }
            *output += 'P';
            appendPosition(placement->topLeft, *output);
            appendTextOptions(*cell, *widths, *axes, placement->advance, text.path, italic, *output);
            *output += '"';
            for (char character : text.string)
            {
                *output += character;
                if (character == '"')
                {
                    *output += character;
                }
            }
            *output += '"';
            output->append(leaveRegis);
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }
    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const bool stipple = area.indexedPattern && (profile.vt125Glyphs || profile.verticalStipple)
            && !preserving
            && area.interior == GPATTERN && !area.curve;
        if ((!stipple && (area.indexedPattern || area.interior != GSOLID))
            || area.points.size() < 3)
        {
            return false;
        }
        const auto inside = [](const Gpoint &point, const Glimit &bounds) {
            return point.x >= bounds.xmin && point.x <= bounds.xmax
                && point.y >= bounds.ymin && point.y <= bounds.ymax;
        };
        if (!std::all_of(area.points.begin(), area.points.end(), [&](const Gpoint &point) {
                return inside(point, transform.w) && (!area.clip || inside(point, *area.clip));
            }))
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        std::vector<Gpoint> vertices;
        vertices.reserve(area.points.size());
        for (const Gpoint &point : area.points)
        {
            const Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
            if (profile.polygonVertexLimit && !stipple)
            {
                const Gpoint pixel{std::round(device.x), std::round(device.y)};
                if (vertices.empty() || !samePixel(vertices.back(), pixel))
                {
                    vertices.push_back(pixel);
                }
            }
            else
            {
                vertices.push_back(device);
            }
        }
        if (stipple)
        {
            return shadeGlyphStipple(area, transform, scale, vertices, output);
        }
        const bool denseContour = profile.polygonVertexLimit
            && vertices.size() >= profile.polygonVertexLimit;
        if (shadeRectangle(vertices, area.colorIndex, output)
            || (!area.curve && !denseContour && shadePolygon(area, transform, output)))
        {
            return true;
        }
        if (!profile.polygonFill || (profile.polygonVertexLimit && !validNativeContour(vertices)))
        {
            return false;
        }
        raster.invalidate();
        output.append(profile.frame);
        selectIntensity(area.colorIndex, output);
        selectPattern(GLN_SOLID, output);
        output += 'P';
        appendPosition(vertices.front(), output);
        output.append("F(V(B)");
        for (std::size_t index = 1; index < vertices.size(); ++index)
        {
            appendPosition(vertices[index], output);
        }
        output.append("(E))");
        output.append(leaveRegis);
        return true;
    }
    GError validateCopy([[maybe_unused]] const gks::TerminalByteSink &sink,
        const Ghardcopy &request) const override
    {
        const bool descriptor = profile.interactiveReport == InteractiveReport::Vk100;
        if ((!descriptor && profile.hardcopy == Hardcopy::None) || request.destination != GHC_PRINTER)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        constexpr Gint modes = GHC_COMPRESSED | GHC_EXPANDED;
        const Gint mode = request.options & modes;
        const bool setOffset = request.options & GHC_SET_PAPER_OFFSET;
        if (request.copies != 1 || request.unit != 0 || mode == modes
            || (request.options & ~(modes | GHC_SET_PAPER_OFFSET))
            || ((request.paperOffset.x || request.paperOffset.y) && !setOffset))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (descriptor)
        {
            const bool fullWidth = !request.dimensions.x
                || (request.upperLeft.x == 0 && request.dimensions.x == profile.width);
            return request.options == 0 && fullWidth ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
        }
        if (mode && profile.hardcopy == Hardcopy::Decwriter)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        return GERROR_NONE;
    }

    GError copyPicture(gks::TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, [[maybe_unused]] std::string &queuedInput) override
    {
        const bool descriptor = profile.interactiveReport == InteractiveReport::Vk100;
        std::string command = descriptor ? "" : "\x1b[?0i";
        if (request.options & (GHC_COMPRESSED | GHC_EXPANDED))
        {
            if (profile.scanLinePitch == 1)
            {
                command.append("\x1b[?47l");
            }
            command.append(request.options & GHC_EXPANDED ? "\x1b[?43h" : "\x1b[?43l");
        }
        command.append(profile.frame);
        command += "S(H";
        const bool setOffset = request.options & GHC_SET_PAPER_OFFSET;
        if (setOffset)
        {
            command += "(P[" + std::to_string(request.paperOffset.x) + ','
                + std::to_string(request.paperOffset.y) + "])";
        }
        if (request.dimensions.x)
        {
            appendHardcopyRegion(request.upperLeft, request.dimensions, command);
        }
        command += ')';
        if (setOffset && !request.dimensions.x && profile.hardcopy == Hardcopy::Decwriter)
        {
            // On the VT125 the P option alone only sets the offset.
            command += "S(H)";
        }
        command.append(leaveRegis);
        if (!gks::writeTerminalBytes(sink, command))
        {
            std::string recovery(leaveRegis);
            if (!descriptor)
            {
                recovery.append("\x1b[?0i");
            }
            gks::writeTerminalBytes(sink, recovery);
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        result.completion = GHC_SUBMITTED;
        return GERROR_NONE;
    }

    void appendHardcopyRegion(Gipoint origin, Gipoint size, std::string &command) const
    {
        const Gint top = profile.scanLinePitch * (profile.height - 1 - origin.y);
        const Gint bottom = top + profile.scanLinePitch * size.y - 1;
        if (profile.interactiveReport == InteractiveReport::Vk100)
        {
            command += "[," + std::to_string(top) + "][," + std::to_string(bottom) + ']';
            return;
        }
        command += '[' + std::to_string(origin.x) + ',' + std::to_string(top) + ']';
        command += '[' + std::to_string(origin.x + size.x - 1) + ',' + std::to_string(bottom) + ']';
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        if (preserving || profile.hardcopy == Hardcopy::None)
        {
            return false;
        }
        if (&profile == &vt125 && format == GPIXEL_INDEX)
        {
            return true;
        }
        return format == (profile.hardcopy == Hardcopy::Color ? GPIXEL_RGB : GPIXEL_MASK);
    }

    bool readDevicePixelsFromStream(gks::TerminalByteSink &sink, const Gpixelread &request,
        Gint *pixels, std::string &queuedInput) const override
    {
        if (&profile == &vt125 && request.format == GPIXEL_INDEX)
        {
            return readVt125Indices(sink, request, pixels, queuedInput);
        }
        const bool decwriter = profile.hardcopy == Hardcopy::Decwriter;
        const bool color = profile.hardcopy == Hardcopy::Color;
        const bool vt300 = profile.scanLinePitch == 1;
        std::string command = "\x1b[?2i";
        if (!decwriter)
        {
            command += color ? "\x1b[?44h\x1b[?45h\x1b[?46h" : "\x1b[?44l\x1b[?46l";
            if (vt300)
            {
                command += "\x1b[?47l";
            }
        }
        command.append(profile.frame);
        const bool scaledVt125 = vt125View && (vt125View->zoom.x != 1 || vt125View->zoom.y != 1);
        if (scaledVt125)
        {
            appendVt125Scale(defaultVt125View.zoom, command);
        }
        command += "S(H";
        appendHardcopyRegion(request.upperLeft, request.dimensions, command);
        command += ')';
        command.append(leaveRegis);

        const gks::RegisHardcopyEncoding encoding = decwriter ? gks::RegisHardcopyEncoding::Decwriter
            : vt300 ? gks::RegisHardcopyEncoding::SixelLevel2 : gks::RegisHardcopyEncoding::Sixel;
        // Return hardcopy controls to the standard settings for this profile.
        std::string restore;
        if (scaledVt125)
        {
            restore.append(profile.frame);
            appendVt125Scale(vt125View->zoom, restore);
            restore.append(leaveRegis);
        }
        if (color)
        {
            restore += vt300 ? "\x1b[?44l\x1b[?46l" : "\x1b[?44l\x1b[?45l\x1b[?46l";
        }
        restore += "\x1b[?0i";

        const bool sent = gks::writeTerminalBytes(sink, command);
        std::optional<std::vector<Gint>> received;
        if (sent)
        {
            try
            {
                received = gks::readRegisHardcopy(sink, request, encoding, queuedInput);
            }
            catch (const std::bad_alloc &)
            {
                // Complete the routing transaction before reporting the read error.
            }
        }
        else
        {
            gks::writeTerminalBytes(sink, leaveRegis);
        }
        const bool restored = gks::writeTerminalBytes(sink, restore);
        if (!received || !restored)
        {
            return false;
        }
        std::copy(received->begin(), received->end(), pixels);
        return true;
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return raster.read(upperLeft, dimensions, colors, stride);
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        if (profile.sixelColors && writeControls.mode == GREGIS_REPLACE && writeControls.planeMask == 3
            && (!profile.sixelDrawingPage || (!preserving && !drawingHidden()))
            && appendSixelImage(array, transform, output))
        {
            return;
        }
        const Gint bottomRow = profile.height - 1;
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, scale, profile.width, profile.height);
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, bottomRow, bounds);
                if (!cell)
                {
                    continue;
                }
                const Gint color = array.colorAt(column, row);
                for (Gint scanline = cell->top; scanline < cell->bottom; ++scanline)
                {
                    const Gfloat y = static_cast<Gfloat>(bottomRow - scanline);
                    appendVector({{static_cast<Gfloat>(cell->left), y},
                        {static_cast<Gfloat>(cell->right - 1), y}}, GLN_SOLID, color, output);
                }
                rememberCell(*cell, color);
            }
        }
    }

private:
    bool drawingHidden() const { return pages.drawing != pages.displayed; }

    void temporarilySelectVisiblePage(std::string &output) const
    {
        if (drawingHidden())
        {
            appendDrawingPage(pages.displayed, output);
        }
    }

    void restoreDrawingPage(std::string &output) const
    {
        if (drawingHidden())
        {
            appendDrawingPage(pages.drawing, output);
        }
    }

    bool readVt125Indices(gks::TerminalByteSink &sink, Gpixelread request,
        Gint *pixels, std::string &queuedInput) const
    {
        // VT125 printer output marks each pixel whose mapped monochrome
        // intensity is nonzero. Map one index bit to lightness per pass.
        constexpr std::array<std::string_view, 2> maps{
            "S(M0(L0)1(L100)2(L0)3(L100))", "S(M0(L0)1(L0)2(L100)3(L100))"};
        request.format = GPIXEL_MASK;
        std::string region = "S(H";
        appendHardcopyRegion(request.upperLeft, request.dimensions, region);
        region += ')';
        region.append(leaveRegis);
        std::array<std::optional<std::vector<Gint>>, maps.size()> planes;
        const bool scaled = vt125View && (vt125View->zoom.x != 1 || vt125View->zoom.y != 1);

        std::string restore(profile.frame);
        for (Gint index = 0; index < profile.mapSize; ++index)
        {
            appendMapEntry(index, restore);
        }
        if (scaled)
        {
            appendVt125Scale(vt125View->zoom, restore);
        }
        restore.append(leaveRegis);
        restore.append("\x1b[?0i");
        try
        {
            for (std::size_t bit = 0; bit < maps.size(); ++bit)
            {
                std::string command = bit == 0 ? "\x1b[?2i" : "";
                command.append(profile.frame);
                if (scaled && bit == 0)
                {
                    appendVt125Scale(defaultVt125View.zoom, command);
                }
                command.append(maps[bit]);
                command += region;
                if (!gks::writeTerminalBytes(sink, command))
                {
                    gks::writeTerminalBytes(sink, leaveRegis);
                    break;
                }
                planes[bit] = gks::readRegisHardcopy(sink, request,
                    gks::RegisHardcopyEncoding::Decwriter, queuedInput);
                if (!planes[bit])
                {
                    break;
                }
            }
        }
        catch (const std::bad_alloc &)
        {
            // Restore the prior map and printer route before returning the error.
        }
        const bool restored = gks::writeTerminalBytes(sink, restore);
        if (!restored || !planes[0] || !planes[1])
        {
            return false;
        }
        std::transform(planes[0]->begin(), planes[0]->end(), planes[1]->begin(), pixels,
            [](Gint low, Gint high) { return low | (high << 1); });
        return true;
    }

    void appendTextOptions(const RegisTextCell &cell, const RegisTextWidths &widths,
        const RegisTextAxes &axes, const Gpoint &advance, Gtxpath path, bool italic, std::string &output) const
    {
        if (path == GTP_RIGHT && axes.clockwiseDegrees == 0 && cell.size == 1 && widths.standard && !italic)
        {
            output.append(profile.textOptions);
            return;
        }
        const std::string size = regisTextSize(cell, widths);
        if (path != GTP_RIGHT || axes.clockwiseDegrees != 0)
        {
            // Separate the spacing basis from glyph rotation. Vertical offsets use logical rows.
            const Gpoint delta = axes.at({}, advance.x, advance.y);
            output.append("T(D0," + size + ",D" + std::to_string(axes.clockwiseDegrees)
                + ",I0)[" + regisRelativeCoordinate(static_cast<Gint>(delta.x))
                + "," + regisRelativeCoordinate(static_cast<Gint>(-delta.y * profile.scanLinePitch)) + "]");
            return;
        }
        output.append("T(" + size + (italic ? ",D0,I-22)" : ",D0,I0)"));
        if (!widths.standard)
        {
            output.append("[" + std::to_string(widths.advance) + ",]");
        }
    }

    void selectTextAlphabet(bool bitmap, std::string_view label, std::string &output) const
    {
        // A regular open owns the graphics alphabet slot. A preserving
        // open takes the stroke path and leaves all resident glyphs intact.
        if (bitmap)
        {
            for (char character : label)
            {
                const std::size_t index = numericGlyphIndex(character);
                if (loadedNumericGlyphs[index].select(true))
                {
                    appendGlyph(character, numericGlyphs[index].rows, output);
                }
            }
        }
        selectAlphabet(bitmap ? numericAlphabet : 0, output);
    }

    void appendGlyph(char character, std::string_view rows, std::string &output) const
    {
        output.append("L(A" + std::to_string(numericAlphabet) + "\"GKSNum\")\"");
        output += character;
        output += '"';
        output.append(rows);
        output += ';';
    }

    void selectAlphabet(Gint alphabet, std::string &output) const
    {
        usedVt125Alphabet = usedVt125Alphabet || (profile.vt125Glyphs && alphabet != 0);
        if (textAlphabet.select(alphabet))
        {
            output.append("T(A" + std::to_string(alphabet) + ")");
        }
    }

    void applyCellWrite(Gint left, Gint bottom, Gint right, Gint top, Gint color, Gint colorGroupWidth = 1)
    {
        if (writeControls.planeMask == 0)
        {
            return;
        }
        if (writeControls.planeMask == 3 && (writeControls.mode == GREGIS_REPLACE
            || writeControls.mode == GREGIS_ERASE))
        {
            raster.fill(left, bottom, right, top, writeControls.mode == GREGIS_ERASE ? 0 : color,
                colorGroupWidth);
            return;
        }
        raster.transform(left, bottom, right, top, [&](Gint oldIndex)
        {
            if (oldIndex < 0)
            {
                return oldIndex;
            }
            Gint newIndex = color;
            switch (writeControls.mode)
            {
            case GREGIS_ERASE: newIndex = 0; break;
            case GREGIS_COMPLEMENT: newIndex = oldIndex ^ 3; break;
            case GREGIS_CUSTOM: newIndex = writeControls.patternOne[oldIndex]; break;
            default: break;
            }
            return regisWritePlanes(oldIndex, newIndex, writeControls.planeMask);
        });
    }

    void rememberCell(const gks::CellPixelRect &cell, Gint index)
    {
        applyCellWrite(cell.left, profile.height - cell.bottom, cell.right,
            profile.height - cell.top, index, profile.colorGroupWidth);
    }

    static void appendSixelRun(Gint count, char sixel, std::string &output)
    {
        while (count > 3)
        {
            const Gint repeat = std::min(count, 255);
            output += '!';
            output += std::to_string(repeat);
            output += sixel;
            count -= repeat;
        }
        output.append(static_cast<std::size_t>(count), sixel);
    }

    void appendSixelPlane(const std::vector<Gint> &pixels, Gint band,
        Gint left, Gint right, Gint color, std::string &plane) const
    {
        Gint count = left;
        char current = '?';
        for (Gint x = left; x < right; ++x)
        {
            unsigned int mask = 0;
            for (Gint bit = 0; bit < 6; ++bit)
            {
                if (band + bit < profile.height
                    && pixels[(band + bit) * profile.width + x] == color)
                {
                    mask |= 1u << bit;
                }
            }
            const char next = static_cast<char>('?' + mask);
            if (next != current)
            {
                appendSixelRun(count, current, plane);
                current = next;
                count = 0;
            }
            ++count;
        }
        // Trailing transparent columns need no transmission.
        if (current != '?')
        {
            appendSixelRun(count, current, plane);
        }
    }

    bool appendSixelImage(const gks::CellArray &array, const Gtran &transform,
        std::string &output)
    {
        std::vector<std::pair<gks::CellPixelRect, Gint>> cells;
        gks::CellPixelRect image{profile.width, profile.height, 0, 0};
        bool indexed = true;
        gks::forEachRasterCell(array, transform, {profile.width, profile.height},
            [&](const gks::CellPixelRect &cell, Gint color)
            {
                indexed = indexed && color >= 0 && color < profile.sixelColors;
                cells.emplace_back(cell, color);
                image.left = std::min(image.left, cell.left);
                image.top = std::min(image.top, cell.top);
                image.right = std::max(image.right, cell.right);
                image.bottom = std::max(image.bottom, cell.bottom);
            });
        if (cells.empty() || !indexed)
        {
            return false;
        }

        std::vector<Gint> pixels(static_cast<std::size_t>(profile.width) * profile.height, -1);
        for (const std::pair<gks::CellPixelRect, Gint> &entry : cells)
        {
            const gks::CellPixelRect &cell = entry.first;
            for (Gint row = cell.top; row < cell.bottom; ++row)
            {
                std::fill_n(pixels.begin() + row * profile.width + cell.left,
                    cell.right - cell.left, entry.second);
            }
            rememberCell(cell, entry.second);
        }

        // A 1:1 physical pixel aspect and transparent background leave
        // earlier graphics intact while addressing from the display origin.
        if (profile.sixelDrawingPage)
        {
            // A VT300 in fixed-position mode starts at the visible page origin.
            if (sixelFixedOrigin.select(true))
            {
                output.append("\x1b[?80h");
                usedFixedSixelOrigin = true;
            }
            output.append("\x1bP7;1q\"1;1");
        }
        else
        {
            output.append("\x1bP1;1q");
        }
        output.append(static_cast<std::size_t>(image.top / 6), '-');
        for (Gint band = image.top - image.top % 6; band < image.bottom; band += 6)
        {
            bool previousPlane = false;
            for (Gint color = 0; color < profile.sixelColors; ++color)
            {
                std::string plane;
                appendSixelPlane(pixels, band, image.left, image.right, color, plane);
                if (!plane.empty())
                {
                    if (previousPlane)
                    {
                        output += '$';
                    }
                    output += '#' + std::to_string(color);
                    output += plane;
                    previousPlane = true;
                }
            }
            if (band + 6 < image.bottom)
            {
                output += '-';
            }
        }
        output.append(leaveRegis);
        if (profile.sixelDrawingPage)
        {
            output.append(profile.frame);
            appendDrawingPage(pages.drawing, output);
            output.append(profile.initialWriteOptions);
            output.append(leaveRegis);
        }
        intensity = {};
        pattern = {};
        return true;
    }

    static bool samePixel(const Gpoint &first, const Gpoint &last)
    {
        return first.x == last.x && first.y == last.y;
    }

    bool validNativeContour(std::vector<Gpoint> &vertices) const
    {
        // V(E) closes the contour at its saved start.
        if (vertices.size() > 1 && samePixel(vertices.front(), vertices.back()))
        {
            vertices.pop_back();
        }
        return vertices.size() >= 3 && vertices.size() <= profile.polygonVertexLimit
            && std::any_of(vertices.begin() + 2, vertices.end(), [&](const Gpoint &point) {
                return !samePixel(point, vertices[0]) && !samePixel(point, vertices[1]);
            });
    }

    void appendShading(Gfloat reference, std::string &output) const
    {
        const Gint row = profile.height - 1 - static_cast<Gint>(std::lround(reference));
        output += "(W(S1,S[," + std::to_string(row * profile.scanLinePitch) + "]))";
    }

    void appendShadedSpan(Gint left, Gint right, Gint row, Gint reference,
        std::string &output) const
    {
        output += 'P';
        appendPosition({static_cast<Gfloat>(left), static_cast<Gfloat>(row)}, output);
        output += 'V';
        appendShading(static_cast<Gfloat>(reference), output);
        if (left == right)
        {
            output += "[]";
        }
        else
        {
            appendPosition({static_cast<Gfloat>(right), static_cast<Gfloat>(row)}, output);
        }
    }

    void beginShadedFill(Gint color, std::string &output) const
    {
        output.append(profile.frame);
        selectIntensity(color, output);
        selectPattern(GLN_SOLID, output);
    }

    struct RectanglePixels
    {
        Gint left;
        Gint right;
        Gint bottom;
        Gint top;
    };

    std::optional<RectanglePixels> rectanglePixels(const std::vector<Gpoint> &vertices) const
    {
        if (vertices.size() != 4)
        {
            return std::nullopt;
        }
        const auto [left, right] = std::minmax_element(vertices.begin(), vertices.end(),
            [](Gpoint a, Gpoint b) { return a.x < b.x; });
        const auto [bottom, top] = std::minmax_element(vertices.begin(), vertices.end(),
            [](Gpoint a, Gpoint b) { return a.y < b.y; });
        Gint corners = 0;
        for (std::size_t index = 0; index < vertices.size(); ++index)
        {
            const Gpoint vertex = vertices[index];
            const Gpoint next = vertices[(index + 1) % vertices.size()];
            if ((vertex.x != left->x && vertex.x != right->x)
                || (vertex.y != bottom->y && vertex.y != top->y)
                || ((vertex.x == next.x) == (vertex.y == next.y)))
            {
                return std::nullopt;
            }
            corners |= 1 << ((vertex.x == right->x ? 1 : 0) + (vertex.y == top->y ? 2 : 0));
        }
        const Gint x0 = std::lround(left->x);
        const Gint x1 = std::lround(right->x);
        const Gint y0 = std::lround(bottom->y);
        const Gint y1 = std::lround(top->y);
        if (corners != 15 || x0 < 0 || x1 >= profile.width || y0 < 0 || y1 >= profile.height
            || x0 == x1 || y0 == y1)
        {
            return std::nullopt;
        }
        return RectanglePixels{x0, x1, y0, y1};
    }

    bool shadeRectangle(const std::vector<Gpoint> &vertices, Gint color, std::string &output)
    {
        const std::optional<RectanglePixels> rectangle = rectanglePixels(vertices);
        if (!rectangle)
        {
            return false;
        }
        const RectanglePixels &rect = *rectangle;
        beginShadedFill(color, output);
        appendShadedSpan(rect.left, rect.right, rect.top, rect.bottom, output);
        output.append(leaveRegis);
        applyCellWrite(rect.left, rect.bottom, rect.right + 1, rect.top + 1, color, profile.colorGroupWidth);
        return true;
    }

    bool shadeGlyphStipple(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const std::vector<Gpoint> &vertices, std::string &output)
    {
        constexpr Gint tileWidth = 8;
        const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
        const gks::IndexedPattern &tile = *area.indexedPattern;
        const std::optional<RectanglePixels> bounds = rectanglePixels(vertices);
        if (!bounds || tile.dimensions.y_dim != 1 || grid.width != tileWidth
            || area.patternWidth.y != 0 || area.patternHeight.x != 0
            || !std::all_of(vertices.begin(), vertices.end(), [](const Gpoint &point)
                { return point.x == std::round(point.x) && point.y == std::round(point.y); }))
        {
            return false;
        }

        const Gint foreground = *std::max_element(tile.colors.begin(), tile.colors.end());
        if (foreground <= 0 || foreground >= static_cast<Gint>(profile.mapSize)
            || !std::all_of(tile.colors.begin(), tile.colors.end(), [foreground](Gint color)
                { return color == 0 || color == foreground; }))
        {
            return false;
        }

        // The terminal anchors shading to the display, while GKS permits
        // a shifted origin. The single-row tile is independent of odd-y mode.
        unsigned int mask = 0;
        for (Gint x = 0; x < tileWidth; ++x)
        {
            const Gint column = (x - grid.xOrigin + tileWidth) % tileWidth;
            if (gks::indexedPatternColor(tile, grid, column, 0) == foreground)
            {
                mask |= 0x80u >> x;
            }
        }

        beginShadedFill(foreground, output);
        if (stippleMask.select(mask))
        {
            constexpr char hex[] = "0123456789ABCDEF";
            const std::string row{hex[mask >> 4], hex[mask & 15]};
            std::string encoded;
            for (Gint y = 0; y < tileWidth; ++y)
            {
                encoded.append(row).push_back(',');
            }
            encoded.append("00,00");
            appendGlyph('~', encoded, output);
        }
        output.append("T(S1)");
        selectAlphabet(numericAlphabet, output);
        const RectanglePixels &rect = *bounds;
        const Gint top = rect.top - 1; // The host span renderer excludes the upper edge.
        output += 'P';
        if (profile.verticalStipple)
        {
            appendPosition({static_cast<Gfloat>(rect.right), static_cast<Gfloat>(rect.bottom)}, output);
            output.append("V(W(R,S\"~\"(X)[" + std::to_string(rect.left) + "]))");
        }
        else
        {
            const Gint reference = profile.scanLinePitch * (profile.height - 1 - rect.bottom);
            appendPosition({static_cast<Gfloat>(rect.left), static_cast<Gfloat>(top)}, output);
            output.append("V(W(R,S\"~\"[," + std::to_string(reference) + "]))");
        }
        appendPosition({static_cast<Gfloat>(rect.right), static_cast<Gfloat>(top)}, output);
        output.append(leaveRegis);
        for (Gint x = rect.left; x <= rect.right; ++x)
        {
            const Gint color = mask & (0x80u >> (x % tileWidth)) ? foreground : 0;
            applyCellWrite(x, rect.bottom, x + 1, top + 1, color);
        }
        return true;
    }

    bool shadePolygon(const gks::FillArea &area, const Gtran &transform, std::string &output)
    {
        struct Column
        {
            Gint bottom = std::numeric_limits<Gint>::max();
            Gint top = -1;
            Gint pixels = 0;
        };
        std::vector<Column> columns(profile.width);
        bool inRaster = true;
        Gint spans = 0;
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        gks::forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span)
        {
            gks::forEachDevicePolyline(span, transform, [&](const std::vector<Gpoint> &device)
            {
                const Gint x0 = std::lround(device.front().x);
                const Gint x1 = std::lround(device.back().x);
                const Gint y = std::lround(device.front().y);
                if (x0 < 0 || x1 >= profile.width || y < 0 || y >= profile.height)
                {
                    inRaster = false;
                    return;
                }
                ++spans;
                for (Gint x = x0; x <= x1; ++x)
                {
                    Column &column = columns[x];
                    column.bottom = std::min(column.bottom, y);
                    column.top = std::max(column.top, y);
                    ++column.pixels;
                }
            });
        });
        if (!inRaster || spans == 0)
        {
            return false;
        }

        // A single reference can shade exactly the columns whose coverage is
        // continuous and has a scan line in common with every other column.
        struct Run
        {
            Gint left;
            Gint right;
            Gint bottom;
            Gint top;
        };
        std::vector<Run> runs;
        Gint commonBottom = 0;
        Gint commonTop = profile.height - 1;
        for (Gint x = 0; x < profile.width; ++x)
        {
            const Column &column = columns[x];
            if (column.pixels == 0)
            {
                continue;
            }
            if (column.pixels != column.top - column.bottom + 1)
            {
                return false;
            }
            commonBottom = std::max(commonBottom, column.bottom);
            commonTop = std::min(commonTop, column.top);
            if (!runs.empty() && runs.back().right + 1 == x
                && runs.back().bottom == column.bottom && runs.back().top == column.top)
            {
                runs.back().right = x;
            }
            else
            {
                runs.push_back({x, x, column.bottom, column.top});
            }
        }
        if (runs.empty() || commonBottom > commonTop || runs.size() * 2 >= static_cast<std::size_t>(spans)
            || (profile.polygonFill && runs.size() * 2 > area.points.size()))
        {
            return false;
        }

        beginShadedFill(area.colorIndex, output);
        for (const Run &run : runs)
        {
            appendShadedSpan(run.left, run.right, run.top, commonBottom, output);
            if (run.bottom < commonBottom)
            {
                appendShadedSpan(run.left, run.right, run.bottom, commonBottom, output);
            }
            applyCellWrite(run.left, run.bottom, run.right + 1, run.top + 1,
                area.colorIndex, profile.colorGroupWidth);
        }
        output.append(leaveRegis);
        return true;
    }

    void beginVector(const Gpoint &point, Gint lineType, Gint colorIndex,
        std::string &output) const
    {
        output.append(profile.frame);
        selectIntensity(colorIndex, output);
        selectPattern(lineType, output);
        output += 'P';
        appendPosition(point, output);
    }

    Gipoint displayPosition(const Gpoint &point) const
    {
        return {static_cast<Gint>(std::lround(point.x)),
            profile.scanLinePitch * (profile.height - 1 - static_cast<Gint>(std::lround(point.y)))};
    }

    void appendPosition(const Gpoint &point, std::string &output) const
    {
        const Gipoint position = displayPosition(point);
        output += '[' + std::to_string(position.x) + ',' + std::to_string(position.y) + ']';
    }

    static std::string shortPositionComponent(Gint from, Gint to)
    {
        const std::string relative = regisRelativeCoordinate(to - from);
        const std::string absolute = std::to_string(to);
        return relative.size() < absolute.size() ? relative : absolute;
    }

    void appendVectorPosition(const Gpoint &from, const Gpoint &to, std::string &output) const
    {
        const Gipoint previous = displayPosition(from);
        const Gipoint next = displayPosition(to);
        if (previous.x == next.x && previous.y == next.y)
        {
            appendPosition(to, output);
            return;
        }
        output += '[' + shortPositionComponent(previous.x, next.x);
        if (previous.y != next.y)
        {
            output += ',' + shortPositionComponent(previous.y, next.y);
        }
        output += ']';
    }

    struct PixelVector
    {
        Gint length;
        char direction;
    };

    std::optional<PixelVector> pixelVector(const Gpoint &from, const Gpoint &to) const
    {
        const Gipoint start = displayPosition(from);
        const Gipoint end = displayPosition(to);
        const Gint dx = end.x - start.x;
        const Gint dy = start.y - end.y;
        const Gint rowPitch = profile.pixelVectorsUseAddressUnits ? 1 : profile.scanLinePitch;
        const Gint length = std::max(std::abs(dx), std::abs(dy) / rowPitch);
        if (length == 0 || length > 255)
        {
            return std::nullopt;
        }
        if (dy == 0)
        {
            return PixelVector{length, dx > 0 ? '0' : '4'};
        }
        if (dx == 0)
        {
            return PixelVector{length, dy > 0 ? '2' : '6'};
        }
        if (!profile.pixelVectorsUseAddressUnits || std::abs(dx) != std::abs(dy))
        {
            return std::nullopt;
        }
        const char direction = dx > 0 ? (dy > 0 ? '1' : '7') : (dy > 0 ? '3' : '5');
        return PixelVector{length, direction};
    }

    std::string pixelVectorPath(const std::vector<Gpoint> &points) const
    {
        const std::optional<PixelVector> first = pixelVector(points[0], points[1]);
        if (!first)
        {
            return {};
        }
        std::string result = "V(W(M" + std::to_string(first->length) + "))";
        result += first->direction;
        for (std::size_t index = 2; index < points.size(); ++index)
        {
            const std::optional<PixelVector> step = pixelVector(points[index - 1], points[index]);
            // Keep exactly one vector per original edge so the write pattern
            // and complement mode see the same vertex boundaries.
            if (!step || step->length != first->length)
            {
                return {};
            }
            result += step->direction;
        }
        return result;
    }

    std::string makeLocatorEcho(const gks::EchoPath &path, const Glimit &area) const
    {
        if (path.points.size() != 2 && path.points.size() != 5)
        {
            return {};
        }

        const Glimit limits{std::max(0.0f, std::ceil(area.xmin)),
            std::min(profile.width - 1.0f, std::floor(area.xmax)),
            std::max(0.0f, std::ceil(area.ymin)),
            std::min(profile.height - 1.0f, std::floor(area.ymax))};
        if (limits.xmin > limits.xmax || limits.ymin > limits.ymax)
        {
            return {};
        }

        std::string commands;
        bool reversible = true;
        const auto stroke = [&](Gpoint first, Gpoint last)
        {
            gks::forEachClippedPolyline({first, last}, limits, [&](const std::vector<Gpoint> &points)
            {
                const Gpoint a{std::round(points.front().x), std::round(points.front().y)};
                const Gpoint b{std::round(points.back().x), std::round(points.back().y)};
                std::string writing = "V(W(C,N0,S0,P";
                writing += linePattern(path.line.type);
                if (profile.fixedColors)
                {
                    if (gigiBlinkUsed)
                    {
                        // A bare I preserves each group's foreground and blink.
                        writing += ",I";
                    }
                    else
                    {
                        const std::optional<Gint> ink = reversibleGigiColor(a, b);
                        if (!ink)
                        {
                            reversible = false;
                            return;
                        }
                        writing += ",A0,I" + std::to_string(*ink);
                    }
                }
                else
                {
                    writing += ",F" + std::to_string(profile.mapSize - 1);
                }
                commands += 'P';
                appendPosition(a, commands);
                if (samePixel(a, b))
                {
                    commands += writing + "))[]";
                    return;
                }
                std::string position;
                appendVectorPosition(a, b, position);
                const std::optional<PixelVector> step = pixelVector(a, b);
                if (step)
                {
                    const std::string multiplier = ",M" + std::to_string(step->length);
                    if (multiplier.size() + 1 < position.size())
                    {
                        commands += writing + multiplier + "))" + step->direction;
                        return;
                    }
                }
                commands += writing + "))" + position;
            });
        };

        if (path.points.size() == 2)
        {
            stroke(path.points.front(), path.points.back());
        }
        else
        {
            const Gpoint a = path.points[0];
            const Gpoint b = path.points[2];
            const Gfloat left = std::round(std::min(a.x, b.x));
            const Gfloat right = std::round(std::max(a.x, b.x));
            const Gfloat bottom = std::round(std::min(a.y, b.y));
            const Gfloat top = std::round(std::max(a.y, b.y));
            if (left == right || bottom == top)
            {
                stroke({left, bottom}, {right, top});
            }
            else
            {
                stroke({left, bottom}, {right, bottom});
                stroke({left, top}, {right, top});
                // The horizontal strokes own the four corner pixels.
                if (top - bottom > 1)
                {
                    stroke({left, bottom + 1}, {left, top - 1});
                    stroke({right, bottom + 1}, {right, top - 1});
                }
            }
        }
        if (!reversible || commands.empty())
        {
            return {};
        }
        std::string output(profile.frame);
        temporarilySelectVisiblePage(output);
        output += "P(B)" + commands + "P(E)";
        restoreDrawingPage(output);
        output.append(leaveRegis);
        return output;
    }

    std::optional<Gint> reversibleGigiColor(Gpoint a, Gpoint b) const
    {
        const Gint group = profile.colorGroupWidth;
        const Gint left = static_cast<Gint>(std::min(a.x, b.x)) / group * group;
        const Gint right = std::min(profile.width,
            (static_cast<Gint>(std::max(a.x, b.x)) / group + 1) * group);
        const Gint top = static_cast<Gint>(std::max(a.y, b.y));
        const Gint height = top - static_cast<Gint>(std::min(a.y, b.y)) + 1;
        const Gint width = right - left;
        std::vector<Gint> indices(static_cast<std::size_t>(width) * height);
        if (fixedPalette.front() != 0 || !raster.read({left, top}, {width, height}, indices.data(), width))
        {
            return std::nullopt;
        }
        // A GIGI write may change the foreground shared by a whole group.
        // Use its current realized ink or skip the preview if the groups differ.
        std::optional<Gint> ink;
        for (const Gint index : indices)
        {
            if (index != 0)
            {
                if (ink && *ink != fixedPalette[index])
                {
                    return std::nullopt;
                }
                ink = fixedPalette[index];
            }
        }
        return ink.value_or(fixedPalette[1]);
    }

    void positionCursor(bool request, std::string &output) const
    {
        output.append(profile.frame);
        temporarilySelectVisiblePage(output);
        output += 'P';
        appendPosition(cursor, output);
        if (request)
        {
            output.append("R(P)");
        }
        restoreDrawingPage(output);
        output.append(leaveRegis);
    }

    std::optional<gks::InputEvent> moveCursor(std::string &bytes, std::string &output)
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (bytes.size() < 2)
        {
            return std::nullopt;
        }
        if (bytes[1] != '[' && bytes[1] != 'O')
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (bytes.size() < 3)
        {
            return std::nullopt;
        }
        const char direction = bytes[2];
        bytes.erase(0, 3);
        switch (direction)
        {
        case 'A': cursor.y += 1; break;
        case 'B': cursor.y -= 1; break;
        case 'C': cursor.x += 1; break;
        case 'D': cursor.x -= 1; break;
        default: return InputEvent{InputEventKind::Break, {}};
        }
        cursor.x = std::clamp(cursor.x, 0.0f, static_cast<Gfloat>(profile.width - 1));
        cursor.y = std::clamp(cursor.y, 0.0f, static_cast<Gfloat>(profile.height - 1));
        if (echo)
        {
            positionCursor(false, output);
        }
        return InputEvent{InputEventKind::Position, cursor};
    }

    bool canUseNativeRubberBand(const gks::InputPrompt &prompt) const
    {
        const bool supported = prompt.promptEchoType == 4 ? profile.locatorRubberBandLine
            : profile.locatorRubberBandRectangle;
        if (!supported || preserving || !echo || prompt.continuous
            || !prompt.initialPosition || !prompt.locatorEchoLine)
        {
            return false;
        }
        const Gpoint &anchor = *prompt.initialPosition;
        const Glnbundl &line = *prompt.locatorEchoLine;
        // The terminal cursor can travel over the entire screen.
        return prompt.area.xmin <= 0 && prompt.area.ymin <= 0
            && prompt.area.xmax >= profile.width - 1 && prompt.area.ymax >= profile.height - 1
            && anchor.x >= 0 && anchor.x <= profile.width - 1
            && anchor.y >= 0 && anchor.y <= profile.height - 1
            && line.type == GLN_SOLID && line.width == 1 && line.color == 1;
    }

    void requestInteractivePosition(std::string &output)
    {
        awaitingPosition = true;
        output.append(profile.frame);
        temporarilySelectVisiblePage(output);
        if (nativeRubberBand)
        {
            output.append("P(B)");
        }
        output += 'P';
        appendPosition(cursor, output);
        if (nativeRubberBand)
        {
            output.append(nativeRubberBand == 4 ? "S(C(I3))" : "S(C(I4))");
        }
        output.append(profile.interactiveReport == InteractiveReport::SelectOneShot
            ? "R(I0)R(P(I))" : "R(P(I))");
        restoreDrawingPage(output);
        output.append(leaveRegis);
    }

    std::optional<gks::InputEvent> decodePosition(std::string &bytes, std::string &output)
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        const std::size_t terminator = nativeReport ? bytes.find("]\r") : bytes.find('\r');
        if (terminator == std::string::npos)
        {
            return std::nullopt;
        }

        const std::size_t end = nativeReport ? terminator + 1 : terminator;
        // The terminating coordinate pair follows the key, which can itself
        // be an ANSI sequence containing an open bracket.
        const std::size_t prefix = nativeReport ? bytes.rfind('[', terminator) : 0;
        if (prefix == std::string::npos)
        {
            bytes.erase(0, end + 1);
            awaitingPosition = false;
            return InputEvent{InputEventKind::Failed, {}};
        }
        const char key = prefix == 1 ? bytes.front() : '\0';
        const std::string_view report(bytes.data() + prefix, end - prefix);
        const std::size_t comma = report.find(',');
        Gfloat x = 0;
        Gfloat y = 0;
        const bool valid = report.size() >= 5 && report.front() == '[' && report.back() == ']'
            && comma != std::string_view::npos && comma > 1 && comma < report.size() - 2
            && parseCoordinate(report.substr(1, comma - 1), x)
            && parseCoordinate(report.substr(comma + 1, report.size() - comma - 2), y)
            && x >= 0 && x <= static_cast<Gfloat>(profile.width - 1)
            && y >= 0 && y <= static_cast<Gfloat>(profile.scanLinePitch * profile.height - 1);
        bytes.erase(0, end + 1);
        awaitingPosition = false;
        if (!valid)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        const Gfloat row = y / static_cast<Gfloat>(profile.scanLinePitch);
        cursor = {x, static_cast<Gfloat>(profile.height - 1) -
            (profile.scanLinePitch == 1 ? row : std::floor(row))};
        const bool vk100Return = profile.interactiveReport == InteractiveReport::Vk100 && prefix == 0;
        trigger = nativeReport ? (!stroke || key == '\r' || key == '.' || vk100Return)
            : finishPosition;
        if (nativeReport && !trigger)
        {
            requestInteractivePosition(output);
        }
        return InputEvent{InputEventKind::Position, cursor};
    }

    bool shadeCircle(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area, std::string &output)
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (!profile.nativeCurves || curve.identifier != GGDP_CIRCLE
            || !gdpDegrees(curve) || !gks::gdpBoundsWithin(curve, transform.w)
            || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const Gpoint edge = gks::mapWorkstationPoint(curve.start, transform, scale);
        if (profile.polygonVertexLimit && !circleFitsVertexLimit(center, edge))
        {
            return false;
        }
        const double dx = std::lround(edge.x) - std::lround(center.x);
        const double dy = (std::lround(edge.y) - std::lround(center.y)) * profile.scanLinePitch;
        const double radius = std::hypot(dx, dy);
        if (!(radius > 0) || std::lround(center.x) - radius < 0
            || std::lround(center.x) + radius > profile.width - 1
            || std::lround(center.y) - radius / profile.scanLinePitch < 0
            || std::lround(center.y) + radius / profile.scanLinePitch > profile.height - 1)
        {
            return false;
        }

        raster.invalidate();
        beginVector(center, GLN_SOLID, area.colorIndex, output);
        output += 'C';
        appendShading(center.y, output);
        appendPosition(edge, output);
        output.append(leaveRegis);
        return true;
    }

    std::optional<Gint> gdpDegrees(const gks::GdpPath &curve) const
    {
        if (curve.identifier == GGDP_ELLIPSE)
        {
            return std::nullopt;
        }
        const std::optional<gks::AxisAlignedGdp> ellipse = gks::axisAlignedGdp(curve);
        if (!ellipse || std::abs(ellipse->radiusX - ellipse->radiusY * profile.scanLinePitch)
                > 8 * std::numeric_limits<Gfloat>::epsilon() * ellipse->radiusX)
        {
            return std::nullopt;
        }
        constexpr double degreesPerRadian = 57.2957795130823208768;
        const double angle = ellipse->sweep * degreesPerRadian;
        const Gint degrees = static_cast<Gint>(std::lround(angle));
        if (degrees == 0 || (profile.scanLinePitch > 1 && degrees % 10 != 0)
            || std::abs(angle - degrees) > 0.01)
        {
            return std::nullopt;
        }
        return degrees;
    }

    bool circleFitsVertexLimit(const Gpoint &center, const Gpoint &edge, int closureVertices = 0) const
    {
        const Gint dx = std::lround(edge.x) - std::lround(center.x);
        const Gint dy = std::lround(edge.y) - std::lround(center.y);
        const double radius = std::hypot(dx, dy * profile.scanLinePitch);
        // A quadrant is monotone in physical columns and rows. Count
        // both changes even if they land on the same sampled point.
        const double vertexBound = 4 * (std::ceil(radius)
            + std::ceil(radius / profile.scanLinePitch)) + 1 + closureVertices;
        return radius > 0 && vertexBound <= profile.polygonVertexLimit;
    }

    bool appendGdp(const gks::GdpPath &curve, const Gtran &transform, const Glimit *clip,
        const gks::GdpStroke &stroke, bool filled, std::string &output)
    {
        if (!profile.nativeCurves || !gks::gdpBoundsWithin(curve, transform.w)
            || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return false;
        }
        const bool cubic = !curve.cubics.empty();
        const std::optional<Gint> degrees = cubic ? std::nullopt : gdpDegrees(curve);
        if (!cubic && !degrees)
        {
            return false;
        }
        const bool closed = curve.identifier == GGDP_CLOSED_CURVE;
        if (closed && curve.cubics.size() < 4)
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const auto pixel = [&](Gpoint point) { return gks::mapWorkstationPoint(point, transform, scale); };
        const bool circle = curve.identifier == GGDP_CIRCLE;
        const Gpoint start = cubic ? curve.cubics.front()[0] : circle ? curve.center : curve.start;
        if (filled && profile.polygonVertexLimit)
        {
            const bool chord = curve.identifier == GGDP_CHORD;
            const bool sector = curve.identifier == GGDP_SECTOR;
            // Bound the arc by a full circle and account for its closing vectors.
            const int closureVertices = sector ? 2 : chord ? 1 : 0;
            if ((!circle && !chord && !sector)
                || !circleFitsVertexLimit(pixel(curve.center), pixel(curve.start), closureVertices))
            {
                return false;
            }
        }
        raster.invalidate();
        beginVector(pixel(start), stroke.type, stroke.color, output);
        if (filled)
        {
            output.append("F(");
        }
        if (cubic)
        {
            output.append(closed ? "C(B)" : "C(S)[]");
            const std::size_t count = curve.cubics.size() - (closed ? 1 : 0);
            for (std::size_t index = 0; index < count; ++index)
            {
                appendPosition(pixel(curve.cubics[index][3]), output);
            }
            output.append(closed ? "(E)" : "[](E)");
        }
        else if (circle)
        {
            output += 'C';
            appendPosition(pixel(curve.start), output);
        }
        else
        {
            output.append("C(A" + std::to_string(*degrees) + "C)");
            appendPosition(pixel(curve.center), output);
            if (curve.identifier == GGDP_SECTOR || curve.identifier == GGDP_CHORD)
            {
                output += 'V';
                if (curve.identifier == GGDP_SECTOR)
                {
                    appendPosition(pixel(curve.center), output);
                }
                appendPosition(pixel(curve.start), output);
            }
        }
        if (filled)
        {
            output += ')';
        }
        output.append(leaveRegis);
        return true;
    }

    void selectPattern(Gint lineType, std::string &output) const
    {
        const std::string_view bits = linePattern(lineType);
        if (pattern.select(bits))
        {
            output.append("W(P");
            output.append(bits);
            output += ')';
        }
    }

    void appendMapEntry(Gint index, std::string &output) const
    {
        output.append("S(M" + std::to_string(index) + "(" + palette[index] + "))");
    }

    void configure(std::string &output) const
    {
        output.append(profile.frame);
        if (profile.sixelDrawingPage && !preserving)
        {
            appendDisplayPage(pages.displayed, output);
            appendDrawingPage(pages.drawing, output);
        }
        for (Gint index = 0; index < static_cast<Gint>(palette.size()); ++index)
        {
            if (!preserving || paletteOverrides[index])
            {
                appendMapEntry(index, output);
            }
        }
        output.append("S(A[0,0][" + std::to_string(profile.width - 1) + ","
            + std::to_string(profile.scanLinePitch * profile.height - 1) + "])");
        if (!preserving)
        {
            if (profile.fixedColors)
            {
                selectBackground(output);
            }
            else
            {
                output.append("S(I0)");
            }
        }
        output.append(profile.initialWriteOptions);
        appendRegisWrite(writeControls, defaultRegisWrite, output);
        if (gigiBlink)
        {
            output.append("W(A1)");
        }
        if (vt125View)
        {
            appendVt125View(*vt125View, nullptr, output);
        }
        output.append(leaveRegis);
    }

    void selectIntensity(Gint colorIndex, std::string &output) const
    {
        if (profile.fixedColors)
        {
            colorIndex = fixedPalette[colorIndex];
        }
        if (intensity.select(colorIndex))
        {
            output.append("W(I" + std::to_string(colorIndex) + ")");
            if (writeControls.mode == GREGIS_CUSTOM)
            {
                // The VT125 recomputes its hardware table on foreground selection.
                appendRegisWriteTable(writeControls, output);
            }
        }
    }

    void selectBackground(std::string &output) const
    {
        if (background.select(fixedPalette.front()))
        {
            output.append("S(I" + std::to_string(fixedPalette.front()) + ")");
        }
    }

    const RegisProfile &profile;
    const bool interactive;
    std::string locatorEcho;
    bool graphics = false;
    bool nativeReport = false;
    Gint nativeRubberBand = 0;
    bool stroke = false;
    bool echo = false;
    bool awaitingPosition = false;
    bool finishPosition = false;
    bool trigger = false;
    Gpoint cursor{};
    mutable gks::TerminalRasterShadow raster;
    std::optional<gks::TerminalRasterShadow> inactivePage;
    Gdisplaypages pages{};
    std::optional<Gdisplaypages> pendingPages;
    Gregiswrite writeControls = defaultRegisWrite;
    std::optional<Gregiswrite> pendingWrite;
    bool gigiBlink = false;
    bool gigiBlinkUsed = false;
    std::optional<bool> pendingGigiBlink;
    std::vector<std::string> palette;
    std::vector<bool> paletteOverrides;
    std::vector<Gint> fixedPalette;
    bool preserving = false;
    std::optional<Gdisplayview> vt125View;
    std::optional<Gdisplayview> pendingVt125View;
    mutable gks::TerminalAttribute<Gint> background;
    mutable gks::TerminalAttribute<Gint> intensity;
    mutable gks::TerminalAttribute<std::string_view> pattern;
    mutable gks::TerminalAttribute<Gint> textAlphabet;
    mutable gks::TerminalAttribute<unsigned int> stippleMask;
    mutable bool usedVt125Alphabet = false;
    mutable gks::TerminalAttribute<std::string> cachedMacrograph;
    mutable std::string previousVector;
    mutable bool macrographOwned = false;
    gks::TerminalAttribute<bool> sixelFixedOrigin;
    bool usedFixedSixelOrigin = false;
    mutable std::array<gks::TerminalAttribute<bool>, numericGlyphs.size()> loadedNumericGlyphs;
};

std::unique_ptr<gks::Workstation> openRegisWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, const RegisProfile &profile,
    gks::TerminalOpenMode mode, bool secondPage = false)
{
    const bool interactive = sink && sink->supportsRead();
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<RegisProtocol>(profile, interactive, secondPage),
        std::nullopt, mode);
}

std::unique_ptr<gks::Workstation> openVt3xxConnection(const Gconn *connection, const RegisProfile &profile)
{
    constexpr std::string_view prefix = "pages=2:";
    const bool secondPage = connection && std::string_view(connection).substr(0, prefix.size()) == prefix;
    if (secondPage)
    {
        connection += prefix.size();
    }
    return openRegisWithMode(gks::openTerminalByteStream(connection), profile,
        gks::TerminalOpenMode::Standard, secondPage);
}
}

Gtxfac gks::vt125TextFacilities()
{
    Gtxfac facilities = terminalTextFacilities();
    static std::vector<Gtxfp> fonts = []
    {
        const Gtxfac regular = terminalTextFacilities();
        std::vector<Gtxfp> list(regular.fp_list, regular.fp_list + regular.fps);
        list.push_back({vt240NumericFont, GP_STRING});
        return list;
    }();
    facilities.fps = static_cast<Gint>(fonts.size());
    facilities.fp_list = fonts.data();
    return facilities;
}

Gtxfac gks::extendedRegisTextFacilities()
{
    Gtxfac facilities = terminalTextFacilities();
    static std::vector<Gtxfp> fonts = []
    {
        const Gtxfac regular = terminalTextFacilities();
        std::vector<Gtxfp> list(regular.fp_list, regular.fp_list + regular.fps);
        list.push_back({vt240ItalicFont, GP_STRING});
        list.push_back({vt240NumericFont, GP_STRING});
        return list;
    }();
    facilities.fps = static_cast<Gint>(fonts.size());
    facilities.fp_list = fonts.data();
    return facilities;
}

Gint gks::vt125Intensity(const Gcobundl &color)
{
    const Gfloat lightness = 0.2126f * color.red + 0.7152f * color.green + 0.0722f * color.blue;
    return std::clamp(static_cast<Gint>(lightness * 4.0f), 0, 3);
}

GError gks::setGigiWriteBlink(Workstation &workstation, const Ggigiblink &settings)
{
    RegisProtocol *protocol = dynamic_cast<RegisProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->setWriteBlink(settings, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::setRegisWriteControls(Workstation &workstation, const Gregiswrite &settings)
{
    RegisProtocol *protocol = dynamic_cast<RegisProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->setWriteControls(settings, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::setRegisPages(Workstation &workstation, const Gdisplaypages &pages)
{
    RegisProtocol *protocol = dynamic_cast<RegisProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->setPages(pages, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::scrollRegisBitmap(Workstation &workstation, const Gdisplayscroll &request, bool &changed)
{
    RegisProtocol *protocol = dynamic_cast<RegisProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->scrollBitmap(request, changed, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

Gcobundl gks::realizeVT125Color(const Gcobundl &color)
{
    const Gfloat level = static_cast<Gfloat>(vt125Intensity(color)) / 3.0f;
    return {level, level, level};
}

Gcobundl gks::realizeVT241Color(const Gcobundl &color)
{
    const auto channel = [](Gfloat value) {
        return std::round(3.0f * value) / 3.0f;
    };
    return {channel(color.red), channel(color.green), channel(color.blue)};
}

Gcobundl gks::realizeGigiColor(const Gcobundl &color)
{
    return {std::round(color.red), std::round(color.green), std::round(color.blue)};
}

std::unique_ptr<gks::Workstation> gks::openGigi(const Gconn *connection)
{
    return openGigiWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openGigiWithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    const bool interactive = sink && sink->supportsRead();
    return openCharacterTerminal(std::move(sink), std::make_unique<RegisProtocol>(gigi, interactive));
}

Gcobundl gks::realizeVT340Color(const Gcobundl &color)
{
    const auto channel = [](Gfloat value) {
        return std::round(15.0f * value) / 15.0f;
    };
    return {channel(color.red), channel(color.green), channel(color.blue)};
}

std::unique_ptr<gks::Workstation> gks::openVT340(const Gconn *connection)
{
    return openVt3xxConnection(connection, vt340);
}

std::unique_ptr<gks::Workstation> gks::openVT340WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    const bool interactive = sink && sink->supportsRead();
    return openCharacterTerminal(std::move(sink), std::make_unique<RegisProtocol>(vt340, interactive));
}

Gcobundl gks::realizeVT330Color(const Gcobundl &color)
{
    const Gfloat level = static_cast<Gfloat>(vt330Intensity(color)) / 3.0f;
    return {level, level, level};
}

std::unique_ptr<gks::Workstation> gks::openVT330(const Gconn *connection)
{
    return openVt3xxConnection(connection, vt330);
}

std::unique_ptr<gks::Workstation> gks::openVT330WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    const bool interactive = sink && sink->supportsRead();
    return openCharacterTerminal(std::move(sink), std::make_unique<RegisProtocol>(vt330, interactive));
}

std::unique_ptr<gks::Workstation> gks::openVT241(const Gconn *connection)
{
    return openVT241WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openVT241WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    const bool interactive = sink && sink->supportsRead();
    return openCharacterTerminal(std::move(sink), std::make_unique<RegisProtocol>(vt241, interactive));
}

Gcobundl gks::realizeVT125ExternalColor(const Gcobundl &color)
{
    // Four output-map slots hold independently quantized two-bit RGB channels.
    const auto channel = [](Gfloat value) -> Gfloat
    {
        return std::round(3 * std::clamp(value, 0.0f, 1.0f)) / 3;
    };
    return {channel(color.red), channel(color.green), channel(color.blue)};
}

Gcobundl gks::realizeVT240Color(const Gcobundl &color)
{
    const Gfloat level = static_cast<Gfloat>(vt240Intensity(color)) / 3.0f;
    return {level, level, level};
}

std::unique_ptr<gks::Workstation> gks::openVT125(const Gconn *connection)
{
    return openVT125WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openVT125ExternalColor(const Gconn *connection)
{
    return openRegisWithMode(openTerminalByteStream(connection), vt125ExternalColor,
        TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openRegisPreserving(const Gconn *connection, Gwstype type)
{
    const RegisProfile *profile = nullptr;
    switch (type)
    {
    case GWSTYPE_VT125: profile = &vt125; break;
    case GWSTYPE_VT125_COLOR: profile = &vt125ExternalColor; break;
    case GWSTYPE_VT240: profile = &vt240; break;
    case GWSTYPE_VT241: profile = &vt241; break;
    case GWSTYPE_VT330: profile = &vt330; break;
    case GWSTYPE_VT340: profile = &vt340; break;
    case GWSTYPE_GIGI: profile = &gigi; break;
    default: return {};
    }
    return openRegisWithMode(openTerminalByteStream(connection), *profile, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openVT125WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    return openRegisWithMode(std::move(sink), vt125, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openVT240(const Gconn *connection)
{
    return openVT240WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openVT240WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink)
{
    const bool interactive = sink && sink->supportsRead();
    return openCharacterTerminal(std::move(sink), std::make_unique<RegisProtocol>(vt240, interactive));
}
