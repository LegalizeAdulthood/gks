#include <gks/character_terminal.h>
#include <gks/hp2393a.h>
#include <gks/hp2397a.h>
#include <gks/hp_graphics.h>
#include <gks/polyline.h>
#include <gks/raster_pattern.h>

#include <algorithm>
#include <array>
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

struct NativeLabel
{
    Gpoint origin;
    int size;
    int orientation;
};

std::optional<NativeLabel> realizeLabel(const gks::Text &text, const Gtran &transform,
    Gextent &extent)
{
    if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
        || text.string.empty() || text.string.size() > 73
        || !std::all_of(text.string.begin(), text.string.end(),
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

    const Gfloat width = gks::hp::labelCellWidth * size * static_cast<Gfloat>(text.string.size());
    const Gfloat height = gks::hp::labelCellHeight * size;
    const Gfloat along = text.alignment.hor == GAH_CENTER ? width / 2 :
        text.alignment.hor == GAH_RIGHT ? width : 0;
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{std::round(anchor.x - along * axes->right.x),
        std::round(anchor.y - along * axes->right.y)};
    const auto fromDevice = [&](Gfloat x, Gfloat y)
    {
        return Gpoint{transform.w.xmin +
                (origin.x + x * axes->right.x + y * axes->up.x - transform.v.xmin) / scale,
            transform.w.ymin +
                (origin.y + x * axes->right.y + y * axes->up.y - transform.v.ymin) / scale};
    };
    const Gpoint lower = fromDevice(0, 0);
    const Gpoint right = fromDevice(width, 0);
    const Gpoint upper = fromDevice(width, height);
    const Gpoint left = fromDevice(0, height);
    for (const Gpoint &corner : {lower, right, upper, left})
    {
        if (!inBounds(corner, transform.w) || (text.clip && !inBounds(corner, *text.clip)))
        {
            return std::nullopt;
        }
    }
    extent = {right, lower, right, upper, left};
    return NativeLabel{origin, static_cast<int>(size), static_cast<int>(axes - labelAxes) + 1};
}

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

class Hp239xProtocol : public gks::TerminalProtocol
{
public:
    Hp239xProtocol(Gipoint dimensions, gks::hp2393a::StatusFormat statusFormat,
        bool hasPositioningDevice)
        : dimensions(dimensions), statusFormat(statusFormat), hasPositioningDevice(hasPositioningDevice),
          raster(dimensions.x, dimensions.y) {}

    void open(std::string &output) override
    {
        output.append(gks::hp::showGraphics);
        if (hasPositioningDevice)
        {
            output.append("\x1b*j0E");
        }
    }
    void clear(std::string &output) override
    {
        cursorReadPending = false;
        raster.clear();
        output.append(gks::hp::clearGraphics);
    }
    void resynchronize(std::string &output) override { open(output); }
    void close(std::string &output) override { output.append(gks::hp::hideGraphics); }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }
    bool pollsNativeEvents() const override { return true; }

    void pollInput(std::string &output) override
    {
        if (!graphicsInput || queuedTrigger || cursorReadPending)
        {
            return;
        }
        if (samplingCursor || keyForPosition)
        {
            requestCursor(3, output);
        }
        else if (!keyDrivenCursor)
        {
            requestCursor(4, output);
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        graphicsInput = gks::usesGraphicsCursor(prompt.function);
        strokeInput = prompt.function == GFN_REQUEST_STROKE;
        samplingCursor = prompt.continuous && prompt.mode == GSAMPLE;
        cursorEcho = prompt.echo == GECHO;
        keyDrivenCursor = !samplingCursor && !cursorEcho;
        cursorReadPending = false;
        queuedTrigger = false;
        keyForPosition.reset();
        if (!graphicsInput)
        {
            return;
        }
        if (prompt.initialPosition && hasPosition(*prompt.initialPosition))
        {
            output.append("\x1b*d");
            gks::hp::appendPosition(*prompt.initialPosition, output);
            output.push_back('O');
        }
        if (samplingCursor || keyDrivenCursor)
        {
            output.append(cursorEcho ? "\x1b*dK" : "\x1b*dL");
        }
        else
        {
            requestCursor(4, output);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEventKind;
        if (!graphicsInput || (!bytes.empty() && (bytes.front() == '\x03' || bytes.front() == '\x1b')))
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (std::exchange(queuedTrigger, false))
        {
            return gks::InputEvent{InputEventKind::Trigger, {}};
        }
        if (keyDrivenCursor && !keyForPosition)
        {
            return requestKeyPosition(bytes, output);
        }
        const std::optional<std::string> frame = gks::hp2393a::takeStatus(bytes, statusFormat);
        if (!frame)
        {
            return std::nullopt;
        }
        cursorReadPending = false;
        gks::hp2393a::releaseStatusEcho(output);
        const std::optional<gks::hp2393a::CursorStatus> cursor =
            gks::hp2393a::decodeCursorStatus(*frame, !samplingCursor && !keyDrivenCursor);
        if (!cursor || !hasPosition(cursor->position))
        {
            return gks::InputEvent{InputEventKind::Failed, {}};
        }

        if (samplingCursor)
        {
            return gks::InputEvent{InputEventKind::Position, cursor->position};
        }

        const Gint key = keyDrivenCursor ? *std::exchange(keyForPosition, std::nullopt) : cursor->key;
        queuedTrigger = !strokeInput || key == '.';
        if (!queuedTrigger && !keyDrivenCursor)
        {
            requestCursor(4, output);
        }
        return gks::InputEvent{InputEventKind::Position, cursor->position};
    }

    void endInput(std::string &output) override
    {
        if (graphicsInput && (cursorEcho || cursorReadPending))
        {
            output.append("\x1b*dL");
        }
        graphicsInput = false;
        cursorReadPending = false;
        keyForPosition.reset();
        queuedTrigger = false;
    }

    void outputCompleted(bool written) override
    {
        if (!written)
        {
            cursorReadPending = false;
        }
        raster.outputCompleted(written);
        drawingMode.outputCompleted(written);
        linePattern.outputCompleted(written);
        labelSize.outputCompleted(written);
        labelOrientation.outputCompleted(written);
        labelDefaults.outputCompleted(written);
        areaPattern.outputCompleted(written);
        patternRows.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        invalidateGraphics();
        selectVector(colorIndex, gks::hp::linePattern(lineType) - '0', output);
        gks::hp::appendVector(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        invalidateGraphics();
        appendPoint(deviceCenter, colorIndex, output);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<NativeLabel> label = realizeLabel(text, transform, extent);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            invalidateGraphics();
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
            if (labelDefaults.select(true))
            {
                parameters.append("p1q");
            }
            gks::hp::appendModeCommand(parameters, *output);
            gks::hp::appendLabel(label->origin, text.string, *output);
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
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
        invalidateGraphics();
        selectFill(area.colorIndex, 1, output);
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint size, Gint *colors, std::size_t stride) const override
    {
        return raster.read(upperLeft, size, colors, stride);
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::hp::forEachCell(array, transform, dimensions,
            [&](const gks::CellPixelRect &cell, Gint color) { appendCell(cell, color, output); });
    }

protected:
    void requestCursor(int parameter, std::string &output)
    {
        gks::hp2393a::appendStatusRequest(parameter, statusFormat, output);
        cursorReadPending = true;
    }

    void interruptCursorRead() const
    {
        // Graphics and palette escape sequences cancel an armed cursor wait.
        cursorReadPending = false;
    }

    void invalidateGraphics() const
    {
        interruptCursorRead();
        raster.invalidate();
    }

    bool hasPosition(const Gpoint &position) const
    {
        return inBounds(position,
            {0, dimensions.x - 1.0f, 0, dimensions.y - 1.0f});
    }

    std::optional<gks::InputEvent> requestKeyPosition(std::string &bytes, std::string &output)
    {
        using gks::InputEventKind;
        const std::optional<gks::InputEvent> event = gks::decodeTerminalKey(bytes);
        if (!event || (event->kind != InputEventKind::Trigger
            && (event->kind != InputEventKind::Key || event->key < ' ' || event->key > '~')))
        {
            return event;
        }
        keyForPosition = event->kind == InputEventKind::Trigger ? '.' : event->key;
        requestCursor(3, output);
        return gks::InputEvent{InputEventKind::Idle, {}};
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
        cursorReadPending = false;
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
            gks::hp::appendVector({lower, upper}, output);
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
        invalidateGraphics();
        appendPatternRows(binaryPatternRows(*tile, [](Gint color) { return color != 0; }), output);
        std::string parameters;
        selectMode('4', parameters); // Jam writes the foreground and background bits.
        selectAreaPattern(2, parameters);
        gks::hp::appendModeCommand(parameters, output);
        appendPolygon(area.points, transform, scale, output);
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
        const char *separator = "";
        for (const Gpoint &point : points)
        {
            output.append(separator);
            gks::hp::appendPosition(gks::mapWorkstationPoint(point, transform, scale), output);
            separator = " ";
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

    void selectLinePattern(Gint pattern, std::string &parameters) const
    {
        if (linePattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('b');
        }
    }

    const Gipoint dimensions;
    const gks::hp2393a::StatusFormat statusFormat;
    const bool hasPositioningDevice;
    bool graphicsInput = false;
    bool strokeInput = false;
    bool keyDrivenCursor = false;
    bool samplingCursor = false;
    bool cursorEcho = false;
    bool queuedTrigger = false;
    mutable bool cursorReadPending = false;
    std::optional<Gchar> keyForPosition;
    mutable gks::TerminalRasterShadow raster;
    mutable gks::TerminalAttribute<char> drawingMode;
    mutable gks::TerminalAttribute<Gint> linePattern;
    mutable gks::TerminalAttribute<int> labelSize;
    mutable gks::TerminalAttribute<int> labelOrientation;
    mutable gks::TerminalAttribute<bool> labelDefaults;
    gks::TerminalAttribute<Gint> areaPattern;
    gks::TerminalAttribute<std::array<unsigned, 8>> patternRows;
};

using ColorLevels = std::array<int, 3>;

ColorLevels hp2397aColorLevels(const Gcobundl &color)
{
    const auto level = [](Gfloat component) { return static_cast<int>(std::lround(component * 3)); };
    return {level(color.red), level(color.green), level(color.blue)};
}

using DitherDensities = std::array<int, 3>;

std::optional<DitherDensities> realizeDither(const std::array<Gint, 16> &tile)
{
    // Section 3-62 gives the screen order. Device coordinates start at the bottom.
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

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        if (index >= 0 && static_cast<std::size_t>(index) < palette.size())
        {
            desiredPalette[index] = color;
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
        userDither.outputCompleted(written);
        for (gks::TerminalAttribute<ColorLevels> &entry : palette)
        {
            entry.outputCompleted(written);
        }
    }

    void resynchronize(std::string &output) override
    {
        Hp239xProtocol::open(output);
        output.append("\x1b*v0P");
        for (std::size_t index = 0; index < palette.size(); ++index)
        {
            appendPaletteEntry(index, hp2397aColorLevels(desiredPalette[index]), output);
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
        invalidateGraphics();
        appendPatternRows(binaryPatternRows(*tile, [&](Gint index) { return index == *high; }),
            output);
        std::string parameters;
        selectMode('4', parameters);
        selectPrimaryPen(*high, parameters);
        if (secondaryPen.select(*low))
        {
            parameters.append(std::to_string(*low)).push_back('y');
        }
        prepareFill(parameters);
        selectAreaPattern(2, parameters);
        gks::hp::appendModeCommand(parameters, output);
        appendPolygon(area.points, transform, scale, output);
        return true;
    }

    bool fillDitheredPolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        const std::optional<std::array<Gint, 16>> tile = indexedTile<4>(area, transform, scale);
        const std::optional<DitherDensities> densities = tile ? realizeDither(*tile) : std::nullopt;
        if (!densities)
        {
            return false;
        }

        invalidateGraphics();
        std::string parameters;
        selectMode('2', parameters);
        if (ditherDefinition.select(*densities))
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
        if (userDither.select(true))
        {
            parameters.append("1w");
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
    gks::TerminalAttribute<DitherDensities> ditherDefinition;
    gks::TerminalAttribute<bool> userDither;

    void appendPaletteEntry(std::size_t index, const ColorLevels &levels, std::string &output)
    {
        static constexpr std::string_view intensity[]{"0", ".33", ".66", "1"};
        if (palette[index].select(levels))
        {
            interruptCursorRead();
            output.append("\x1b*v0m").append(intensity[levels[0]]).push_back('a');
            output.append(intensity[levels[1]]).push_back('b');
            output.append(intensity[levels[2]]).push_back('c');
            output.append(std::to_string(index)).push_back('I');
        }
    }

    std::array<Gcobundl, gks::hp2397aColors.size()> desiredPalette = gks::hp2397aColors;
    std::array<gks::TerminalAttribute<ColorLevels>, gks::hp2397aColors.size()> palette;
};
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

void gks::hp2393aPredefinedPattern([[maybe_unused]] Gint index, Gint capacity, Gptbundl &value)
{
    const std::shared_ptr<const IndexedPattern> pattern = hp2393aDefaultPattern();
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

std::unique_ptr<gks::Workstation> gks::openHp2393a(const Gconn *connection)
{
    const hp2393a::StatusFormat format = hp2393a::parseStatusFormat(connection);
    return openHp2393aWithSink(openTerminalByteStream(connection), format);
}

std::unique_ptr<gks::Workstation> gks::openHp2393aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format)
{
    if (!sink)
    {
        return nullptr;
    }
    const Gipoint raster = readRaster(*sink, format);
    const bool hasPositioningDevice = sink->supportsRead() && readStatus(*sink, 32, format) == "1";
    return openCharacterTerminal(std::move(sink),
        std::make_unique<Hp239xProtocol>(raster, format, hasPositioningDevice), raster);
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
    const hp2393a::StatusFormat format = hp2393a::parseStatusFormat(connection);
    return openHp2397aWithSink(openTerminalByteStream(connection), format);
}

std::unique_ptr<gks::Workstation> gks::openHp2397aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format)
{
    if (!sink)
    {
        return nullptr;
    }
    const Gipoint raster = readRaster(*sink, format);
    const bool hasPositioningDevice = sink->supportsRead() && readStatus(*sink, 32, format) == "1";
    return openCharacterTerminal(std::move(sink),
        std::make_unique<Hp2397aProtocol>(raster, format, hasPositioningDevice), raster);
}
