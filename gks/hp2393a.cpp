#include <gks/character_terminal.h>
#include <gks/hardcopy.h>
#include <gks/hp2393a.h>
#include <gks/hp_cursor.h>
#include <gks/hp2397a.h>
#include <gks/hp262x.h>
#include <gks/hp_graphics.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>
#include <gks/terminal_control.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <set>
#include <type_traits>
#include <utility>

namespace
{
bool inBounds(const Gpoint &point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

struct LabelAxes
{
    Gpoint right;
    Gpoint up;
};

constexpr LabelAxes labelAxes[]{
    {{1, 0}, {0, 1}}, {{0, 1}, {-1, 0}}, {{-1, 0}, {0, -1}}, {{0, -1}, {1, 0}}
};

}

gks::hp::GraphicsCharset gks::hp::parseGraphicsCharset(const Gconn *&connection)
{
    constexpr std::string_view british = "graphics=uk:";
    if (connection && std::string_view(connection).substr(0, british.size()) == british)
    {
        connection += british.size();
        return GraphicsCharset::British;
    }
    return GraphicsCharset::Ascii;
}

namespace
{
std::optional<std::string> encodeBritishGraphics(std::string_view source)
{
    // The HP national replacement tables assign code 35 to the UK pound.
    constexpr std::string_view pound = "\xc2\xa3";
    std::string encoded;
    encoded.reserve(source.size());
    while (!source.empty())
    {
        if (source.substr(0, pound.size()) == pound)
        {
            encoded.push_back('#');
            source.remove_prefix(pound.size());
            continue;
        }
        const char character = source.front();
        if (character == '#' || character < ' ' || character > '~')
        {
            return std::nullopt;
        }
        encoded.push_back(character);
        source.remove_prefix(1);
    }
    return encoded;
}
}

std::optional<gks::hp::NativeLabel> gks::hp::realizeLabel(const Text &text, const Gtran &transform,
    Gextent &extent, LabelModel model, GraphicsCharset charset)
{
    const bool hasBaselineOrigins = model == LabelModel::Hp239x;
    const bool hp2648 = model == LabelModel::Hp2648a;
    std::optional<std::string> encoded;
    if (charset == GraphicsCharset::British)
    {
        encoded = encodeBritishGraphics(text.string);
        if (!encoded)
        {
            return std::nullopt;
        }
    }
    const std::string_view glyphs = encoded ? *encoded : text.string;
    const bool buffered = text.alignment.hor == GAH_CENTER || text.alignment.hor == GAH_RIGHT;
    const Gint slantedFont = hasBaselineOrigins ? GTXF_HP239X_SLANTED : GTXF_HP262X_SLANTED;
    const bool slanted = text.font.font == slantedFont;
    if ((text.font.font != 1 && !slanted) || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.expansion != 1 || text.spacing != 0 || glyphs.empty()
        || (glyphs.size() > (hp2648 ? 80u : 73u) && (buffered || !hasBaselineOrigins))
        || !std::all_of(glyphs.begin(), glyphs.end(),
            [](char ch) { return ch >= ' ' && ch <= '~'; }))
    {
        return std::nullopt;
    }

    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat glyph = std::hypot(text.up.x, text.up.y) * scale;
    const Gfloat size = std::round(glyph / gks::hp::labelGlyphHeight);
    if (!(size >= 1 && size <= 8))
    {
        return std::nullopt;
    }

    const auto matches = [&](const Gpoint &actual, const Gpoint &axis)
    {
        const Gfloat height = size * gks::hp::labelGlyphHeight;
        return std::abs(actual.x * scale - axis.x * height) < 0.0001f
            && std::abs(actual.y * scale - axis.y * height) < 0.0001f;
    };
    const LabelAxes *axes = std::find_if(std::begin(labelAxes), std::end(labelAxes),
        [&](const LabelAxes &candidate) {
            return matches(text.base, candidate.right) && matches(text.up, candidate.up);
        });
    if (axes == std::end(labelAxes))
    {
        return std::nullopt;
    }

    const Gfloat width = gks::hp::labelCellWidth * size * static_cast<Gfloat>(glyphs.size());
    const Gfloat height = gks::hp::labelCellHeight * size;
    const Gint column = text.alignment.hor == GAH_CENTER ? 1
        : (text.alignment.hor == GAH_RIGHT ? 2 : 0);
    const Gfloat along = column == 1 ? width / 2 : (column == 2 ? width : 0);
    Gfloat vertical = 0;
    Gfloat penOffset = 0;
    Gint row = 0;
    switch (text.alignment.ver)
    {
    case GAV_BOTTOM: break;
    case GAV_HALF: row = 1; vertical = height / 2; break;
    case GAV_TOP: row = 2; vertical = height; break;
    case GAV_CAP: row = 2; vertical = 9 * size; penOffset = size; break;
    case GAV_NORMAL:
    case GAV_BASE:
        vertical = 2 * size;
        row = hasBaselineOrigins ? 3 : 0;
        penOffset = hasBaselineOrigins ? 0 : -vertical;
        break;
    }
    constexpr Gint origins[][4]{{1, 2, 3, 0}, {4, 5, 6, 10}, {7, 8, 9, 11}};
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint pen{std::round(anchor.x + penOffset * axes->up.x),
        std::round(anchor.y + penOffset * axes->up.y)};
    const Gfloat horizontalOffset = std::floor(along);
    const Gfloat verticalOffset = vertical + penOffset;
    const Gpoint origin{pen.x - horizontalOffset * axes->right.x - verticalOffset * axes->up.x,
        pen.y - horizontalOffset * axes->right.y - verticalOffset * axes->up.y};
    const auto fromDevice = [&](Gfloat x, Gfloat y)
    {
        return Gpoint{transform.w.xmin +
                (origin.x + x * axes->right.x + y * axes->up.x - transform.v.xmin) / scale,
            transform.w.ymin +
                (origin.y + x * axes->right.y + y * axes->up.y - transform.v.ymin) / scale};
    };
    const Gpoint lower = fromDevice(0, 0);
    const Gpoint right = fromDevice(width, 0);
    const Gfloat shear = hasBaselineOrigins ? 0.50952545f : 1.0f;
    const Gfloat overhang = slanted ? shear * labelGlyphHeight * size : 0;
    const Gpoint upper = fromDevice(width + overhang, height);
    const Gpoint left = fromDevice(0, height);
    for (const Gpoint &corner : {lower, right, upper, left})
    {
        if (!inBounds(corner, transform.w) || (text.clip && !inBounds(corner, *text.clip)))
        {
            return std::nullopt;
        }
    }
    const Gfloat concatX = hp2648 || column == 0 ? width
        : (column == 1 ? horizontalOffset : 0);
    extent = {fromDevice(concatX, vertical), lower, right, upper, left};
    return NativeLabel{pen, static_cast<int>(size), static_cast<int>(axes - labelAxes) + 1,
        origins[column][row], slanted, std::move(encoded)};
}

namespace
{
bool eligibleDefinedLine(const std::vector<Gpoint> &line, const Glimit &bounds)
{
    return (line[0].x == line[1].x || line[0].y == line[1].y)
        && std::all_of(line.begin(), line.end(), [&](const Gpoint &point)
        {
            return point.x == std::round(point.x) && point.y == std::round(point.y)
                && point.x >= bounds.xmin && point.x <= bounds.xmax
                && point.y >= bounds.ymin && point.y <= bounds.ymax;
        });
}

void drawDefinedLineFallback(const std::vector<Gpoint> &device, Gfloat width, Gipoint dimensions,
    const Glimit &bounds, Gint mask, Gint repeat, const gks::PolylineVisitor &drawThin,
    const std::function<void(const gks::CellPixelRect &cell)> &drawWide)
{
    std::vector<Gint> lengths{0};
    for (Gint bit = 7; bit >= 0; --bit)
    {
        const bool on = (mask & (1 << bit)) != 0;
        if (on != (lengths.size() % 2 != 0))
        {
            lengths.push_back(0);
        }
        lengths.back() += repeat;
    }
    if (lengths.size() % 2 != 0)
    {
        lengths.push_back(0);
    }
    double phase = 0;
    const auto distance = [](const Gpoint &one, const Gpoint &other) {
        return std::hypot(static_cast<double>(one.x) - other.x,
            static_cast<double>(one.y) - other.y);
    };
    for (std::size_t index = 1; index < device.size(); ++index)
    {
        const Gpoint &start = device[index - 1];
        const Gpoint &stop = device[index];
        gks::forEachClippedPolyline({start, stop}, bounds, [&](const std::vector<Gpoint> &span)
        {
            gks::forEachDashedPolyline(span, lengths.data(), lengths.size(),
                [&](const std::vector<Gpoint> &run)
                {
                    if (width < 1.5f)
                    {
                        drawThin(run);
                        return;
                    }
                    for (std::size_t i = 1; i < run.size(); ++i)
                    {
                        gks::strokeTerminalSegment(run[i - 1], run[i], std::round(width) / 2,
                            bounds, dimensions, drawWide);
                    }
                }, 1, phase + distance(start, span.front()));
        });
        phase += distance(start, stop);
    }
}
}

void gks::hp::renderDefinedLine(const std::vector<Gpoint> &points, const Gtran &transform,
    Gfloat width, const Glimit *clip, Gipoint dimensions, Gint mask, Gint repeat,
    const PolylineVisitor &drawNative, const PolylineVisitor &drawThin,
    const std::function<void(const CellPixelRect &cell)> &drawWide)
{
    const Gfloat scale = gks::workstationScale(transform);
    if (mask == 0 || points.size() < 2 || !(scale > 0) || !std::isfinite(scale) || !std::isfinite(width))
    {
        return;
    }
    Glimit window = transform.w;
    if (clip)
    {
        window = {std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
            std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)};
    }
    const Gpoint lower = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
    const Gpoint upper = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
    const Glimit bounds{std::max(0.0f, lower.x), std::min(dimensions.x - 1.0f, upper.x),
        std::max(0.0f, lower.y), std::min(dimensions.y - 1.0f, upper.y)};
    std::vector<Gpoint> device;
    device.reserve(points.size());
    for (const Gpoint &point : points)
    {
        device.push_back(gks::mapWorkstationPoint(point, transform, scale));
    }
    if (width < 1.5f && device.size() == 2 && eligibleDefinedLine(device, bounds))
    {
        drawNative(device);
        return;
    }
    drawDefinedLineFallback(device, width, dimensions, bounds, mask, repeat, drawThin, drawWide);
}

bool gks::hp::areaLineMatches(const std::array<unsigned, 8> &rows, const std::vector<Gpoint> &points,
    Gint mask)
{
    const Gpoint &start = points.front();
    const Gpoint &end = points.back();
    const Gint dx = (end.x > start.x) - (end.x < start.x);
    const Gint dy = (end.y > start.y) - (end.y < start.y);
    const Gint x = static_cast<Gint>(start.x);
    const Gint y = static_cast<Gint>(start.y);
    for (Gint bit = 0; bit < 8; ++bit)
    {
        const unsigned row = rows[(y + dy * bit + 8) % 8];
        const bool areaBit = (row & (128u >> ((x + dx * bit + 8) % 8))) != 0;
        if (areaBit != ((mask & (128 >> bit)) != 0))
        {
            return false;
        }
    }
    return true;
}

std::vector<Gipoint> gks::hp::echoRectanglePixels(const gks::InputEcho &echo, const Glimit &bounds)
{
    // Shared endpoints in a closed outline must be complemented only once.
    std::set<std::pair<Gint, Gint>> pixels;
    const auto addSpan = [&](const Gpoint &from, const Gpoint &to)
    {
        const Gint left = std::max<Gint>(std::ceil(bounds.xmin), std::lround(std::min(from.x, to.x)));
        const Gint right = std::min<Gint>(std::floor(bounds.xmax), std::lround(std::max(from.x, to.x)));
        const Gint bottom = std::max<Gint>(std::ceil(bounds.ymin), std::lround(std::min(from.y, to.y)));
        const Gint top = std::min<Gint>(std::floor(bounds.ymax), std::lround(std::max(from.y, to.y)));
        for (Gint y = bottom; y <= top; ++y)
        {
            for (Gint x = left; x <= right; ++x)
            {
                pixels.emplace(y, x);
            }
        }
    };
    for (const gks::EchoPath &path : echo.paths)
    {
        gks::forEachClippedPolyline(path.points, bounds, [&](const std::vector<Gpoint> &span)
        {
            for (std::size_t i = 1; i < span.size(); ++i)
            {
                addSpan(span[i - 1], span[i]);
            }
        });
    }
    for (const gks::EchoRectangle &rectangle : echo.rectangles)
    {
        addSpan(rectangle.rectangle.ul, rectangle.rectangle.lr);
    }
    std::vector<Gipoint> result;
    result.reserve(pixels.size());
    for (const std::pair<Gint, Gint> &pixel : pixels)
    {
        result.push_back({pixel.second, pixel.first});
    }
    return result;
}

std::optional<std::size_t> gks::hp::rectangularHole(const std::vector<Gpoint> &points,
    const Gtran &transform, Gfloat scale)
{
    constexpr std::size_t inner = 5;
    const auto same = [](const Gpoint &left, const Gpoint &right) {
        return left.x == right.x && left.y == right.y;
    };
    if ((points.size() != 10 && points.size() != 11)
        || !same(points[0], points[4]) || !same(points[inner], points[9])
        || (points.size() == 11 && !same(points[0], points[10])))
    {
        return std::nullopt;
    }

    std::vector<Gpoint> outer;
    std::vector<Gpoint> hole;
    for (std::size_t i = 0; i < 4; ++i)
    {
        for (std::size_t index : {i, inner + i})
        {
            Gpoint point = gks::mapWorkstationPoint(points[index], transform, scale);
            point = {std::round(point.x), std::round(point.y)};
            (index < inner ? outer : hole).push_back(point);
        }
    }
    if (!gks::isAxisAlignedRectangle(outer) || !gks::isAxisAlignedRectangle(hole))
    {
        return std::nullopt;
    }
    const Gpoint &first = outer[0];
    const Gpoint &other = outer[2];
    for (const Gpoint &point : hole)
    {
        if (!(point.x > std::min(first.x, other.x) && point.x < std::max(first.x, other.x)
                && point.y > std::min(first.y, other.y) && point.y < std::max(first.y, other.y)))
        {
            return std::nullopt;
        }
    }
    return inner;
}

void gks::hp::appendPolygonContour(const std::vector<Gpoint> &points, std::size_t first,
    std::size_t count, std::string &output)
{
    for (std::size_t i = 0; i < count; ++i)
    {
        if (i != 0)
        {
            output.push_back(' ');
        }
        appendPosition(points[first + i], output);
    }
}

namespace
{
std::string alphaMessageText(std::string_view text)
{
    const std::string_view line = text.substr(0, 160);
    std::string printable(line);
    std::replace_if(printable.begin(), printable.end(), [](unsigned char character)
        { return character < ' ' || character > '~'; }, ' ');
    return printable;
}

void appendAlphaMessage(std::string_view text, std::string &output)
{
    output.append("\x1b&j").append(std::to_string(text.size())).push_back('L');
    output.append(text);
}
}

void gks::hp::AlphaMessageLine::message(std::string_view text, std::string &output)
{
    messageText = alphaMessageText(text);
    if (inputLabel.empty())
    {
        restore(output);
    }
}

void gks::hp::AlphaMessageLine::begin(const InputPrompt &prompt, std::string &output)
{
    if (prompt.echo != GECHO)
    {
        return;
    }
    switch (prompt.function)
    {
    case GFN_REQUEST_CHOICE: inputLabel = "Choice: "; break;
    case GFN_REQUEST_STRING: inputLabel = "String: "; break;
    case GFN_REQUEST_VALUATOR: inputLabel = "Value: "; break;
    default: return;
    }
    echo(prompt.initialText, output);
}

void gks::hp::AlphaMessageLine::echo(std::string_view text, std::string &output) const
{
    if (!inputLabel.empty())
    {
        const std::string label = std::string(inputLabel) + alphaMessageText(text);
        appendAlphaMessage(std::string_view(label).substr(0, 160), output);
    }
}

void gks::hp::AlphaMessageLine::end(std::string &output)
{
    if (!inputLabel.empty())
    {
        inputLabel = {};
        restore(output);
    }
}

void gks::hp::AlphaMessageLine::restore(std::string &output) const
{
    if (messageText && !messageText->empty())
    {
        appendAlphaMessage(*messageText, output);
    }
    else
    {
        output.append("\x1b&jC");
    }
}

void gks::hp::appendEchoRectangle(const InputEcho &echo, const Glimit &bounds, std::string &output)
{
    const std::vector<Gipoint> pixels = echoRectanglePixels(echo, bounds);
    if (!pixels.empty())
    {
        std::string_view delimiter = "\x1b*pfb";
        for (const Gipoint &pixel : pixels)
        {
            output.append(delimiter).append(std::to_string(pixel.x)).push_back(',');
            output.append(std::to_string(pixel.y));
            delimiter = " ";
        }
        output.push_back('Z');
    }
}

namespace
{
template<int period>
std::optional<std::array<Gint, period * period>> indexedTile(
    const gks::FillArea &area, const Gtran &transform, Gfloat scale)
{
    const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
    if (grid.width != period || grid.height != period)
    {
        return std::nullopt;
    }
    std::array<Gint, period * period> tile{};
    const auto wrap = [](int value) { return (value % period + period) % period; };
    // The terminal numbers rows upward from the bottom.
    for (int y = 0; y < period; ++y)
    {
        for (int x = 0; x < period; ++x)
        {
            tile[y * period + x] = gks::indexedPatternColor(*area.indexedPattern, grid,
                wrap(x - grid.xOrigin), wrap(-y - grid.yOrigin));
        }
    }
    return tile;
}

template<typename Foreground>
std::array<unsigned, 8> binaryPatternRows(const std::array<Gint, 64> &tile,
    const Foreground &foreground)
{
    std::array<unsigned, 8> rows{};
    for (std::size_t i = 0; i < tile.size(); ++i)
    {
        rows[i / 8] |= static_cast<unsigned>(foreground(tile[i])) << (7 - i % 8);
    }
    return rows;
}

using AreaRows = std::array<unsigned, 8>;

// Figure 3-5, expressed as bottom-up rows with x in most-significant-bit order.
constexpr std::array<AreaRows, 8> presetAreas{{
    {128, 0, 32, 0, 8, 0, 2, 0},
    {128, 64, 32, 16, 8, 0, 0, 0},
    {128, 64, 32, 16, 8, 4, 2, 1},
    {129, 66, 36, 24, 24, 36, 66, 129},
    {136, 68, 34, 17, 136, 68, 34, 17},
    {204, 204, 51, 51, 204, 204, 51, 51},
    {170, 85, 170, 85, 170, 85, 170, 85},
    {119, 221, 119, 221, 119, 221, 119, 221}
}};

bool presetAreaBit(const AreaRows &rows, Gint x, Gint y)
{
    return (rows[y % 8] & (128u >> (x % 8))) != 0;
}

Gint areaSelector(Gint patternIndex, const AreaRows &rows)
{
    const Gint index = patternIndex - 2;
    return index >= 0 && index < static_cast<Gint>(presetAreas.size()) && rows == presetAreas[index]
        ? index + 3 : 2;
}

using gks::hp::GraphicsCharset;

class Hp239xProtocol : public gks::hp::CursorProtocol, public gks::TerminalNativePolyline,
    public gks::TerminalHardcopy
{
public:
    Hp239xProtocol(Gipoint dimensions, gks::hp2393a::StatusFormat statusFormat,
        bool hasPositioningDevice, GraphicsCharset charset, bool useAccessory, bool packedVectors)
        : CursorProtocol(dimensions, statusFormat), hasPositioningDevice(hasPositioningDevice),
          charset(charset), packedVectors(packedVectors), raster(dimensions.x, dimensions.y),
          accessorySelected(useAccessory) {}

    GError validateCopy(const gks::TerminalByteSink &sink, const Ghardcopy &request) const override
    {
        if (!sink.supportsRead() || request.destination != GHC_PRINTER)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const bool printer = request.unit == 0 || (request.unit >= 4 && request.unit <= 6);
        return printer && request.dimensions.x == 0 && request.copies == 1 && request.options == 0
            && request.paperOffset.x == 0 && request.paperOffset.y == 0
            ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
    }

    GError copyPicture(gks::TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, std::string &queuedInput) override
    {
        const GError status = gks::hp2393a::copyGraphicsToPrinter(
            sink, request.unit, queuedInput, commandStatusFormat());
        if (status == GERROR_NONE)
        {
            // The terminal sends S even if the configured printer is offline.
            result.completion = GHC_SUBMITTED;
        }
        return status;
    }

    GError setLayers(const Ghp239xlayers &request, std::string &output)
    {
        const auto valid = [](Ghp239xlayer layer) {
            return layer == GHP239X_KEEP_LAYER || layer == GHP239X_HIDE_LAYER
                || layer == GHP239X_SHOW_LAYER;
        };
        if (!valid(request.alpha) || !valid(request.graphics))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (request.alpha != GHP239X_KEEP_LAYER)
        {
            alphaVisible = request.alpha == GHP239X_SHOW_LAYER;
            selectAlphaLayer(*alphaVisible || alphaPrompt, output);
        }
        if (request.graphics != GHP239X_KEEP_LAYER)
        {
            graphicsVisible = request.graphics == GHP239X_SHOW_LAYER;
            selectGraphicsLayer(graphicsVisible, output);
        }
        return GERROR_NONE;
    }

    void open(std::string &output) override
    {
        selectGraphicsLayer(graphicsVisible, output);
        if (alphaVisible)
        {
            selectAlphaLayer(*alphaVisible || alphaPrompt, output);
        }
        if (hasPositioningDevice)
        {
            output.append("\x1b*j0E");
        }
    }

    bool openPreserving(std::string &output) override
    {
        Hp239xProtocol::open(output);
        return true;
    }

    void clear(std::string &output) override
    {
        stopRubberBand(output);
        replaceLocatorEcho({}, output);
        interruptCursorRead();
        raster.clear();
        output.append(gks::hp::clearGraphics);
    }
    void resynchronize(std::string &output) override
    {
        if (hasUsedRubberBand && rubberBand.select(false))
        {
            output.append("\x1b*dN\x1b*dL");
        }
        Hp239xProtocol::open(output);
    }

    void close(std::string &output) override
    {
        stopRubberBand(output);
        selectGraphicsLayer(false, output);
        if (alphaVisible == false)
        {
            selectAlphaLayer(true, output);
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        hostLocatorEcho = tracksCursorWithoutTrigger(prompt);
        hostEchoType = prompt.promptEchoType;
        if (canUseRubberBand(prompt))
        {
            std::string parameters;
            selectLinePattern(1, parameters);
            gks::hp::appendModeCommand(parameters, output);
            gks::hp::appendVector({*prompt.initialPosition}, output);
            // A pen-up vector automatically lowers the pen after its first point.
            output.append("\x1b*pA\x1b*dM");
            rubberBand.select(true);
            hasUsedRubberBand = true;
        }
        CursorProtocol::beginInput(prompt, output);
        alphaPrompt = prompt.echo == GECHO && (prompt.function == GFN_REQUEST_STRING
            || prompt.function == GFN_REQUEST_CHOICE || prompt.function == GFN_REQUEST_VALUATOR);
        if (alphaPrompt && alphaVisible == false)
        {
            selectAlphaLayer(true, output);
        }
        alphaMessage.begin(prompt, output);
        choiceFromTouch = accessorySelected && hasPositioningDevice
            && prompt.function == GFN_REQUEST_CHOICE;
    }

    void message(std::string_view text, std::string &output) override
    {
        alphaMessage.message(text, output);
    }

    void echoInput(std::string_view text, [[maybe_unused]] std::size_t cursor,
        std::string &output) override
    {
        alphaMessage.echo(text, output);
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        constexpr std::string_view prefix = "\x1b-z";
        if (choiceFromTouch && !bytes.empty() && bytes.size() < prefix.size()
            && prefix.substr(0, bytes.size()) == bytes)
        {
            const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
            if (!touchPrefixDeadline)
            {
                touchPrefixDeadline = now + std::chrono::milliseconds(50);
            }
            if (now < *touchPrefixDeadline)
            {
                return std::nullopt;
            }
        }
        touchPrefixDeadline.reset();
        if (choiceFromTouch && bytes.compare(0, prefix.size(), prefix) == 0)
        {
            return decodeTouchChoice(bytes);
        }
        return CursorProtocol::decodeInput(bytes, output);
    }

    std::optional<int> inputReadTimeoutMilliseconds() const override
    {
        return touchPrefixDeadline ? std::optional<int>{50}
            : CursorProtocol::inputReadTimeoutMilliseconds();
    }

    void endInput(std::string &output) override
    {
        stopRubberBand(output);
        replaceLocatorEcho({}, output);
        hostLocatorEcho = false;
        CursorProtocol::endInput(output);
        alphaMessage.end(output);
        if (alphaPrompt && alphaVisible == false)
        {
            selectAlphaLayer(false, output);
        }
        alphaPrompt = false;
        choiceFromTouch = false;
        touchPrefixDeadline.reset();
    }

    void pollInputOnTimeout(std::string &output) override
    {
        if (hostLocatorEcho)
        {
            CursorProtocol::pollInput(output);
        }
    }

    void setInputEcho(GFunction request, const std::optional<gks::InputEcho> &echo,
        std::string &output) override
    {
        if (request != GFN_REQUEST_LOCATOR || !hostLocatorEcho)
        {
            return;
        }
        std::string next;
        if (echo)
        {
            const Glimit bounds{std::max(0.0f, echo->area.xmin),
                std::min(dimensions.x - 1.0f, echo->area.xmax), std::max(0.0f, echo->area.ymin),
                std::min(dimensions.y - 1.0f, echo->area.ymax)};
            if (hostEchoType == 5)
            {
                gks::hp::appendEchoRectangle(*echo, bounds, next);
            }
            else
            {
                for (const gks::EchoPath &path : echo->paths)
                {
                    gks::forEachClippedPolyline(path.points, bounds, [&](const std::vector<Gpoint> &span)
                    {
                        appendModelVector(span, next);
                    });
                }
            }
        }
        replaceLocatorEcho(std::move(next), output);
    }

    bool supportsContinuousInput() const override { return true; }
    bool pollsNativeEvents() const override { return true; }

    void outputCompleted(bool written) override
    {
        if (!written)
        {
            interruptCursorRead();
            locatorEcho.clear();
        }
        raster.outputCompleted(written);
        activeAlpha.outputCompleted(written);
        activeGraphics.outputCompleted(written);
        rubberBand.outputCompleted(written);
        drawingMode.outputCompleted(written);
        linePattern.outputCompleted(written);
        programmedMask.outputCompleted(written);
        labelSize.outputCompleted(written);
        labelOrientation.outputCompleted(written);
        labelSlant.outputCompleted(written);
        labelJustification.outputCompleted(written);
        areaPattern.outputCompleted(written);
        patternRows.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        invalidateGraphics(output);
        selectVector(colorIndex, gks::hp::nativeLinePattern(lineType), output);
        appendModelVector(devicePoints, output);
    }

    GError setLinePattern(const Ghp239xlinepattern &pattern, bool &changed)
    {
        if ((pattern.lineType < GLN_SOLID || pattern.lineType > GLN_DASHDOT)
            && gks::hp::nativeLinePattern(pattern.lineType) == 1)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (pattern.mask < 0 || pattern.mask > 255 || pattern.repeat < 1 || pattern.repeat > 255)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const std::pair<Gint, Gint> definition{pattern.mask, pattern.repeat};
        const auto old = lineDefinitions.find(pattern.lineType);
        changed = old == lineDefinitions.end() || old->second != definition;
        lineDefinitions.insert_or_assign(pattern.lineType, definition);
        return GERROR_NONE;
    }

    bool tryNativePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, const Glimit *clip, std::string &output) override
    {
        return drawDefinedLine(points, transform, lineType, color, 1, clip, output);
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return drawDefinedLine(points, transform, lineType, color, width, clip, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        invalidateGraphics(output);
        appendPoint(deviceCenter, colorIndex, output);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<gks::hp::NativeLabel> label = gks::hp::realizeLabel(
            text, transform, extent, gks::hp::LabelModel::Hp239x, charset);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            invalidateGraphics(*output);
            std::string parameters;
            selectTextDrawingMode(text.colorIndex, parameters, *output);
            selectLinePattern(1, parameters);
            if (labelSize.select(label->size))
            {
                parameters.append(std::to_string(label->size)).push_back('m');
            }
            if (labelOrientation.select(label->orientation))
            {
                parameters.append(std::to_string(label->orientation)).push_back('n');
            }
            if (labelSlant.select(label->slanted))
            {
                parameters.push_back(label->slanted ? 'o' : 'p');
            }
            if (labelJustification.select(label->justification))
            {
                parameters.append(std::to_string(label->justification)).push_back('q');
            }
            gks::hp::appendModeCommand(parameters, *output);
            gks::hp::appendLabel(label->origin, label->bytes(text.string), *output);
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (area.interior == GHATCH && area.styleIndex >= 1
            && area.styleIndex <= static_cast<Gint>(presetAreas.size()))
        {
            return fillPresetHatch(area, transform, scale, output);
        }
        if (!canFillPolygon(area, transform, scale))
        {
            return false;
        }
        if (area.indexedPattern)
        {
            return fillIndexedPolygon(area, transform, scale, output);
        }
        if (area.interior != GSOLID)
        {
            return false;
        }
        invalidateGraphics(output);
        selectFill(area.colorIndex, 1, output);
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint size, Gint *colors, std::size_t stride) const override
    {
        return raster.read(upperLeft, size, colors, stride);
    }

    GError writeRaster(const Ghp239xrasterwrite &request, bool &changed, std::string &output)
    {
        const auto &[left, upper] = request.upperLeft;
        const auto &[width, height] = request.dimensions;
        if (!request.pixels || left < 0 || left >= dimensions.x || upper >= dimensions.y
            || width <= 0 || width > dimensions.x - left || height <= 0 || upper < height - 1
            || request.pixelCount != width * height)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const Gint *end = request.pixels + request.pixelCount;
        const Gint lastIndex = cellMix(7);
        if (std::any_of(request.pixels, end,
                [lastIndex](Gint index) { return index < 0 || index > lastIndex; }))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        preparePictureOutput(output);
        const Gint top = dimensions.y - 1 - upper;
        for (Gint row = 0; row < height; ++row)
        {
            const Gint *first = request.pixels + row * width;
            const Gint *last = first + width;
            for (const Gint *run = first; run != last;)
            {
                const Gint color = *run;
                const Gint *next = std::find_if(run + 1, last,
                    [color](Gint index) { return index != color; });
                appendCell({left + static_cast<Gint>(run - first), top + row,
                    left + static_cast<Gint>(next - first), top + row + 1}, color, output);
                run = next;
            }
        }
        changed = true;
        return GERROR_NONE;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        stopRubberBand(output);
        replaceLocatorEcho({}, output);
        gks::forEachRasterCell(array, transform, dimensions,
            [&](const gks::CellPixelRect &cell, Gint color) { appendCell(cell, color, output); });
    }

protected:
    void preparePictureOutput(std::string &output) const
    {
        stopRubberBand(output);
        replaceLocatorEcho({}, output);
        interruptCursorRead();
    }

    void invalidateGraphics(std::string &output) const
    {
        preparePictureOutput(output);
        raster.invalidate();
    }

    void appendPoint(const Gpoint &point, Gint color, std::string &output)
    {
        constexpr Gint pointPlot = 11;
        selectVector(color, pointPlot, output);
        output.append("\x1b*pfb");
        gks::hp::appendPosition(point, output);
        output.push_back('Z');
    }

    virtual Gint cellMix(Gint color) const { return color == 0 ? 0 : 1; }

    void appendCell(const gks::CellPixelRect &cell, Gint color, std::string &output)
    {
        interruptCursorRead();
        const Gint bottomRow = dimensions.y - 1;
        const Gpoint lower{static_cast<Gfloat>(cell.left),
            static_cast<Gfloat>(bottomRow - (cell.bottom - 1))};
        const Gpoint upper{static_cast<Gfloat>(cell.right - 1),
            static_cast<Gfloat>(bottomRow - cell.top)};
        if (cell.width() > 1 && cell.height() > 1)
        {
            std::string parameters;
            selectDrawingMode(color, parameters);
            prepareFill(parameters);
            selectAreaPattern(1, parameters);
            output.append("\x1b*m").append(parameters);
            gks::hp::appendRectangle(lower, upper, output);
        }
        else if (cell.width() > 1 || cell.height() > 1)
        {
            selectVector(color, 1, output);
            appendModelVector({lower, upper}, output);
        }
        else
        {
            appendPoint(lower, color, output);
        }
        raster.fill(cell.left, bottomRow - cell.bottom + 1, cell.right,
            bottomRow - cell.top + 1, cellMix(color));
    }

    virtual bool fillIndexedPolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        const std::optional<std::array<Gint, 64>> tile = indexedTile<8>(area, transform, scale);
        if (!tile)
        {
            return false;
        }
        preparePictureOutput(output);
        const AreaRows rows = binaryPatternRows(*tile, [](Gint color) { return color != 0; });
        const Gint selector = areaSelector(area.styleIndex, rows);
        if (selector == 2)
        {
            appendPatternRows(rows, output);
        }
        std::string parameters;
        selectMode('4', parameters); // Jam writes the foreground and background bits.
        selectAreaPattern(selector, parameters);
        gks::hp::appendModeCommand(parameters, output);
        if (selector != 2 && drawPresetRectangle(area, transform, scale, rows, 1, 0, output))
        {
            return true;
        }
        raster.invalidate();
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    template<typename Emit>
    void visitPresetRuns(const AreaRows &rows, Gint left, Gint right, Gint y,
        Gint primary, std::optional<Gint> secondary, const Emit &emit)
    {
        left = std::max(0, left);
        right = std::min(dimensions.x - 1, right);
        if (y < 0 || y >= dimensions.y)
        {
            return;
        }
        const Gint top = dimensions.y - 1 - y;
        for (Gint start = left; start <= right;)
        {
            const bool on = presetAreaBit(rows, start, y);
            Gint end = start + 1;
            while (end <= right && presetAreaBit(rows, end, y) == on)
            {
                ++end;
            }
            if (on || secondary)
            {
                emit(gks::CellPixelRect{start, top, end, top + 1}, on ? primary : *secondary);
            }
            start = end;
        }
    }

    bool drawPresetRectangle(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const AreaRows &rows, Gint primary, std::optional<Gint> secondary, std::string &output)
    {
        if (area.points.size() != 4)
        {
            return false;
        }
        const Gpoint a = gks::mapWorkstationPoint(area.points[0], transform, scale);
        const Gpoint b = gks::mapWorkstationPoint(area.points[2], transform, scale);
        const Gpoint lower{std::min(a.x, b.x), std::min(a.y, b.y)};
        const Gpoint upper{std::max(a.x, b.x), std::max(a.y, b.y)};
        if (!(lower.x < upper.x && lower.y < upper.y))
        {
            return false;
        }
        unsigned corners = 0;
        for (const Gpoint &point : area.points)
        {
            const Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
            if ((device.x != lower.x && device.x != upper.x)
                || (device.y != lower.y && device.y != upper.y))
            {
                return false;
            }
            corners |= 1u << ((device.x == upper.x ? 1 : 0) + (device.y == upper.y ? 2 : 0));
        }
        if (corners != 15)
        {
            return false;
        }
        const Gint left = static_cast<Gint>(std::lround(lower.x));
        const Gint right = static_cast<Gint>(std::lround(upper.x));
        const Gint bottom = static_cast<Gint>(std::lround(lower.y));
        const Gint top = static_cast<Gint>(std::lround(upper.y));
        output.append("\x1b*m");
        gks::hp::appendRectangle(lower, upper, output);
        for (Gint y = bottom; y <= top; ++y)
        {
            visitPresetRuns(rows, left, right, y, primary, secondary,
                [&](const gks::CellPixelRect &cell, Gint color)
                {
                    raster.fill(cell.left, cell.top, cell.right, cell.bottom, color);
                });
        }
        return true;
    }

    bool fillPresetHatch(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const AreaRows &rows = presetAreas[area.styleIndex - 1];
        preparePictureOutput(output);
        if (canFillPolygon(area, transform, scale))
        {
            selectFill(area.colorIndex, area.styleIndex + 2, output);
            if (!drawPresetRectangle(area, transform, scale, rows, cellMix(area.colorIndex),
                    std::nullopt, output))
            {
                raster.invalidate();
                appendPolygon(area.points, transform, scale, output);
            }
            return true;
        }
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const Gfloat minX = clip ? std::max(transform.w.xmin, clip->xmin) : transform.w.xmin;
        const Gfloat maxX = clip ? std::min(transform.w.xmax, clip->xmax) : transform.w.xmax;
        gks::forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span)
        {
            const Gfloat left = std::max(span.front().x, minX);
            const Gfloat right = std::min(span.back().x, maxX);
            if (left > right)
            {
                return;
            }
            const Gpoint a = gks::mapWorkstationPoint({left, span.front().y}, transform, scale);
            const Gpoint b = gks::mapWorkstationPoint({right, span.back().y}, transform, scale);
            visitPresetRuns(rows, static_cast<Gint>(std::ceil(a.x)),
                static_cast<Gint>(std::floor(b.x)), static_cast<Gint>(std::lround(a.y)),
                area.colorIndex, std::nullopt,
                [&](const gks::CellPixelRect &cell, Gint color) { appendCell(cell, color, output); });
        });
        return true;
    }

    void appendPatternRows(const std::array<unsigned, 8> &rows, std::string &output)
    {
        if (patternRows.select(rows))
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
    }

    static bool canFillPolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale)
    {
        constexpr std::size_t safePointLimit = 105;
        return scale > 0 && std::isfinite(scale)
            && area.points.size() >= 3 && area.points.size() <= safePointLimit
            && std::all_of(area.points.begin(), area.points.end(), [&](const Gpoint &point) {
                return inBounds(point, transform.w) && (!area.clip || inBounds(point, *area.clip));
            });
    }

    static void appendPolygon(const std::vector<Gpoint> &points, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        output.append("\x1b*pfas");
        std::vector<Gpoint> vertices;
        vertices.reserve(points.size());
        for (const Gpoint &point : points)
        {
            vertices.push_back(gks::mapWorkstationPoint(point, transform, scale));
        }
        if (const std::optional<std::size_t> inner = gks::hp::rectangularHole(points, transform, scale))
        {
            gks::hp::appendPolygonContour(vertices, 0, *inner - 1, output);
            output.push_back('a');
            gks::hp::appendPolygonContour(vertices, *inner, 4, output);
        }
        else
        {
            gks::hp::appendPolygonContour(vertices, 0, vertices.size(), output);
        }
        output.push_back('T');
    }

    virtual void prepareFill([[maybe_unused]] std::string &parameters) {}

    void selectFill(Gint color, Gint pattern, std::string &output)
    {
        std::string parameters;
        selectDrawingMode(color, parameters);
        prepareFill(parameters);
        selectAreaPattern(pattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    void selectAreaPattern(Gint pattern, std::string &parameters)
    {
        if (areaPattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('g');
        }
    }

    virtual void selectDrawingMode(Gint colorIndex, std::string &parameters) const
    {
        selectMode(colorIndex == 0 ? '1' : '2', parameters);
    }

    virtual void selectTextDrawingMode(Gint colorIndex, std::string &parameters,
        [[maybe_unused]] std::string &output) const
    {
        selectDrawingMode(colorIndex, parameters);
    }

    void selectMode(char mode, std::string &parameters) const
    {
        if (drawingMode.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectVector(Gint colorIndex, Gint pattern, std::string &output) const
    {
        std::string parameters;
        selectDrawingMode(colorIndex, parameters);
        selectLinePattern(pattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    std::optional<AreaRows> activeAreaRows() const
    {
        const Gint selector = areaPattern.current().value_or(0);
        if (selector >= 3)
        {
            return presetAreas[selector - 3];
        }
        return selector == 2 ? patternRows.current() : std::nullopt;
    }

    bool matchesAreaLine(const std::vector<Gpoint> &points, Gint mask, Gint repeat) const
    {
        const std::optional<std::array<unsigned, 8>> rows = activeAreaRows();
        if (!rows || repeat != 1)
        {
            return false;
        }
        return gks::hp::areaLineMatches(*rows, points, mask);
    }

    void drawNativeDefinedLine(const std::vector<Gpoint> &points, Gint color,
        std::pair<Gint, Gint> definition, std::string &output)
    {
        invalidateGraphics(output);
        const bool useArea = matchesAreaLine(points, definition.first, definition.second);
        if (!useArea && programmedMask.select(definition))
        {
            output.append("\x1b*m").append(std::to_string(definition.first)).push_back(' ');
            output.append(std::to_string(definition.second)).push_back('C');
        }
        selectVector(color, useArea ? 3 : 2, output);
        appendModelVector(points, output);
    }

    bool drawDefinedLine(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output)
    {
        const auto entry = lineDefinitions.find(lineType);
        if (entry == lineDefinitions.end())
        {
            return false;
        }
        const std::pair<Gint, Gint> definition = entry->second;
        gks::hp::renderDefinedLine(points, transform, width, clip, dimensions,
            definition.first, definition.second,
            [&](const std::vector<Gpoint> &device) { drawNativeDefinedLine(device, color, definition, output); },
            [&](const std::vector<Gpoint> &run)
            {
                invalidateGraphics(output);
                selectVector(color, 1, output);
                appendModelVector(run, output);
            },
            [&](const gks::CellPixelRect &cell) { appendCell(cell, color, output); });
        return true;
    }

    void selectLinePattern(Gint pattern, std::string &parameters) const
    {
        if (linePattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('b');
        }
    }

    bool tracksCursorWithoutTrigger(const gks::InputPrompt &prompt) const override
    {
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.echo == GECHO
            && (prompt.promptEchoType == 5
                || (prompt.promptEchoType == 4 && !canUseRubberBand(prompt)));
    }

    void replaceLocatorEcho(std::string next, std::string &output) const
    {
        if (next == locatorEcho)
        {
            return;
        }
        const char previousMode = drawingMode.current().value_or('2');
        const Gint previousPattern = linePattern.current().value_or(1);
        std::string parameters;
        // Both models implement mode 3 as an involution on set mask pixels.
        selectMode('3', parameters);
        selectLinePattern(hostEchoType == 5 ? 11 : 1, parameters);
        gks::hp::appendModeCommand(parameters, output);
        output.append(locatorEcho).append(next).append("\x1b*pA");
        locatorEcho = std::move(next);
        parameters.clear();
        selectMode(previousMode, parameters);
        selectLinePattern(previousPattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    bool canUseRubberBand(const gks::InputPrompt &prompt) const
    {
        const Glimit &area = prompt.area;
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.promptEchoType == 4
            && prompt.echo == GECHO && prompt.initialPosition
            && area.xmin <= 0 && area.xmax >= dimensions.x - 1
            && area.ymin <= 0 && area.ymax >= dimensions.y - 1
            && prompt.initialPosition->x >= 0 && prompt.initialPosition->x < dimensions.x
            && prompt.initialPosition->y >= 0 && prompt.initialPosition->y < dimensions.y;
    }

    void stopRubberBand(std::string &output) const
    {
        if (rubberBand.current() == true)
        {
            rubberBand.select(false);
            output.append("\x1b*dN");
        }
    }

    bool waitForAccessory(const gks::InputPrompt &prompt) const override
    {
        return accessorySelected && hasPositioningDevice && prompt.echo == GECHO
            && prompt.promptEchoType == 1 && prompt.mode != GSAMPLE
            && (prompt.function == GFN_REQUEST_LOCATOR || prompt.function == GFN_REQUEST_PICK);
    }

    static std::optional<gks::InputEvent> decodeTouchChoice(std::string &bytes)
    {
        using gks::InputEventKind;
        const std::size_t end = bytes.find('Q', 3);
        if (end == std::string::npos)
        {
            return std::nullopt;
        }
        // Established normal fields ga..gi select choices 1..9 on touch.
        const bool selected = end == 6 && bytes[3] == 'g'
            && bytes[4] >= 'a' && bytes[4] <= 'i' && bytes[5] == '5';
        const char key = selected ? static_cast<char>('1' + bytes[4] - 'a') : 0;
        bytes.erase(0, end + 1);
        return gks::InputEvent{selected ? InputEventKind::Key : InputEventKind::Idle, {}, key};
    }

    void selectAlphaLayer(bool visible, std::string &output)
    {
        if (activeAlpha.select(visible))
        {
            output.append(visible ? "\x1b*dE" : "\x1b*dF");
        }
    }

    void selectGraphicsLayer(bool visible, std::string &output)
    {
        if (activeGraphics.select(visible))
        {
            output.append(visible ? gks::hp::showGraphics : gks::hp::hideGraphics);
        }
    }

    std::optional<bool> alphaVisible;
    bool graphicsVisible = true;
    bool alphaPrompt = false;
    gks::TerminalAttribute<bool> activeAlpha;
    gks::TerminalAttribute<bool> activeGraphics;
    gks::hp::AlphaMessageLine alphaMessage;
    bool choiceFromTouch = false;
    std::optional<std::chrono::steady_clock::time_point> touchPrefixDeadline;
    void appendModelVector(const std::vector<Gpoint> &points, std::string &output) const
    {
        if (packedVectors)
        {
            gks::hp::appendCompactVector(points, output);
        }
        else
        {
            gks::hp::appendVector(points, output);
        }
    }

    const bool hasPositioningDevice;
    const GraphicsCharset charset;
    const bool packedVectors;
    bool hasUsedRubberBand = false;
    mutable gks::TerminalAttribute<bool> rubberBand;
    bool hostLocatorEcho = false;
    Gint hostEchoType = 1;
    mutable std::string locatorEcho;
    mutable gks::TerminalRasterShadow raster;
    const bool accessorySelected;
    mutable gks::TerminalAttribute<char> drawingMode;
    mutable gks::TerminalAttribute<Gint> linePattern;
    std::map<Gint, std::pair<Gint, Gint>> lineDefinitions;
    gks::TerminalAttribute<std::pair<Gint, Gint>> programmedMask;
    mutable gks::TerminalAttribute<int> labelSize;
    mutable gks::TerminalAttribute<int> labelOrientation;
    mutable gks::TerminalAttribute<bool> labelSlant;
    mutable gks::TerminalAttribute<Gint> labelJustification;
    gks::TerminalAttribute<Gint> areaPattern;
    gks::TerminalAttribute<std::array<unsigned, 8>> patternRows;
};

using ColorLevels = std::array<int, 3>;

ColorLevels hp2397aColorLevels(const Gcobundl &color)
{
    const auto level = [](Gfloat component) { return static_cast<int>(std::lround(component * 3)); };
    return {level(color.red), level(color.green), level(color.blue)};
}

using gks::hp::DitherDensities;

class Hp2397aProtocol : public Hp239xProtocol
{
public:
    using Hp239xProtocol::Hp239xProtocol;

    void open(std::string &output) override
    {
        Hp239xProtocol::open(output);
        output.append("\x1b*v0pR");
        for (std::size_t index = 0; index < palette.size(); ++index)
        {
            palette[index].select(hp2397aColorLevels(gks::hp2397aColors[index]));
        }
    }

    bool openPreserving(std::string &output) override
    {
        preserving = true;
        return Hp239xProtocol::openPreserving(output);
    }

    GError preparePalette(const Ghp2397apalette &request, std::array<Gcobundl, 8> &colors,
        std::string &output)
    {
        if (preserving)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (request.bank < 0 || request.bank >= static_cast<Gint>(banks.size())
            || (request.bank == 0 && request.colors))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (request.bank == 0)
        {
            colors = originalPalette.value_or(desiredPalette);
            for (std::size_t index = 0; index < colors.size(); ++index)
            {
                appendPaletteEntry(index, hp2397aColorLevels(colors[index]), output);
            }
            return GERROR_NONE;
        }

        const std::optional<std::array<Gcobundl, 8>> &saved = banks[request.bank];
        if (!request.colors && !saved)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (request.colors)
        {
            for (std::size_t index = 0; index < colors.size(); ++index)
            {
                const Gcobundl color = request.colors[index];
                if (!(color.red >= 0 && color.red <= 1 && color.green >= 0 && color.green <= 1
                    && color.blue >= 0 && color.blue <= 1))
                {
                    return GERROR_INVALID_ESCAPE_DATA;
                }
                colors[index] = color;
            }
        }
        else
        {
            colors = *saved;
        }

        std::array<ColorLevels, 8> levels{};
        std::transform(colors.begin(), colors.end(), levels.begin(), hp2397aColorLevels);
        interruptCursorRead();
        const std::string bank = std::to_string(request.bank);
        if (residentBanks[request.bank].select(levels))
        {
            output.append("\x1b*v").append(bank).push_back('P');
            for (std::size_t index = 0; index < levels.size(); ++index)
            {
                appendMix(index, levels[index], output);
            }
            output.append("\x1b*vL");
        }
        else
        {
            output.append("\x1b*v").append(bank).append("pL");
        }
        output.append("\x1b*v0P");
        for (std::size_t index = 0; index < levels.size(); ++index)
        {
            palette[index].select(levels[index]);
        }
        return GERROR_NONE;
    }

    void commitPalette(Gint bank, const std::array<Gcobundl, 8> &colors)
    {
        if (bank == 0)
        {
            originalPalette.reset();
        }
        else
        {
            if (!originalPalette)
            {
                originalPalette = desiredPalette;
            }
            banks[bank] = colors;
        }
        desiredPalette = colors;
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        if (index >= 0 && static_cast<std::size_t>(index) < palette.size())
        {
            desiredPalette[index] = color;
            paletteOverrides[index] = true;
            appendPaletteEntry(index, hp2397aColorLevels(color), output);
        }
    }

    void outputCompleted(bool written) override
    {
        Hp239xProtocol::outputCompleted(written);
        primaryPen.outputCompleted(written);
        textPen.outputCompleted(written);
        backgroundPen.outputCompleted(written);
        boundaryPen.outputCompleted(written);
        secondaryPen.outputCompleted(written);
        ditherDefinition.outputCompleted(written);
        ditherSelector.outputCompleted(written);
        for (gks::TerminalAttribute<std::array<ColorLevels, 8>> &bank : residentBanks)
        {
            bank.outputCompleted(written);
        }
        for (gks::TerminalAttribute<ColorLevels> &entry : palette)
        {
            entry.outputCompleted(written);
        }
    }

    void resynchronize(std::string &output) override
    {
        Hp239xProtocol::resynchronize(output);
        if (!preserving)
        {
            output.append("\x1b*v0P");
        }
        for (std::size_t index = 0; index < palette.size(); ++index)
        {
            if (!preserving || paletteOverrides[index])
            {
                appendPaletteEntry(index, hp2397aColorLevels(desiredPalette[index]), output);
            }
        }
    }

    void clear(std::string &output) override
    {
        if (backgroundPen.select(true))
        {
            output.append("\x1b*e0B");
        }
        Hp239xProtocol::clear(output);
    }

private:
    Gint cellMix(Gint color) const override { return color; }

    void selectDrawingMode(Gint colorIndex, std::string &parameters) const override
    {
        selectMode('2', parameters); // Jam1 writes enabled bits with the selected pen.
        selectPrimaryPen(colorIndex, parameters);
    }

    void selectPrimaryPen(Gint index, std::string &parameters) const
    {
        if (primaryPen.select(index))
        {
            parameters.append(std::to_string(index)).push_back('x');
        }
    }

    void selectTextDrawingMode(Gint index, std::string &parameters,
        std::string &output) const override
    {
        selectMode('2', parameters);
        if (textPen.select(index))
        {
            output.append("\x1b*n").append(std::to_string(index)).push_back('X');
        }
    }

    mutable gks::TerminalAttribute<Gint> primaryPen;
    mutable gks::TerminalAttribute<Gint> textPen;

    bool fillIndexedPolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output) override
    {
        const std::optional<std::array<Gint, 64>> tile = indexedTile<8>(area, transform, scale);
        if (!tile)
        {
            return fillDitheredPolygon(area, transform, scale, output);
        }
        const auto [low, high] = std::minmax_element(tile->begin(), tile->end());
        if (std::any_of(tile->begin(), tile->end(),
            [&](Gint index) { return index != *low && index != *high; }))
        {
            return false;
        }
        preparePictureOutput(output);
        const AreaRows rows = binaryPatternRows(*tile, [&](Gint index) { return index == *high; });
        const Gint selector = areaSelector(area.styleIndex, rows);
        if (selector == 2)
        {
            appendPatternRows(rows, output);
        }
        std::string parameters;
        selectMode('4', parameters);
        selectPrimaryPen(*high, parameters);
        if (secondaryPen.select(*low))
        {
            parameters.append(std::to_string(*low)).push_back('y');
        }
        prepareFill(parameters);
        selectAreaPattern(selector, parameters);
        gks::hp::appendModeCommand(parameters, output);
        if (selector != 2 && drawPresetRectangle(area, transform, scale, rows, *high, *low, output))
        {
            return true;
        }
        raster.invalidate();
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    bool fillDitheredPolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        const std::optional<std::array<Gint, 16>> tile = indexedTile<4>(area, transform, scale);
        const std::optional<DitherDensities> densities = tile ? gks::hp::realizeDither(*tile) : std::nullopt;
        if (!densities)
        {
            return false;
        }

        invalidateGraphics(output);
        std::string parameters;
        selectMode('2', parameters);
        const Gint selector = presetDither(*densities);
        if (selector == 1 && ditherDefinition.select(*densities))
        {
            static constexpr std::string_view fraction[]{
                "0", ".0625", ".125", ".1875", ".25", ".3125", ".375", ".4375",
                ".5", ".5625", ".625", ".6875", ".75", ".8125", ".875", ".9375", "1"
            };
            const DitherDensities &levels = *densities;
            parameters.append(fraction[levels[0]]).push_back(',');
            parameters.append(fraction[levels[1]]).push_back(',');
            parameters.append(fraction[levels[2]]).push_back('v');
        }
        if (ditherSelector.select(selector))
        {
            parameters.append(std::to_string(selector)).push_back('w');
        }
        prepareFill(parameters);
        selectAreaPattern(0, parameters);
        gks::hp::appendModeCommand(parameters, output);
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    void prepareFill(std::string &parameters) override
    {
        if (boundaryPen.select(false))
        {
            parameters.push_back('h');
        }
    }

    gks::TerminalAttribute<bool> backgroundPen;
    gks::TerminalAttribute<bool> boundaryPen;
    gks::TerminalAttribute<Gint> secondaryPen;
    static Gint presetDither(const DitherDensities &densities)
    {
        // Section 3-64, expressed as counts of set bits in each 4-by-4 plane.
        static constexpr DitherDensities presets[]{
            {8, 2, 1}, {8, 2, 0}, {16, 4, 0}, {16, 12, 0}, {8, 8, 2}, {0, 8, 8},
            {8, 0, 0}, {0, 8, 2}, {0, 0, 12}, {16, 16, 16}, {0, 0, 0}, {4, 8, 2},
            {0, 8, 8}, {0, 0, 8}, {8, 0, 8}, {8, 2, 1}, {16, 8, 0}, {8, 4, 4}
        };
        const DitherDensities *found = std::find(std::begin(presets), std::end(presets), densities);
        return found == std::end(presets) ? 1 : static_cast<Gint>(found - presets) + 2;
    }

    gks::TerminalAttribute<DitherDensities> ditherDefinition;
    gks::TerminalAttribute<Gint> ditherSelector;

    void appendPaletteEntry(std::size_t index, const ColorLevels &levels, std::string &output)
    {
        if (palette[index].select(levels))
        {
            interruptCursorRead();
            appendMix(index, levels, output);
        }
    }

    static void appendMix(std::size_t index, const ColorLevels &levels, std::string &output)
    {
        static constexpr std::string_view intensity[]{"0", ".33", ".66", "1"};
        output.append("\x1b*v0m").append(intensity[levels[0]]).push_back('a');
        output.append(intensity[levels[1]]).push_back('b');
        output.append(intensity[levels[2]]).push_back('c');
        output.append(std::to_string(index)).push_back('I');
    }

    std::optional<std::array<Gcobundl, 8>> originalPalette;
    std::array<std::optional<std::array<Gcobundl, 8>>, 16> banks;
    std::array<gks::TerminalAttribute<std::array<ColorLevels, 8>>, 16> residentBanks;
    bool preserving = false;
    std::array<bool, gks::hp2397aColors.size()> paletteOverrides{};
    std::array<Gcobundl, gks::hp2397aColors.size()> desiredPalette = gks::hp2397aColors;
    std::array<gks::TerminalAttribute<ColorLevels>, gks::hp2397aColors.size()> palette;
};
}

GError gks::writeHp239xRaster(Workstation &display, const Ghp239xrasterwrite &request,
    bool &changed)
{
    Hp239xProtocol *target = dynamic_cast<Hp239xProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->writeRaster(request, changed, output); });
}

GError gks::setHp239xLayers(Workstation &display, const Ghp239xlayers &request)
{
    Hp239xProtocol *target = dynamic_cast<Hp239xProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->setLayers(request, output); });
}

GError gks::selectHp2397aPalette(Workstation &display, const Ghp2397apalette &request,
    Gcobundl *activeColors)
{
    Hp2397aProtocol *target = dynamic_cast<Hp2397aProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }

    std::array<Gcobundl, 8> colors{};
    const GError status = writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->preparePalette(request, colors, output); });
    if (status == GERROR_NONE)
    {
        target->commitPalette(request.bank, colors);
        std::copy(colors.begin(), colors.end(), activeColors);
    }
    return status;
}

GError gks::setHp239xLinePattern(Workstation &display, const Ghp239xlinepattern &pattern,
    bool &changed)
{
    Hp239xProtocol *target = dynamic_cast<Hp239xProtocol *>(characterTerminalProtocol(display));
    return target ? target->setLinePattern(pattern, changed) : GERROR_ESCAPE_NOT_SUPPORTED;
}

std::optional<gks::hp::DitherDensities> gks::hp::realizeDither(const std::array<Gint, 16> &tile)
{
    // The HP manuals show the screen order from the top. Device Y starts at the bottom.
    static constexpr int priority[]{11, 7, 10, 6, 3, 15, 2, 14, 9, 5, 12, 8, 1, 13, 4, 16};
    DitherDensities densities{};
    for (std::size_t plane = 0; plane < densities.size(); ++plane)
    {
        const int weight = 1 << plane;
        densities[plane] = static_cast<int>(std::count_if(tile.begin(), tile.end(),
            [weight](Gint index) { return (index & weight) != 0; }));
    }
    for (std::size_t cell = 0; cell < tile.size(); ++cell)
    {
        int index = 0;
        for (std::size_t plane = 0; plane < densities.size(); ++plane)
        {
            if (priority[cell] <= densities[plane])
            {
                index |= 1 << plane;
            }
        }
        if (index != tile[cell])
        {
            return std::nullopt;
        }
    }
    return densities;
}

void gks::hp2393a::appendStatusRequest(int parameter, StatusFormat format, std::string &output)
{
    output.append("\x1b*s").append(std::to_string(parameter)).push_back('^');
    if (format.dc1)
    {
        output.push_back('\x11');
    }
}

std::optional<std::string> gks::hp2393a::takeStatus(std::string &bytes, StatusFormat format)
{
    const std::size_t end = bytes.find(format.terminator);
    if (end == std::string::npos)
    {
        return std::nullopt;
    }
    std::string reply = bytes.substr(0, end);
    bytes.erase(0, end + format.terminator.size());
    return reply;
}

void gks::hp2393a::releaseStatusEcho(std::string &output)
{
    output.push_back('\r');
}

GError gks::hp2393a::copyGraphicsToPrinter(TerminalByteSink &sink, Gint unit,
    std::string &queuedInput, StatusFormat format)
{
    return completeDeviceOperation(sink, "\x1b&p7s" + std::to_string(unit ? unit : 4) + "dF",
        queuedInput, format);
}

GError gks::hp2393a::completeDeviceOperation(TerminalByteSink &sink, std::string commands,
    std::string &queuedInput, StatusFormat format)
{
    if (format.dc1)
    {
        commands.push_back('\x11');
    }
    if (!writeTerminalBytes(sink, commands))
    {
        return GERROR_IO_ERROR_WHILE_WRITING_WS;
    }

    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline = Clock::now() + std::chrono::seconds(95);
    std::string frame;
    for (int index = 0; index < 4096; ++index)
    {
        const std::chrono::milliseconds remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        if (remaining.count() <= 0)
        {
            break;
        }
        char byte = 0;
        const TerminalReadResult response =
            sink.readSomeFor(&byte, 1, static_cast<int>(remaining.count()));
        if (response.status != TerminalReadStatus::Data || response.count != 1)
        {
            break;
        }
        if (byte == '\n' && frame.empty())
        {
            continue;
        }
        frame += byte;
        const std::string_view terminator = byte == '\x04' && format.terminator == "\r"
            ? "\x04" : format.terminator;
        const std::string_view received(frame);
        if (received.size() >= terminator.size()
            && received.substr(received.size() - terminator.size()) == terminator)
        {
            const std::string_view status = received.substr(0, received.size() - terminator.size());
            if (status == "S" || status == "F" || status == "U")
            {
                return status == "S" ? GERROR_NONE : GERROR_IO_ERROR_WHILE_WRITING_WS;
            }
            queuedInput += frame;
            frame.clear();
        }
    }
    queuedInput += frame;
    return GERROR_IO_ERROR_WHILE_READING_WS;
}

std::optional<gks::hp2393a::CursorStatus> gks::hp2393a::decodeCursorStatus(
    std::string_view reply, bool withKey)
{
    if (reply.size() != (withKey ? 17 : 13) || reply[6] != ','
        || (withKey && (reply[13] != ','
            || reply.find_first_not_of("0123456789", 14) != std::string_view::npos)))
    {
        return std::nullopt;
    }
    const auto isCoordinate = [](std::string_view field)
    {
        return (field.front() == '+' || field.front() == '-')
            && field.find_first_not_of("0123456789", 1) == std::string_view::npos;
    };
    int x = 0;
    int y = 0;
    int key = 0;
    constexpr Gint peripheralSelect = 128; // Also used by the keyboard Select chord.
    if (!isCoordinate(reply.substr(0, 6)) || !isCoordinate(reply.substr(7, 6))
        || !hp::readDecimal(reply, x) || !hp::readDecimal(reply, y)
        || (withKey && (!hp::readDecimal(reply, key)
            || (key != peripheralSelect && (key < 32 || key > 126)))))
    {
        return std::nullopt;
    }
    return CursorStatus{{static_cast<Gfloat>(x), static_cast<Gfloat>(y)}, key};
}

namespace
{
std::optional<std::string> exchangeStatus(gks::TerminalByteSink &sink, std::string_view command,
    gks::hp2393a::StatusFormat format, bool releaseOnFailure = false)
{
    if (!gks::writeTerminalBytes(sink, command))
    {
        return std::nullopt;
    }
    std::string bytes;
    int idleReads = 0;
    while (idleReads < 20 && bytes.size() < 96)
    {
        char byte;
        const gks::TerminalReadResult read = sink.readSome(&byte, 1);
        if (read.status == gks::TerminalReadStatus::Timeout)
        {
            ++idleReads;
            continue;
        }
        if (read.status != gks::TerminalReadStatus::Data || read.count != 1)
        {
            break;
        }
        bytes.push_back(byte);
        if (std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, format))
        {
            gks::hp2393a::releaseStatusEcho(bytes);
            return gks::writeTerminalBytes(sink, bytes) ? std::move(reply) : std::nullopt;
        }
        idleReads = 0;
    }
    if (releaseOnFailure)
    {
        bytes.clear();
        gks::hp2393a::releaseStatusEcho(bytes);
        gks::writeTerminalBytes(sink, bytes);
    }
    return std::nullopt;
}
}

std::optional<std::string> gks::hp2393a::readStatus(TerminalByteSink &sink, int parameter,
    StatusFormat format, bool releaseOnFailure)
{
    std::string command;
    appendStatusRequest(parameter, format, command);
    return exchangeStatus(sink, command, format, releaseOnFailure);
}

namespace
{
Gipoint readRaster(gks::TerminalByteSink &sink, gks::hp2393a::StatusFormat format)
{
    if (sink.supportsRead())
    {
        const std::optional<std::string> reply = readStatus(sink, 5, format);
        if (reply && (*reply == "+00000,+00000,+00639,+00399,00003.,00003.,"
            || *reply == "+00000,+00000,+00639,+00399,00003.,00003."))
        {
            return {640, 400};
        }
    }
    return {gks::hp2393aWidth, gks::hp2393aHeight};
}
}

std::shared_ptr<const gks::IndexedPattern> gks::hp2393aDefaultPattern()
{
    static const std::shared_ptr<const IndexedPattern> pattern = []
    {
        std::vector<Gint> colors(64);
        for (std::size_t i = 0; i < colors.size(); ++i)
        {
            colors[i] = (i / 8 + i % 8) % 2 == 0 ? 1 : 0;
        }
        return std::make_shared<IndexedPattern>(IndexedPattern{{8, 8}, std::move(colors)});
    }();
    return pattern;
}

std::optional<std::array<unsigned, 8>> gks::hp::areaPresetRows(Gint selector)
{
    const Gint index = selector - 3;
    if (index >= 0 && index < static_cast<Gint>(presetAreas.size()))
    {
        return presetAreas[index];
    }
    return std::nullopt;
}

std::shared_ptr<const gks::IndexedPattern> gks::hp239xPresetPattern(Gint index)
{
    if (index < 2 || index > 9)
    {
        return nullptr;
    }
    const AreaRows &rows = presetAreas[index - 2];
    std::vector<Gint> colors(64);
    for (Gint y = 0; y < 8; ++y)
    {
        for (Gint x = 0; x < 8; ++x)
        {
            colors[y * 8 + x] = presetAreaBit(rows, x, (8 - y) % 8) ? 1 : 0;
        }
    }
    return std::make_shared<IndexedPattern>(IndexedPattern{{8, 8}, std::move(colors)});
}

void gks::hp2393aPredefinedPattern(Gint index, Gint capacity, Gptbundl &value)
{
    std::shared_ptr<const IndexedPattern> pattern = hp239xPresetPattern(index);
    if (!pattern)
    {
        pattern = hp2393aDefaultPattern();
    }
    value.dimensions = pattern->dimensions;
    if (value.colors && capacity > 0)
    {
        std::copy_n(pattern->colors.begin(),
            std::min<std::size_t>(capacity, pattern->colors.size()), value.colors);
    }
}

gks::hp2393a::StatusFormat gks::hp2393a::parseStatusFormat(const Gconn *&connection)
{
    gks::hp2393a::StatusFormat format;
    if (connection)
    {
        std::string_view remaining(connection);
        const auto takePrefix = [&](std::string_view prefix)
        {
            if (remaining.substr(0, prefix.size()) != prefix)
            {
                return false;
            }
            remaining.remove_prefix(prefix.size());
            return true;
        };
        format.dc1 = !takePrefix("nodc1:");
        if (takePrefix("crlf:"))
        {
            format.terminator = "\r\n";
        }
        else if (takePrefix("rs:"))
        {
            format.terminator = "\x1e";
        }
        connection = remaining.data();
    }
    return format;
}

template<typename Protocol>
static std::unique_ptr<gks::Workstation> openHp239xWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, gks::hp2393a::StatusFormat format,
    gks::TerminalOpenMode mode, GraphicsCharset charset = GraphicsCharset::Ascii,
    bool useAccessory = false, std::optional<bool> highRaster = std::nullopt)
{
    if (!sink)
    {
        return nullptr;
    }
    Gipoint raster{};
    if (highRaster)
    {
        const std::string_view command = *highRaster ? "\x1b*d0 0 639 399y" : "\x1b*d0 0 511 389y";
        if (!gks::writeTerminalBytes(*sink, command))
        {
            return nullptr;
        }
        raster = *highRaster ? Gipoint{640, 400} : Gipoint{512, 390};
    }
    else
    {
        raster = readRaster(*sink, format);
    }
    const bool hasPositioningDevice = sink->supportsRead() && readStatus(*sink, 32, format) == "1";
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<Protocol>(raster, format, hasPositioningDevice, charset, useAccessory,
            std::is_same_v<Protocol, Hp239xProtocol>),
        raster, mode);
}

template<typename Protocol>
static std::unique_ptr<gks::Workstation> openHp239xConnection(const Gconn *connection,
    gks::TerminalOpenMode mode)
{
    std::optional<bool> highRaster;
    if (connection)
    {
        const std::string_view address(connection);
        if (address.substr(0, 11) == "raster=640:" || address.substr(0, 11) == "raster=512:")
        {
            if (mode == gks::TerminalOpenMode::PreservePicture)
            {
                return nullptr;
            }
            highRaster = address.substr(0, 11) == "raster=640:";
            connection += std::string_view("raster=640:").size();
        }
    }
    const bool useAccessory = connection && std::string_view(connection).substr(0, 4) == "hil:";
    if (useAccessory)
    {
        connection += 4;
    }
    const GraphicsCharset charset = gks::hp::parseGraphicsCharset(connection);
    const gks::hp2393a::StatusFormat format = gks::hp2393a::parseStatusFormat(connection);
    return openHp239xWithMode<Protocol>(gks::openTerminalByteStream(connection), format, mode,
        charset, useAccessory, highRaster);
}

std::unique_ptr<gks::Workstation> gks::openHp2393a(const Gconn *connection)
{
    return openHp239xConnection<Hp239xProtocol>(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openHp2393aPreserving(const Gconn *connection)
{
    return openHp239xConnection<Hp239xProtocol>(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openHp2393aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format, bool useAccessory)
{
    return openHp239xWithMode<Hp239xProtocol>(std::move(sink), format,
        TerminalOpenMode::Standard, GraphicsCharset::Ascii, useAccessory);
}

namespace
{
bool readColorFlag(std::string_view &reply, unsigned mask, unsigned bit, std::optional<bool> &result)
{
    if ((mask & bit) == 0)
    {
        return true;
    }
    if (reply.empty() || (reply.front() != '0' && reply.front() != '1')
        || (reply.size() > 1 && reply[1] != ','))
    {
        return false;
    }
    result = reply.front() == '1';
    reply.remove_prefix(std::min<std::size_t>(reply.size(), 2));
    return true;
}

std::optional<std::array<Gfloat, 3>> readColorChannels(std::string_view &reply)
{
    std::array<Gfloat, 3> channels{};
    for (Gfloat &channel : channels)
    {
        const std::size_t end = reply.find(',');
        const std::string_view field = reply.substr(0, end);
        if (field.size() != 6 || field[1] != '.'
            || (field[0] != '0' && field[0] != '1')
            || field.find_first_not_of("0123456789", 2) != std::string_view::npos)
        {
            return std::nullopt;
        }
        int fraction = 0;
        std::string_view digits = field.substr(2);
        if (!gks::hp::readDecimal(digits, fraction) || (field[0] == '1' && fraction != 0))
        {
            return std::nullopt;
        }
        channel = static_cast<Gfloat>(field[0] - '0') + fraction / 10000.0f;
        reply.remove_prefix(end == std::string_view::npos ? reply.size() : end + 1);
    }
    return channels;
}

std::optional<gks::hp2397a::ColorStatus> decodeColorStatus(std::string_view reply, unsigned mask)
{
    gks::hp2397a::ColorStatus status;
    if (reply.empty() || reply.back() == ','
        || !readColorFlag(reply, mask, 1, status.defined)
        || !readColorFlag(reply, mask, 2, status.loaded)
        || !readColorFlag(reply, mask, 4, status.usesHsl))
    {
        return std::nullopt;
    }
    if ((mask & 8) != 0)
    {
        int index = 0;
        if (!gks::hp::readDecimal(reply, index) || index < 0 || index > 15)
        {
            return std::nullopt;
        }
        status.loadedIndex = index;
    }
    if ((mask & 16) != 0)
    {
        const std::optional<std::array<Gfloat, 3>> rgb = readColorChannels(reply);
        if (!rgb)
        {
            return std::nullopt;
        }
        status.rgb = Gcobundl{(*rgb)[0], (*rgb)[1], (*rgb)[2]};
    }
    if ((mask & 32) != 0)
    {
        status.hsl = readColorChannels(reply);
        if (!status.hsl)
        {
            return std::nullopt;
        }
    }
    return reply.empty() ? std::optional<gks::hp2397a::ColorStatus>{status} : std::nullopt;
}
}

std::optional<gks::hp2397a::ColorStatus> gks::hp2397a::readColorStatus(
    TerminalByteSink &sink, unsigned mask, int mix, int palette, hp2393a::StatusFormat format)
{
    if (!sink.supportsRead() || mask == 0 || mask > 63
        || mix < 0 || mix > 7 || palette < 0 || palette > 15)
    {
        return std::nullopt;
    }
    std::string command = "\x1b*v" + std::to_string(mask) + ' ' + std::to_string(mix)
        + ' ' + std::to_string(palette) + '^';
    if (format.dc1)
    {
        command.push_back('\x11');
    }
    const std::optional<std::string> reply = exchangeStatus(sink, command, format);
    return reply ? decodeColorStatus(*reply, mask) : std::nullopt;
}

Gcobundl gks::realizeHp2397aColor(const Gcobundl &color)
{
    const ColorLevels levels = hp2397aColorLevels(color);
    return {levels[0] / 3.0f, levels[1] / 3.0f, levels[2] / 3.0f};
}

std::unique_ptr<gks::Workstation> gks::openHp2397a(const Gconn *connection)
{
    return openHp239xConnection<Hp2397aProtocol>(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openHp2397aPreserving(const Gconn *connection)
{
    return openHp239xConnection<Hp2397aProtocol>(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openHp2397aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format, bool useAccessory)
{
    return openHp239xWithMode<Hp2397aProtocol>(std::move(sink), format,
        TerminalOpenMode::Standard, GraphicsCharset::Ascii, useAccessory);
}
