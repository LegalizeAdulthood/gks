#pragma once

#include <gks/hp239x.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>

#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace gks
{
struct InputEcho;
struct InputPrompt;
}

namespace gks::hp
{
inline constexpr std::string_view showGraphics = "\x1b*dC";
inline constexpr std::string_view hideGraphics = "\x1b*dD";
inline constexpr std::string_view clearGraphics = "\x1b*dA";

inline void appendModeCommand(std::string &parameters, std::string &output)
{
    if (!parameters.empty())
    {
        parameters.back() = static_cast<char>(parameters.back() - 'a' + 'A');
        output.append("\x1b*m");
        output.append(parameters);
    }
}

inline char linePattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return '4';
    case GLN_DOTTED: return '7';
    case GLN_DASHDOT: return '8';
    default: return '1';
    }
}

inline Gint nativeLinePattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_HP239X_PRESET_2: return 5;
    case GLN_HP239X_PRESET_3: return 6;
    case GLN_HP239X_PRESET_6: return 9;
    case GLN_HP239X_PRESET_7: return 10;
    default: return gks::hp::linePattern(lineType) - '0';
    }
}

inline void appendPosition(const Gpoint &point, std::string &output)
{
    output.append(std::to_string(std::lround(point.x)));
    output.push_back(',');
    output.append(std::to_string(std::lround(point.y)));
}

inline void appendVector(const std::vector<Gpoint> &devicePoints, std::string &output)
{
    // ASCII absolute plotting. Lift the pen for the first position.
    output.append("\x1b*pfa");
    appendPosition(devicePoints.front(), output);
    for (std::size_t i = 1; i < devicePoints.size(); ++i)
    {
        output.push_back(' ');
        appendPosition(devicePoints[i], output);
    }
    output.push_back('Z');
}

inline char packedPlotByte(int value)
{
    return static_cast<char>(0x20 | (value & 31));
}

inline void appendPackedAbsolute(Gipoint point, std::string &output)
{
    output.push_back(packedPlotByte(point.x >> 5));
    output.push_back(packedPlotByte(point.x));
    output.push_back(packedPlotByte(point.y >> 5));
    output.push_back(packedPlotByte(point.y));
}

inline Gipoint plotDelta(Gipoint from, Gipoint to)
{
    return {to.x - from.x, to.y - from.y};
}

inline bool fitsShortPlotDelta(Gipoint delta)
{
    return delta.x >= -16 && delta.x <= 15 && delta.y >= -16 && delta.y <= 15;
}

inline bool fitsSignedPlotCoordinate(long value)
{
    return value >= -16384 && value <= 16383;
}

inline void appendLongPlotDelta(Gipoint delta, std::string &output)
{
    for (Gint component : {delta.x, delta.y})
    {
        const unsigned bits = static_cast<unsigned>(component) & 0x7fff;
        output.push_back(packedPlotByte(bits >> 10));
        output.push_back(packedPlotByte(bits >> 5));
        output.push_back(packedPlotByte(bits));
    }
}

inline std::string relativePlot(const std::vector<Gpoint> &devicePoints,
    const std::vector<Gipoint> &points)
{
    // Seed the signed absolute position independently of the programmable
    // origin. Relocatable operands cost as much as long deltas before
    // accounting for any changes to the origin.
    std::string relative{"\x1b*pfa"};
    appendPosition(devicePoints.front(), relative);
    char mode = 'f';
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        const Gipoint delta = plotDelta(points[i - 1], points[i]);
        if (!fitsSignedPlotCoordinate(delta.x) || !fitsSignedPlotCoordinate(delta.y))
        {
            return {};
        }
        const char nextMode = fitsShortPlotDelta(delta) ? 'j' : 'k';
        if (mode != nextMode)
        {
            relative.push_back(nextMode);
            mode = nextMode;
        }
        if (mode == 'j')
        {
            relative.push_back(packedPlotByte(delta.x));
            relative.push_back(packedPlotByte(delta.y));
        }
        else
        {
            appendLongPlotDelta(delta, relative);
        }
    }
    relative.push_back('Z');
    return relative;
}

inline void appendCompactVector(const std::vector<Gpoint> &devicePoints, std::string &output)
{
    std::vector<Gipoint> points;
    points.reserve(devicePoints.size());
    bool fitsPackedAbsolute = true;
    for (const Gpoint &point : devicePoints)
    {
        const long x = std::lround(point.x);
        const long y = std::lround(point.y);
        if (!fitsSignedPlotCoordinate(x) || !fitsSignedPlotCoordinate(y))
        {
            appendVector(devicePoints, output);
            return;
        }
        fitsPackedAbsolute = fitsPackedAbsolute && x >= 0 && x <= 1023 && y >= 0 && y <= 1023;
        points.push_back({static_cast<Gint>(x), static_cast<Gint>(y)});
    }
    if (points.empty())
    {
        return;
    }

    std::string ascii;
    appendVector(devicePoints, ascii);
    if (!fitsPackedAbsolute)
    {
        const std::string relative = relativePlot(devicePoints, points);
        output.append(!relative.empty() && relative.size() < ascii.size() ? relative : ascii);
        return;
    }

    // Packed absolute mode moves the raised pen to a known start before
    // any short incremental operands are sent.
    std::string packed{"\x1b*pia"};
    appendPackedAbsolute(points.front(), packed);
    bool shortMode = false;
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        const Gipoint delta = plotDelta(points[i - 1], points[i]);
        // Switching into and back out of short mode costs two bytes.
        const bool useShort = fitsShortPlotDelta(delta)
            && (shortMode || i + 1 == points.size()
                || fitsShortPlotDelta(plotDelta(points[i], points[i + 1])));
        if (useShort != shortMode)
        {
            packed.push_back(useShort ? 'j' : 'i');
            shortMode = useShort;
        }
        if (shortMode)
        {
            packed.push_back(packedPlotByte(delta.x));
            packed.push_back(packedPlotByte(delta.y));
        }
        else
        {
            appendPackedAbsolute(points[i], packed);
        }
    }
    packed.push_back('Z');
    output.append(packed.size() < ascii.size() ? packed : ascii);
}


std::optional<std::array<unsigned, 8>> areaPresetRows(Gint selector);

bool areaLineMatches(const std::array<unsigned, 8> &rows, const std::vector<Gpoint> &points,
    Gint mask);

void renderDefinedLine(const std::vector<Gpoint> &points, const Gtran &transform,
    Gfloat width, const Glimit *clip, Gipoint dimensions, Gint mask, Gint repeat,
    const PolylineVisitor &drawNative, const PolylineVisitor &drawThin,
    const std::function<void(const CellPixelRect &cell)> &drawWide);

using DitherDensities = std::array<int, 3>;
std::optional<DitherDensities> realizeDither(const std::array<Gint, 16> &tile);

inline constexpr Gfloat labelGlyphHeight = 7;
inline constexpr Gfloat labelCellWidth = 7;
inline constexpr Gfloat labelCellHeight = 10;

struct NativeLabel
{
    Gpoint origin;
    int size;
    int orientation;
    int justification;
    bool slanted;
    std::optional<std::string> encoded;

    std::string_view bytes(std::string_view source) const { return encoded ? *encoded : source; }
};

class AlphaMessageLine
{
public:
    void message(std::string_view text, std::string &output);
    void begin(const InputPrompt &prompt, std::string &output);
    void echo(std::string_view text, std::string &output) const;
    void end(std::string &output);
    void restore(std::string &output) const;

private:
    std::optional<std::string> messageText;
    std::string_view inputLabel;
};

// A single GKS contour can connect two closed loops with a retraced bridge.
std::optional<std::size_t> rectangularHole(const std::vector<Gpoint> &points,
    const Gtran &transform, Gfloat scale);
void appendPolygonContour(const std::vector<Gpoint> &points, std::size_t first,
    std::size_t count, std::string &output);

enum class LabelModel { Hp262x, Hp239x, Hp2648a };
enum class GraphicsCharset { Ascii, British };

GraphicsCharset parseGraphicsCharset(const Gconn *&connection);

std::optional<NativeLabel> realizeLabel(const Text &text, const Gtran &transform,
    Gextent &extent, LabelModel model, GraphicsCharset charset = GraphicsCharset::Ascii);

inline void appendLabel(const Gpoint &origin, std::string_view text, std::string &output)
{
    output.append("\x1b*pfa");
    appendPosition(origin, output);
    output.append("Z\x1b*l").append(text).push_back('\r');
}

std::vector<Gipoint> echoRectanglePixels(const InputEcho &echo, const Glimit &bounds);

void appendEchoRectangle(const InputEcho &echo, const Glimit &bounds, std::string &output);

inline void appendAreaPattern(const std::array<unsigned, 8> &rows, std::string &output)
{
    output.append("\x1b*m");
    const char *separator = "";
    for (unsigned row : rows)
    {
        output.append(separator).append(std::to_string(row));
        separator = " ";
    }
    output.push_back('D');
}

inline void appendRectangle(const Gpoint &lower, const Gpoint &upper, std::string &output)
{
    appendPosition(lower, output);
    output.push_back(' ');
    appendPosition(upper, output);
    output.push_back('E');
}

inline bool readDecimal(std::string_view &report, int &value)
{
    const std::size_t comma = report.find(',');
    std::string_view field = report.substr(0, comma);
    if (!field.empty() && field.front() == '+')
    {
        field.remove_prefix(1);
    }
    if (field.empty())
    {
        return false;
    }
    const char *end = field.data() + field.size();
    const std::from_chars_result parsed = std::from_chars(field.data(), end, value);
    report.remove_prefix(comma == std::string_view::npos ? report.size() : comma + 1);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}
}
