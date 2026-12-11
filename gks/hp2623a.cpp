#include <gks/character_terminal.h>
#include <gks/hardcopy.h>
#include <gks/hp2623a.h>
#include <gks/hp2627a.h>
#include <gks/hp_cursor.h>
#include <gks/hp_graphics.h>
#include <gks/raster_pattern.h>
#include <gks/terminal_control.h>
#include <gks/terminal_stroke.h>

#include <array>
#include <map>
#include <utility>

namespace
{
using PatternRows = std::array<unsigned, 8>;

constexpr std::array<PatternRows, 6> monoPresets{{
    {170, 85, 170, 85, 170, 85, 170, 85},
    {24, 36, 66, 129, 129, 66, 36, 24},
    {60, 66, 129, 129, 129, 129, 66, 60},
    {51, 51, 204, 204, 51, 51, 204, 204},
    {0, 85, 0, 85, 0, 85, 0, 85},
    {15, 15, 15, 15, 240, 240, 240, 240}
}};

bool patternBit(const PatternRows &rows, Gint x, Gint y)
{
    return (rows[y % 8] & (128u >> (x % 8))) != 0;
}

template<typename Run>
void forEachHatchRun(const PatternRows &rows, Gint left, Gint right, Gint y, const Run &run)
{
    for (Gint x = left; x <= right;)
    {
        if (!patternBit(rows, x, y))
        {
            ++x;
            continue;
        }
        const Gint first = x++;
        while (x <= right && patternBit(rows, x, y))
        {
            ++x;
        }
        run(first, x);
    }
}

template<int period>
std::optional<std::array<Gint, period * period>> sampleTile(const gks::FillArea &area,
    const Gtran &transform, Gfloat scale)
{
    const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
    if (period % grid.width != 0 || period % grid.height != 0)
    {
        return std::nullopt;
    }
    std::array<Gint, period * period> colors{};
    const auto wrap = [](int value, int size) { return (value % size + size) % size; };
    for (int y = 0; y < period; ++y)
    {
        for (int x = 0; x < period; ++x)
        {
            colors[y * period + x] = gks::indexedPatternColor(*area.indexedPattern, grid,
                wrap(x - grid.xOrigin, grid.width), wrap(-y - grid.yOrigin, grid.height));
        }
    }
    return colors;
}

template<typename IsForeground>
PatternRows patternRows(const std::array<Gint, 64> &colors, const IsForeground &foreground)
{
    PatternRows rows{};
    for (std::size_t i = 0; i < colors.size(); ++i)
    {
        rows[i / 8] |= static_cast<unsigned>(foreground(colors[i])) << (7 - i % 8);
    }
    return rows;
}

struct PixelRectangle
{
    int left;
    int bottom;
    int right;
    int top;
};

PixelRectangle cellRectangle(const gks::CellPixelRect &cell, Gint height)
{
    const Gint bottomRow = height - 1;
    return {cell.left, bottomRow - (cell.bottom - 1), cell.right - 1, bottomRow - cell.top};
}

Gpoint lowerLeft(const PixelRectangle &pixels)
{
    return {static_cast<Gfloat>(pixels.left), static_cast<Gfloat>(pixels.bottom)};
}

Gpoint upperRight(const PixelRectangle &pixels)
{
    return {static_cast<Gfloat>(pixels.right), static_cast<Gfloat>(pixels.top)};
}

PixelRectangle clipRectangle(const gks::FillArea &area, const Gtran &transform, Gfloat scale)
{
    const Gpoint &a = area.points[0];
    const Gpoint &b = area.points[2];
    const Glimit &clip = area.clip ? *area.clip : transform.w;
    const Gpoint lower = gks::mapWorkstationPoint(
        {std::max({std::min(a.x, b.x), clip.xmin, transform.w.xmin}),
            std::max({std::min(a.y, b.y), clip.ymin, transform.w.ymin})}, transform, scale);
    const Gpoint upper = gks::mapWorkstationPoint(
        {std::min({std::max(a.x, b.x), clip.xmax, transform.w.xmax}),
            std::min({std::max(a.y, b.y), clip.ymax, transform.w.ymax})}, transform, scale);
    if (!(lower.x <= upper.x && lower.y <= upper.y))
    {
        return {1, 1, 0, 0};
    }

    return {static_cast<int>(std::ceil(std::max(0.0f, lower.x))),
        static_cast<int>(std::ceil(std::max(0.0f, lower.y))),
        static_cast<int>(std::floor(std::min(upper.x, gks::hp2623aWidth - 1.0f))),
        static_cast<int>(std::floor(std::min(upper.y, gks::hp2623aHeight - 1.0f)))};
}

template<typename Points>
void forgetPath(gks::TerminalRasterShadow &raster, const Points &points)
{
    const auto horizontal = std::minmax_element(points.begin(), points.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.x < b.x; });
    const auto vertical = std::minmax_element(points.begin(), points.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.y < b.y; });
    raster.forget(std::lround(horizontal.first->x), std::lround(vertical.first->y),
        std::lround(horizontal.second->x) + 1, std::lround(vertical.second->y) + 1);
}

void selectAttribute(gks::TerminalAttribute<Gint> &current, Gint value, char command,
    std::string &parameters)
{
    if (current.select(value))
    {
        parameters.append(std::to_string(value)).push_back(command);
    }
}

class Hp262xProtocol : public gks::hp::CursorProtocol, public gks::TerminalNativePolyline,
    public gks::TerminalHardcopy
{
public:
    virtual bool hasIntegralPrinterOption() const { return false; }

    Hp262xProtocol(gks::hp2393a::StatusFormat format, gks::hp::GraphicsCharset charset,
        bool tablet)
        : CursorProtocol({gks::hp2623aWidth, gks::hp2623aHeight}, format), charset(charset),
          tablet(tablet) {}

    GError validateCopy(const gks::TerminalByteSink &sink, const Ghardcopy &request) const override
    {
        if (!sink.supportsRead() || request.destination != GHC_PRINTER)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const bool printer = request.unit == 0 || request.unit == 4
            || (request.unit == 6 && hasIntegralPrinterOption());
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
            result.completion = GHC_COMPLETED;
        }
        return status;
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        hostLocatorEcho = tracksCursorWithoutTrigger(prompt);
        hostEchoType = prompt.promptEchoType;
        tabletStroke = tablet && prompt.function == GFN_REQUEST_STROKE && prompt.echo == GECHO
            && prompt.mode != GSAMPLE;
        if (tabletStroke)
        {
            output.append("\x1b*j1D");
        }
        CursorProtocol::beginInput(prompt, output);
        alphaMessage.begin(prompt, output);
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
        // A pen-down report can begin with the tablet's stroke prefix.
        constexpr std::string_view strokePrefixes = "}{][";
        if (tabletStroke && !bytes.empty()
            && strokePrefixes.find(bytes.front()) != std::string_view::npos)
        {
            bytes.erase(0, 1);
        }
        return CursorProtocol::decodeInput(bytes, output);
    }

    void endInput(std::string &output) override
    {
        replaceLocatorEcho({}, output);
        hostLocatorEcho = false;
        CursorProtocol::endInput(output);
        if (std::exchange(tabletStroke, false))
        {
            output.append("\x1b*j0D");
        }
        alphaMessage.end(output);
    }

    void pollInputOnTimeout(std::string &output) override
    {
        if (hostLocatorEcho || tablet)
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
        std::string geometry;
        if (echo)
        {
            const Glimit bounds{std::max(0.0f, echo->area.xmin),
                std::min(dimensions.x - 1.0f, echo->area.xmax), std::max(0.0f, echo->area.ymin),
                std::min(dimensions.y - 1.0f, echo->area.ymax)};
            if (hostEchoType == 5)
            {
                gks::hp::appendEchoRectangle(*echo, bounds, geometry);
            }
            else
            {
                for (const gks::EchoPath &path : echo->paths)
                {
                    gks::forEachClippedPolyline(path.points, bounds, [&](const std::vector<Gpoint> &span)
                    {
                        gks::hp::appendCompactVector(span, geometry);
                    });
                }
            }
        }
        replaceLocatorEcho(std::move(geometry), output);
    }

    GError editRaster(const Ghp262xrasterop &request, bool &changed, std::string &output)
    {
        const auto &[left, bottom] = request.lowerLeft;
        const auto &[right, top] = request.upperRight;
        if (left < 0 || bottom < 0 || right >= dimensions.x || top >= dimensions.y
            || right < left || top < bottom
            || (request.operation != GHP262X_ERASE && request.operation != GHP262X_COMPLEMENT))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        editRaster({left, bottom, right, top}, request.operation, output);
        changed = true;
        return GERROR_NONE;
    }

    GError setLinePattern(const Ghp262xlinepattern &pattern, bool &changed)
    {
        const bool standard = pattern.lineType >= GLN_SOLID && pattern.lineType <= GLN_DASHDOT;
        if ((!standard && gks::hp::nativeLinePattern(pattern.lineType) == 1)
            || pattern.mask < 0 || pattern.mask > 255
            || pattern.repeat < 1 || pattern.repeat > lineRepeatLimit())
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const std::pair<Gint, Gint> definition{pattern.mask, pattern.repeat};
        const auto existing = lineDefinitions.find(pattern.lineType);
        changed = existing == lineDefinitions.end() || existing->second != definition;
        lineDefinitions.insert_or_assign(pattern.lineType, definition);
        return GERROR_NONE;
    }

    bool tryNativePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, const Glimit *clip, std::string &output) override
    {
        return drawDefinedLine(points, transform, lineType, color, 1, clip, output);
    }

    bool supportsContinuousInput() const override { return true; }
    bool pollsNativeEvents() const override { return true; }

    void open(std::string &output) override
    {
        output.append(gks::hp::showGraphics);
        if (tablet)
        {
            enableTablet(output);
        }
    }

    bool openPreserving(std::string &output) override
    {
        Hp262xProtocol::open(output);
        return true;
    }
    void close(std::string &output) override
    {
        prepareDrawing(output);
        output.append(gks::hp::hideGraphics);
    }
    void resynchronize(std::string &output) override { open(output); }

    void outputCompleted(bool written) override
    {
        programmedMask.outputCompleted(written);
        labelSize.outputCompleted(written);
        labelDirection.outputCompleted(written);
        labelSlant.outputCompleted(written);
        labelOrigin.outputCompleted(written);
        pointBatch.reset();
        if (!written)
        {
            locatorEcho.clear();
            interruptCursorRead();
        }
    }

protected:
    virtual void editRaster(const PixelRectangle &pixels, Ghp262xrastermode operation,
        std::string &output) = 0;

    static void editShadow(gks::TerminalRasterShadow &raster, const PixelRectangle &pixels,
        int backgroundCode, int mask, Ghp262xrastermode operation)
    {
        if (operation == GHP262X_ERASE)
        {
            raster.fill(pixels.left, pixels.bottom, pixels.right + 1, pixels.top + 1,
                backgroundCode);
        }
        else
        {
            raster.transform(pixels.left, pixels.bottom, pixels.right + 1, pixels.top + 1,
                [mask](Gint color) { return color < 0 ? color : (color ^ mask); });
        }
    }

    virtual void prepareDrawing(std::string &output) const
    {
        replaceLocatorEcho({}, output);
        interruptCursorRead();
    }

    virtual void appendReversibleEcho([[maybe_unused]] const std::string &geometry,
        [[maybe_unused]] std::string &output) const {}

    void appendGraphicsLabel(const gks::hp::NativeLabel &label, std::string_view text,
        std::string &output) const
    {
        // The tablet moves the graphics text cursor while it tracks the pen.
        if (tablet)
        {
            output.append("\x1b*j0A");
        }
        gks::hp::appendLabel(label.origin, label.bytes(text), output);
        if (tablet)
        {
            enableTablet(output);
        }
    }

    const gks::hp::GraphicsCharset charset;
    Gint hostEchoType = 1;

private:
    const bool tablet;
    bool tabletStroke = false;
    gks::hp::AlphaMessageLine alphaMessage;

    void enableTablet(std::string &output) const
    {
        // Going online sets synchronous, low-resolution ASCII point mode.
        output.append("\x1b*j1A");
        if (tabletStroke)
        {
            output.append("\x1b*j1D");
        }
    }

    void replaceLocatorEcho(std::string geometry, std::string &output) const
    {
        if (locatorEcho != geometry)
        {
            interruptCursorRead();
            appendReversibleEcho(locatorEcho + geometry, output);
            locatorEcho = std::move(geometry);
        }
    }

    bool hostLocatorEcho = false;
    mutable std::string locatorEcho;

protected:
    bool supportsExtendedSelect() const override { return tablet; }

    virtual void selectDrawing(Gint color, Gint pattern, std::string &output) const = 0;

    void appendLabelSettings(const gks::hp::NativeLabel &label, std::string &parameters) const
    {
        if (labelSize.select(label.size))
        {
            parameters.append(std::to_string(label.size)).push_back('m');
        }
        if (labelDirection.select(label.orientation))
        {
            parameters.append(std::to_string(label.orientation)).push_back('n');
        }
        if (labelSlant.select(label.slanted))
        {
            parameters.push_back(label.slanted ? 'o' : 'p');
        }
        if (labelOrigin.select(label.justification))
        {
            parameters.append(std::to_string(label.justification)).push_back('q');
        }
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
        gks::hp::renderDefinedLine(points, transform,
            std::min(width, static_cast<Gfloat>(gks::hp2623aMaxLineWidth)),
            clip, dimensions, definition.first, definition.second,
            [&](const std::vector<Gpoint> &device)
            {
                prepareDrawing(output);
                const std::optional<PatternRows> rows = activeAreaRows();
                const bool useArea = rows && definition.second == 1
                    && gks::hp::areaLineMatches(*rows, device, definition.first);
                if (!useArea && programmedMask.select(definition))
                {
                    output.append("\x1b*m").append(std::to_string(definition.first)).push_back(' ');
                    output.append(std::to_string(definition.second)).push_back('C');
                }
                drawDefinedVector(device, color, useArea ? 3 : 2, output);
            },
            [&](const std::vector<Gpoint> &run) { drawDefinedVector(run, color, 1, output); },
            [&](const gks::CellPixelRect &cell) { drawDashCell(cell, color, output); });
        return true;
    }

    virtual std::optional<PatternRows> activeAreaRows() const = 0;
    void drawHatchSpans(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const PatternRows &rows, std::string &output)
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const Gfloat minX = clip ? std::max(transform.w.xmin, clip->xmin) : transform.w.xmin;
        const Gfloat maxX = clip ? std::min(transform.w.xmax, clip->xmax) : transform.w.xmax;
        gks::forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span)
        {
            const Gfloat left = std::max(minX, span.front().x);
            const Gfloat right = std::min(maxX, span.back().x);
            if (left > right)
            {
                return;
            }
            const Gpoint a = gks::mapWorkstationPoint({left, span.front().y}, transform, scale);
            const Gpoint b = gks::mapWorkstationPoint({right, span.back().y}, transform, scale);
            const Gint y = std::lround(a.y);
            if (y < 0 || y >= dimensions.y)
            {
                return;
            }
            const Gint first = std::max(0, static_cast<Gint>(std::ceil(a.x)));
            const Gint last = std::min(dimensions.x - 1, static_cast<Gint>(std::floor(b.x)));
            const Gint top = dimensions.y - 1 - y;
            forEachHatchRun(rows, first, last, y, [&](Gint start, Gint end)
            {
                drawDashCell({start, top, end, top + 1}, area.colorIndex, output);
            });
        });
    }

    static void recordHatch(gks::TerminalRasterShadow &raster, const PixelRectangle &pixels,
        Gint color, const PatternRows &rows)
    {
        for (Gint y = pixels.bottom; y <= pixels.top; ++y)
        {
            forEachHatchRun(rows, pixels.left, pixels.right, y, [&](Gint start, Gint end)
            {
                raster.fill(start, y, end, y + 1, color);
            });
        }
    }

    virtual Gint lineRepeatLimit() const = 0;
    virtual void drawDefinedVector(const std::vector<Gpoint> &points, Gint color, Gint pattern,
        std::string &output) = 0;
    virtual void drawDashCell(const gks::CellPixelRect &cell, Gint color, std::string &output) = 0;

    std::map<Gint, std::pair<Gint, Gint>> lineDefinitions;
    gks::TerminalAttribute<std::pair<Gint, Gint>> programmedMask;

    void appendDot(const Gpoint &point, Gint colorIndex, std::string &output)
    {
        prepareDrawing(output);
        if (pointBatch && pointBatch->end == output.size() && pointBatch->color == colorIndex)
        {
            if (pointBatch->multiple)
            {
                output.back() = ' ';
            }
            else
            {
                output.resize(pointBatch->start);
                selectDrawing(colorIndex, 11, output);
                output.append("\x1b*pfb");
                gks::hp::appendPosition(pointBatch->first, output);
                output.push_back(' ');
                pointBatch->multiple = true;
            }
            gks::hp::appendPosition(point, output);
            output.push_back('Z');
            pointBatch->end = output.size();
            return;
        }

        selectDrawing(colorIndex, 1, output);
        const std::size_t start = output.size();
        output.append("\x1b*pfa");
        gks::hp::appendPosition(point, output);
        output.push_back('D');
        pointBatch = PointBatch{point, colorIndex, start, output.size(), false};
    }

    struct PointBatch
    {
        Gpoint first;
        Gint color;
        std::size_t start;
        std::size_t end;
        bool multiple;
    };
    std::optional<PointBatch> pointBatch;

private:
    mutable gks::TerminalAttribute<int> labelSize;
    mutable gks::TerminalAttribute<int> labelDirection;
    mutable gks::TerminalAttribute<bool> labelSlant;
    mutable gks::TerminalAttribute<Gint> labelOrigin;
};

class Hp2627aProtocol : public Hp262xProtocol
{
public:
    using Hp262xProtocol::Hp262xProtocol;

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (canUseRubberBand(prompt))
        {
            selectDrawing(pens[1], 1, output);
            gks::hp::appendVector({*prompt.initialPosition}, output);
            // The first coordinate lowers the pen. Keep the line temporary.
            output.append("\x1b*pA\x1b*dM");
            rubberBand.select(true);
            usedRubberBand = true;
        }
        Hp262xProtocol::beginInput(prompt, output);
    }

    void endInput(std::string &output) override
    {
        stopRubberBand(output);
        Hp262xProtocol::endInput(output);
    }

    void close(std::string &output) override
    {
        stopRubberBand(output);
        Hp262xProtocol::close(output);
    }

    void resynchronize(std::string &output) override
    {
        if (usedRubberBand && rubberBand.select(false))
        {
            output.append("\x1b*dN\x1b*dL");
        }
        Hp262xProtocol::resynchronize(output);
    }

    void setColor(Gint index, const Gcobundl &color, [[maybe_unused]] std::string &output) override
    {
        pens[index] = gks::hp2627a::realizePen(color);
    }

    void clear(std::string &output) override
    {
        prepareDrawing(output);
        pointBatch.reset();
        const Gint pen = pens[0];
        raster.clear(pen);
        if (background.select(pen))
        {
            output.append("\x1b*e").append(std::to_string(pen)).push_back('B');
        }
        else if (pen == 0)
        {
            output.append(gks::hp::clearGraphics);
        }
        else
        {
            output.append("\x1b*d").append(std::to_string(pen)).push_back('A');
        }
    }

    void outputCompleted(bool written) override
    {
        Hp262xProtocol::outputCompleted(written);
        rubberBand.outputCompleted(written);
        raster.outputCompleted(written);
        background.outputCompleted(written);
        mode.outputCompleted(written);
        primary.outputCompleted(written);
        linePattern.outputCompleted(written);
        textPen.outputCompleted(written);
        areaSelector.outputCompleted(written);
        boundaryDisabled.outputCompleted(written);
        secondary.outputCompleted(written);
        areaPatterns.outputCompleted(written);
        ditherDensities.outputCompleted(written);
        ditherSource.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint color,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        const Gint pen = pens[color];
        if (lineType == GLN_SOLID && points.size() == 2
            && (points[0].x == points[1].x || points[0].y == points[1].y))
        {
            raster.fill(std::lround(std::min(points[0].x, points[1].x)),
                std::lround(std::min(points[0].y, points[1].y)),
                std::lround(std::max(points[0].x, points[1].x)) + 1,
                std::lround(std::max(points[0].y, points[1].y)) + 1, pen);
        }
        else
        {
            forgetPath(raster, points);
        }
        appendPenVector(points, pen, gks::hp::nativeLinePattern(lineType), output);
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        if (drawDefinedLine(points, transform, lineType, color, width, clip, output))
        {
            return true;
        }
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip, dimensions,
            gks::hp2623aMaxLineWidth,
            [&](const gks::CellPixelRect &span) {
                appendSolidRectangle(cellRectangle(span, dimensions.y), pens[color], output);
            });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Gint pen = pens[color];
        const Gint x = std::lround(point.x);
        const Gint y = std::lround(point.y);
        raster.fill(x, y, x + 1, y + 1, pen);
        appendDot(point, pen, output);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<gks::hp::NativeLabel> label = gks::hp::realizeLabel(
            text, transform, extent, gks::hp::LabelModel::Hp262x, charset);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            prepareDrawing(*output);
            const Gfloat scale = gks::workstationScale(transform);
            const std::array<Gpoint, 4> corners{
                gks::mapWorkstationPoint(extent.corner_1, transform, scale),
                gks::mapWorkstationPoint(extent.corner_2, transform, scale),
                gks::mapWorkstationPoint(extent.corner_3, transform, scale),
                gks::mapWorkstationPoint(extent.corner_4, transform, scale)
            };
            forgetPath(raster, corners);
            if (textPen.select(pens[text.colorIndex]))
            {
                output->append("\x1b*n").append(std::to_string(pens[text.colorIndex])).push_back('X');
            }
            std::string parameters;
            selectAttribute(mode, 2, 'a', parameters);
            selectAttribute(linePattern, 1, 'b', parameters);
            appendLabelSettings(*label, parameters);
            gks::hp::appendModeCommand(parameters, *output);
            appendGraphicsLabel(*label, text.string, *output);
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (scale > 0 && std::isfinite(scale) && area.interior == GHATCH)
        {
            if (area.styleIndex >= 1 && area.styleIndex <= 8)
            {
                return fillPresetHatch(area, transform, scale, output);
            }
        }
        if (!(scale > 0) || !std::isfinite(scale) || (!area.indexedPattern && area.interior != GSOLID))
        {
            return false;
        }
        const bool rectangle = gks::isAxisAlignedRectangle(area.points);
        const PixelRectangle pixels = rectangle ? clipRectangle(area, transform, scale)
            : PixelRectangle{};
        const std::size_t edges = rectangle ? 0 : polygonEdges(area, transform, scale);
        if (!rectangle && edges == 0)
        {
            return false;
        }
        if (rectangle && (pixels.left > pixels.right || pixels.bottom > pixels.top))
        {
            return true;
        }
        prepareDrawing(output);
        if (area.indexedPattern)
        {
            if (rectangle && (pixels.left == pixels.right || pixels.bottom == pixels.top))
            {
                return false;
            }
            std::string parameters;
            if (!selectPatternFill(area, transform, scale, parameters, output)
                && !selectDitherFill(area, transform, scale, parameters))
            {
                return false;
            }
            if (rectangle)
            {
                recordPatternRectangle(pixels, *sampleTile<8>(area, transform, scale));
                appendNativeRectangle(pixels, parameters, output);
            }
            else
            {
                appendNativePolygon(area, transform, scale, edges, parameters, output);
            }
            return true;
        }
        const Gint pen = pens[area.colorIndex];
        if (rectangle)
        {
            appendSolidRectangle(pixels, pen, output);
        }
        else
        {
            std::string parameters;
            selectSolidFill(pen, parameters);
            appendNativePolygon(area, transform, scale, edges, parameters, output);
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        std::optional<PixelRectangle> run;
        Gint runPen = 0;
        gks::forEachRasterCell(array, transform, dimensions, [&](const gks::CellPixelRect &cell,
                Gint color) {
            const PixelRectangle pixels = cellRectangle(cell, dimensions.y);
            const Gint pen = pens[color];
            if (run && runPen == pen && run->right + 1 == pixels.left
                && run->bottom == pixels.bottom && run->top == pixels.top)
            {
                run->right = pixels.right;
                return;
            }
            if (run)
            {
                appendSolidRectangle(*run, runPen, output);
            }
            run = pixels;
            runPen = pen;
        });
        if (run)
        {
            appendSolidRectangle(*run, runPen, output);
        }
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint size, Gint *colors, std::size_t stride) const override
    {
        if (size.x <= 0 || size.y <= 0 || size.x > dimensions.x || size.y > dimensions.y)
        {
            return false;
        }
        std::vector<Gint> codes(static_cast<std::size_t>(size.x) * size.y);
        if (!raster.read(upperLeft, size, codes.data(), static_cast<std::size_t>(size.x)))
        {
            return false;
        }
        std::array<Gint, gks::hp2627a::colors.size()> logical;
        logical.fill(-1);
        for (Gint index = static_cast<Gint>(pens.size()) - 1; index >= 0; --index)
        {
            logical[pens[index]] = index;
        }
        if (std::any_of(codes.begin(), codes.end(), [&](Gint pen) { return logical[pen] < 0; }))
        {
            return false;
        }
        for (Gint y = 0; y < size.y; ++y)
        {
            for (Gint x = 0; x < size.x; ++x)
            {
                colors[y * stride + x] = logical[codes[y * static_cast<std::size_t>(size.x) + x]];
            }
        }
        return true;
    }

private:
    void editRaster(const PixelRectangle &pixels, Ghp262xrastermode operation,
        std::string &output) override
    {
        prepareDrawing(output);
        std::string parameters;
        selectAttribute(mode, operation == GHP262X_ERASE ? 1 : 3, 'a', parameters);
        selectAttribute(areaSelector, 1, 'g', parameters);
        appendNativeRectangle(pixels, parameters, output);
        editShadow(raster, pixels, background.current().value_or(0), 7, operation);
    }

    bool fillPresetHatch(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &output)
    {
        const Gint selector = area.styleIndex + 2;
        const std::optional<PatternRows> rows = gks::hp::areaPresetRows(selector);
        if (!rows)
        {
            return false;
        }
        const bool rectangle = gks::isAxisAlignedRectangle(area.points);
        const std::size_t edges = rectangle ? 0 : polygonEdges(area, transform, scale);
        if (!rectangle && edges == 0)
        {
            drawHatchSpans(area, transform, scale, *rows, output);
            return true;
        }
        const PixelRectangle pixels = rectangle ? clipRectangle(area, transform, scale) : PixelRectangle{};
        if (rectangle && (pixels.left > pixels.right || pixels.bottom > pixels.top))
        {
            return true;
        }
        prepareDrawing(output);
        const Gint pen = pens[area.colorIndex];
        std::string parameters;
        selectAttribute(mode, 2, 'a', parameters);
        selectAttribute(primary, pen, 'x', parameters);
        selectAttribute(areaSelector, selector, 'g', parameters);
        if (rectangle)
        {
            appendNativeRectangle(pixels, parameters, output);
            recordHatch(raster, pixels, pen, *rows);
        }
        else
        {
            appendNativePolygon(area, transform, scale, edges, parameters, output);
        }
        return true;
    }

    void recordPatternRectangle(const PixelRectangle &pixels, const std::array<Gint, 64> &tile)
    {
        for (Gint y = pixels.bottom; y <= pixels.top; ++y)
        {
            for (Gint x = pixels.left; x <= pixels.right; ++x)
            {
                raster.fill(x, y, x + 1, y + 1, pens[tile[(y % 8) * 8 + x % 8]]);
            }
        }
    }

    bool selectPatternFill(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        std::string &parameters, std::string &output)
    {
        std::optional<std::array<Gint, 64>> tile = sampleTile<8>(area, transform, scale);
        if (!tile)
        {
            return false;
        }
        for (Gint &color : *tile)
        {
            color = pens[color];
        }
        const auto [first, last] = std::minmax_element(tile->begin(), tile->end());
        if (*first == *last)
        {
            const Gint pen = *first;
            if (pen == 0 || pen == 7)
            {
                // The manual lists white and black as fixed dither entries.
                // Other preset names do not identify the required plane densities.
                selectAttribute(mode, 2, 'a', parameters);
                selectAttribute(ditherSource, pen == 7 ? 11 : 12, 'w', parameters);
                selectAttribute(areaSelector, 0, 'g', parameters);
            }
            else
            {
                selectSolidFill(pen, parameters);
            }
            return true;
        }
        if (std::any_of(tile->begin(), tile->end(),
                [&](Gint pen) { return pen != *first && pen != *last; }))
        {
            return false;
        }
        const PatternRows rows = patternRows(*tile, [&](Gint pen) { return pen == *last; });
        const Gint preset = area.styleIndex + 1;
        const Gint selector = gks::hp::areaPresetRows(preset) == rows ? preset : 2;
        if (selector == 2 && areaPatterns.select(rows))
        {
            gks::hp::appendAreaPattern(rows, output);
        }
        selectAttribute(mode, 4, 'a', parameters);
        selectAttribute(primary, *last, 'x', parameters);
        selectAttribute(secondary, *first, 'y', parameters);
        selectAttribute(areaSelector, selector, 'g', parameters);
        return true;
    }

    bool selectDitherFill(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::string &parameters)
    {
        std::optional<std::array<Gint, 16>> tile = sampleTile<4>(area, transform, scale);
        if (!tile)
        {
            return false;
        }
        for (Gint &color : *tile)
        {
            color = pens[color];
        }
        const std::optional<gks::hp::DitherDensities> levels = gks::hp::realizeDither(*tile);
        if (!levels)
        {
            return false;
        }
        selectAttribute(mode, 2, 'a', parameters);
        if (ditherDensities.select(*levels))
        {
            // Round up to hundredths so truncation and nearest-level rounding agree.
            static constexpr std::string_view density[]{
                "0", ".07", ".13", ".19", ".25", ".32", ".38", ".44", ".50",
                ".57", ".63", ".69", ".75", ".82", ".88", ".94", "1"
            };
            parameters.append(density[(*levels)[0]]).push_back(',');
            parameters.append(density[(*levels)[1]]).push_back(',');
            parameters.append(density[(*levels)[2]]).push_back('v');
        }
        selectAttribute(ditherSource, 1, 'w', parameters);
        selectAttribute(areaSelector, 0, 'g', parameters);
        return true;
    }

    std::size_t polygonEdges(const gks::FillArea &area, const Gtran &transform, Gfloat scale) const
    {
        std::size_t edges = area.points.size();
        if (edges > 1 && area.points.front().x == area.points.back().x
            && area.points.front().y == area.points.back().y)
        {
            --edges;
        }
        if (edges < 3 || edges > 148)
        {
            return 0;
        }
        const auto contains = [](const Glimit &bounds, const Gpoint &point) {
            return point.x >= bounds.xmin && point.x <= bounds.xmax
                && point.y >= bounds.ymin && point.y <= bounds.ymax;
        };
        const Glimit rasterBounds{0, dimensions.x - 1.0f, 0, dimensions.y - 1.0f};
        const bool inside = std::all_of(area.points.begin(), area.points.end(),
            [&](const Gpoint &point) {
                return contains(transform.w, point) && (!area.clip || contains(*area.clip, point))
                    && contains(rasterBounds, gks::mapWorkstationPoint(point, transform, scale));
            });
        return inside ? edges : 0;
    }

    void appendNativePolygon(const gks::FillArea &area, const Gtran &transform,
        Gfloat scale, std::size_t edges, std::string &parameters, std::string &output)
    {
        interruptCursorRead();
        pointBatch.reset();
        if (boundaryDisabled.select(true))
        {
            parameters.push_back('h');
        }
        gks::hp::appendModeCommand(parameters, output);
        output.append("\x1b*pfas");
        std::vector<Gpoint> vertices;
        vertices.reserve(edges);
        for (std::size_t i = 0; i < edges; ++i)
        {
            vertices.push_back(gks::mapWorkstationPoint(area.points[i], transform, scale));
        }
        if (const std::optional<std::size_t> inner = gks::hp::rectangularHole(area.points, transform, scale))
        {
            gks::hp::appendPolygonContour(vertices, 0, *inner - 1, output);
            output.push_back('a');
            gks::hp::appendPolygonContour(vertices, *inner, 4, output);
        }
        else
        {
            gks::hp::appendPolygonContour(vertices, 0, edges, output);
        }
        output.push_back('T');
        forgetPath(raster, vertices);
    }

    void appendSolidRectangle(const PixelRectangle &pixels, Gint pen, std::string &output)
    {
        if (pixels.left > pixels.right || pixels.bottom > pixels.top)
        {
            return;
        }
        prepareDrawing(output);
        raster.fill(pixels.left, pixels.bottom, pixels.right + 1, pixels.top + 1, pen);
        if (pixels.left == pixels.right && pixels.bottom == pixels.top)
        {
            appendDot(lowerLeft(pixels), pen, output);
            return;
        }
        if (pixels.left == pixels.right || pixels.bottom == pixels.top)
        {
            appendPenVector({lowerLeft(pixels), upperRight(pixels)}, pen, 1, output);
            return;
        }
        std::string parameters;
        selectSolidFill(pen, parameters);
        appendNativeRectangle(pixels, parameters, output);
    }

    void selectSolidFill(Gint pen, std::string &parameters)
    {
        selectAttribute(mode, 2, 'a', parameters);
        selectAttribute(primary, pen, 'x', parameters);
        selectAttribute(areaSelector, 1, 'g', parameters);
    }

    void appendNativeRectangle(const PixelRectangle &pixels, const std::string &parameters,
        std::string &output)
    {
        interruptCursorRead();
        pointBatch.reset();
        output.append("\x1b*m").append(parameters);
        gks::hp::appendRectangle(lowerLeft(pixels), upperRight(pixels), output);
    }

    void selectDrawing(Gint pen, Gint pattern, std::string &output) const override
    {
        std::string parameters;
        selectAttribute(mode, 2, 'a', parameters);
        selectAttribute(primary, pen, 'x', parameters);
        selectAttribute(linePattern, pattern, 'b', parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    void appendPenVector(const std::vector<Gpoint> &points, Gint pen, Gint pattern, std::string &output)
    {
        prepareDrawing(output);
        pointBatch.reset();
        selectDrawing(pen, pattern, output);
        gks::hp::appendCompactVector(points, output);
    }

    bool tracksCursorWithoutTrigger(const gks::InputPrompt &prompt) const override
    {
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.echo == GECHO
            && (prompt.promptEchoType == 5
                || (prompt.promptEchoType == 4 && !canUseRubberBand(prompt)));
    }

    void prepareDrawing(std::string &output) const override
    {
        stopRubberBand(output);
        Hp262xProtocol::prepareDrawing(output);
    }

    void appendReversibleEcho(const std::string &geometry, std::string &output) const override
    {
        const Gint previousMode = mode.current().value_or(2);
        const Gint previousPattern = linePattern.current().value_or(1);
        std::string parameters;
        // COMP1 complements all three color planes independently of the pens.
        selectAttribute(mode, 3, 'a', parameters);
        selectAttribute(linePattern, hostEchoType == 5 ? 11 : 1, 'b', parameters);
        gks::hp::appendModeCommand(parameters, output);
        output.append(geometry).append("\x1b*pA");
        parameters.clear();
        selectAttribute(mode, previousMode, 'a', parameters);
        selectAttribute(linePattern, previousPattern, 'b', parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    std::optional<PatternRows> activeAreaRows() const override
    {
        const Gint selector = areaSelector.current().value_or(0);
        return selector == 2 ? areaPatterns.current() : gks::hp::areaPresetRows(selector);
    }

    Gint lineRepeatLimit() const override { return 255; }

    void drawDefinedVector(const std::vector<Gpoint> &points, Gint color, Gint pattern,
        std::string &output) override
    {
        forgetPath(raster, points);
        appendPenVector(points, pens[color], pattern, output);
    }

    void drawDashCell(const gks::CellPixelRect &cell, Gint color, std::string &output) override
    {
        appendSolidRectangle(cellRectangle(cell, dimensions.y), pens[color], output);
    }

    bool canUseRubberBand(const gks::InputPrompt &prompt) const
    {
        const Glimit &area = prompt.area;
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.promptEchoType == 4
            && prompt.echo == GECHO && prompt.initialPosition
            && area.xmin <= 0 && area.xmax >= dimensions.x - 1
            && area.ymin <= 0 && area.ymax >= dimensions.y - 1
            && prompt.initialPosition->x >= 0 && prompt.initialPosition->x <= dimensions.x - 1
            && prompt.initialPosition->y >= 0 && prompt.initialPosition->y <= dimensions.y - 1;
    }

    void stopRubberBand(std::string &output) const
    {
        if (rubberBand.current() == true)
        {
            rubberBand.select(false);
            output.append("\x1b*dN");
        }
    }

    bool usedRubberBand = false;
    mutable gks::TerminalAttribute<bool> rubberBand;
    mutable gks::TerminalRasterShadow raster{gks::hp2623aWidth, gks::hp2623aHeight};
    mutable gks::TerminalAttribute<Gint> mode;
    mutable gks::TerminalAttribute<Gint> primary;
    mutable gks::TerminalAttribute<Gint> linePattern;
    mutable gks::TerminalAttribute<Gint> textPen;
    gks::TerminalAttribute<Gint> areaSelector;
    gks::TerminalAttribute<bool> boundaryDisabled;
    gks::TerminalAttribute<Gint> secondary;
    gks::TerminalAttribute<PatternRows> areaPatterns;
    gks::TerminalAttribute<gks::hp::DitherDensities> ditherDensities;
    gks::TerminalAttribute<Gint> ditherSource;
    std::array<Gint, gks::hp2627a::colors.size()> pens{0, 1, 2, 3, 4, 5, 6, 7};
    gks::TerminalAttribute<Gint> background;
};

class Hp2623aProtocol : public Hp262xProtocol
{
public:
    using Hp262xProtocol::Hp262xProtocol;
    bool hasIntegralPrinterOption() const override { return true; }

    void clear(std::string &output) override
    {
        prepareDrawing(output);
        raster.clear();
        output.append(gks::hp::clearGraphics);
    }
    void outputCompleted(bool written) override
    {
        Hp262xProtocol::outputCompleted(written);
        raster.outputCompleted(written);
        drawingMode.outputCompleted(written);
        linePattern.outputCompleted(written);
        areaPattern.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType, Gint colorIndex,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        pointBatch.reset();
        prepareDrawing(output);
        forgetPath(raster, devicePoints);
        selectDrawing(colorIndex, gks::hp::nativeLinePattern(lineType), output);
        gks::hp::appendCompactVector(devicePoints, output);
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        if (drawDefinedLine(points, transform, lineType, color, width, clip, output))
        {
            return true;
        }
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip, dimensions,
            gks::hp2623aMaxLineWidth,
            [&](const gks::CellPixelRect &span) { appendCell(span, color, output); });
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Gint x = std::lround(deviceCenter.x);
        const Gint y = std::lround(deviceCenter.y);
        raster.fill(x, y, x + 1, y + 1, colorIndex != 0);
        appendDot(deviceCenter, colorIndex, output);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<gks::hp::NativeLabel> label = gks::hp::realizeLabel(
            text, transform, extent, gks::hp::LabelModel::Hp262x, charset);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            prepareDrawing(*output);
            raster.invalidate();
            std::string parameters;
            selectMode(text.colorIndex == 0 ? '1' : '2', parameters);
            selectPattern(1, parameters);
            appendLabelSettings(*label, parameters);
            gks::hp::appendModeCommand(parameters, *output);
            appendGraphicsLabel(*label, text.string, *output);
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const bool rectangle = gks::isAxisAlignedRectangle(area.points);
        const bool hatch = area.interior == GHATCH && area.styleIndex >= 1
            && area.styleIndex <= static_cast<Gint>(monoPresets.size());
        if (!rectangle)
        {
            if (hatch)
            {
                drawHatchSpans(area, transform, scale, monoPresets[area.styleIndex - 1], output);
            }
            return hatch;
        }
        const PixelRectangle pixels = clipRectangle(area, transform, scale);
        if (hatch)
        {
            if (pixels.left <= pixels.right && pixels.bottom <= pixels.top)
            {
                const PatternRows &rows = monoPresets[area.styleIndex - 1];
                prepareDrawing(output);
                if (areaPattern.select(rows))
                {
                    gks::hp::appendAreaPattern(rows, output);
                }
                appendFill(pixels, area.colorIndex == 0 ? '1' : '2', 3, output);
                recordHatch(raster, pixels, area.colorIndex != 0, rows);
            }
            return true;
        }
        if (pixels.left > pixels.right || pixels.bottom > pixels.top)
        {
            return true;
        }
        if (area.indexedPattern)
        {
            const std::optional<std::array<Gint, 64>> tile = sampleTile<8>(area, transform, scale);
            if (!tile)
            {
                return false;
            }
            const PatternRows rows = patternRows(*tile, [](Gint color) { return color != 0; });
            prepareDrawing(output);
            if (areaPattern.select(rows))
            {
                gks::hp::appendAreaPattern(rows, output);
            }
            appendFill(pixels, '4', 3, output);
            for (int y = pixels.bottom; y <= pixels.top; ++y)
            {
                for (int x = pixels.left; x <= pixels.right; ++x)
                {
                    const Gint color = (rows[y % 8] >> (7 - x % 8)) & 1u;
                    raster.fill(x, y, x + 1, y + 1, color);
                }
            }
            return true;
        }
        if (area.interior != GSOLID)
        {
            return false;
        }
        appendFill(pixels, area.colorIndex == 0 ? '1' : '2', 1, output);
        recordRectangle(pixels, area.colorIndex);
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::forEachRasterCell(array, transform, {gks::hp2623aWidth, gks::hp2623aHeight},
            [&](const gks::CellPixelRect &cell, Gint color) { appendCell(cell, color, output); });
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint size, Gint *colors, std::size_t stride) const override
    {
        return raster.read(upperLeft, size, colors, stride);
    }

private:
    void editRaster(const PixelRectangle &pixels, Ghp262xrastermode operation,
        std::string &output) override
    {
        appendFill(pixels, operation == GHP262X_ERASE ? '1' : '3', 1, output);
        editShadow(raster, pixels, 0, 1, operation);
    }

    void recordRectangle(const PixelRectangle &pixels, Gint color)
    {
        raster.fill(pixels.left, pixels.bottom, pixels.right + 1, pixels.top + 1, color != 0);
    }

    void appendCell(const gks::CellPixelRect &cell, Gint color, std::string &output)
    {
        const PixelRectangle pixels = cellRectangle(cell, dimensions.y);
        recordRectangle(pixels, color);
        prepareDrawing(output);
        const Gpoint lower = lowerLeft(pixels);
        if (cell.width() == 1 && cell.height() == 1)
        {
            appendDot(lower, color, output);
        }
        else if (cell.width() == 1 || cell.height() == 1)
        {
            pointBatch.reset();
            selectDrawing(color, 1, output);
            gks::hp::appendCompactVector({lower, upperRight(pixels)}, output);
        }
        else
        {
            appendFill(pixels, color == 0 ? '1' : '2', 1, output);
        }
    }

    void appendFill(const PixelRectangle &pixels, char mode, int pattern, std::string &output)
    {
        prepareDrawing(output);
        pointBatch.reset();
        std::string parameters;
        selectMode(mode, parameters);
        selectPattern(pattern, parameters);
        output.append("\x1b*m").append(parameters);
        gks::hp::appendRectangle(lowerLeft(pixels), upperRight(pixels), output);
    }

    void selectDrawing(Gint colorIndex, Gint pattern, std::string &output) const override
    {
        std::string parameters;
        selectMode(colorIndex == 0 ? '1' : '2', parameters);
        selectPattern(pattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    bool tracksCursorWithoutTrigger(const gks::InputPrompt &prompt) const override
    {
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.echo == GECHO
            && (prompt.promptEchoType == 4 || prompt.promptEchoType == 5);
    }

    void appendReversibleEcho(const std::string &geometry, std::string &output) const override
    {
        const char previousMode = drawingMode.current().value_or('2');
        const Gint previousPattern = linePattern.current().value_or(1);
        std::string parameters;
        selectMode('3', parameters);
        selectPattern(hostEchoType == 5 ? 11 : 1, parameters);
        gks::hp::appendModeCommand(parameters, output);
        output.append(geometry).append("\x1b*pA");
        parameters.clear();
        selectMode(previousMode, parameters);
        selectPattern(previousPattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    std::optional<PatternRows> activeAreaRows() const override
    {
        return areaPattern.current();
    }

    Gint lineRepeatLimit() const override { return 16; }

    void drawDefinedVector(const std::vector<Gpoint> &points, Gint color, Gint pattern,
        std::string &output) override
    {
        prepareDrawing(output);
        pointBatch.reset();
        forgetPath(raster, points);
        selectDrawing(color, pattern, output);
        gks::hp::appendCompactVector(points, output);
    }

    void drawDashCell(const gks::CellPixelRect &cell, Gint color, std::string &output) override
    {
        appendCell(cell, color, output);
    }

    void selectMode(char mode, std::string &parameters) const
    {
        if (drawingMode.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectPattern(int pattern, std::string &parameters) const
    {
        if (linePattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('b');
        }
    }

    mutable gks::TerminalRasterShadow raster{gks::hp2623aWidth, gks::hp2623aHeight};
    mutable gks::TerminalAttribute<char> drawingMode;
    mutable gks::TerminalAttribute<int> linePattern;
    gks::TerminalAttribute<PatternRows> areaPattern;
};
}

bool gks::hp2623a::checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format)
{
    if (!sink.supportsRead())
    {
        return false;
    }
    const std::optional<std::string> reply =
        hp2393a::readStatus(sink, static_cast<int>(report), format, true);
    switch (report)
    {
    case Report::Identity: return reply == "2623A";
    case Report::Display: return reply == "+00000,+00000,+00511,+00389,00002.,00002.";
    case Report::Shading: return reply == "1,8,8";
    }
    return false;
}

std::shared_ptr<const gks::IndexedPattern> gks::hp2623aPresetPattern(Gint index)
{
    static const std::array<std::shared_ptr<const IndexedPattern>, monoPresets.size()> patterns = []
    {
        std::array<std::shared_ptr<const IndexedPattern>, monoPresets.size()> result{};
        for (std::size_t i = 0; i < monoPresets.size(); ++i)
        {
            std::vector<Gint> colors(64);
            for (Gint row = 0; row < 8; ++row)
            {
                for (Gint x = 0; x < 8; ++x)
                {
                    colors[row * 8 + x] = patternBit(monoPresets[i], x, (8 - row) % 8);
                }
            }
            result[i] = std::make_shared<IndexedPattern>(IndexedPattern{{8, 8}, std::move(colors)});
        }
        return result;
    }();
    return index >= 1 && index <= static_cast<Gint>(patterns.size()) ? patterns[index - 1] : nullptr;
}

void gks::hp2623aPredefinedPattern(Gint index, Gint capacity, Gptbundl &value)
{
    const std::shared_ptr<const IndexedPattern> pattern = hp2623aPresetPattern(index);
    if (pattern)
    {
        value.dimensions = pattern->dimensions;
        if (value.colors && capacity > 0)
        {
            std::copy_n(pattern->colors.begin(),
                std::min<std::size_t>(capacity, pattern->colors.size()), value.colors);
        }
    }
}

GError gks::editHp262xRaster(Workstation &display, const Ghp262xrasterop &request,
    bool &changed)
{
    Hp262xProtocol *target = dynamic_cast<Hp262xProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->editRaster(request, changed, output); });
}

GError gks::setHp262xLinePattern(Workstation &display, const Ghp262xlinepattern &pattern,
    bool &changed)
{
    Hp262xProtocol *target = dynamic_cast<Hp262xProtocol *>(characterTerminalProtocol(display));
    return target ? target->setLinePattern(pattern, changed) : GERROR_ESCAPE_NOT_SUPPORTED;
}

template<typename Protocol>
static std::unique_ptr<gks::Workstation> openHp262xWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, gks::hp2393a::StatusFormat format,
    gks::TerminalOpenMode mode, gks::hp::GraphicsCharset charset, bool useTablet)
{
    const bool tablet = useTablet && sink && sink->supportsRead()
        && gks::hp2393a::readStatus(*sink, 32, format, true) == "1";
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<Protocol>(format, charset, tablet),
        Gipoint{gks::hp2623aWidth, gks::hp2623aHeight}, mode);
}

template<typename Protocol>
static std::unique_ptr<gks::Workstation> openHp262xConnection(const Gconn *connection,
    gks::TerminalOpenMode mode)
{
    constexpr std::string_view tabletPrefix = "tablet:";
    const bool useTablet = connection
        && std::string_view(connection).substr(0, tabletPrefix.size()) == tabletPrefix;
    if (useTablet)
    {
        connection += tabletPrefix.size();
    }
    const gks::hp::GraphicsCharset charset = gks::hp::parseGraphicsCharset(connection);
    const gks::hp2393a::StatusFormat format = gks::hp2393a::parseStatusFormat(connection);
    return openHp262xWithMode<Protocol>(
        gks::openTerminalByteStream(connection), format, mode, charset, useTablet);
}

std::unique_ptr<gks::Workstation> gks::openHp2623a(const Gconn *connection)
{
    return openHp262xConnection<Hp2623aProtocol>(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openHp2623aPreserving(const Gconn *connection)
{
    return openHp262xConnection<Hp2623aProtocol>(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format, bool useTablet)
{
    return openHp262xWithMode<Hp2623aProtocol>(std::move(sink), format,
        TerminalOpenMode::Standard, hp::GraphicsCharset::Ascii, useTablet);
}

Gint gks::hp2627a::realizePen(const Gcobundl &color)
{
    return (color.red >= 0.5f ? 1 : 0) | (color.green >= 0.5f ? 2 : 0)
        | (color.blue >= 0.5f ? 4 : 0);
}

Gcobundl gks::hp2627a::realizeColor(const Gcobundl &color)
{
    return colors[realizePen(color)];
}

bool gks::hp2627a::checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format)
{
    if (!sink.supportsRead())
    {
        return false;
    }
    const std::optional<std::string> reply =
        hp2393a::readStatus(sink, static_cast<int>(report), format, true);
    if (!reply)
    {
        return false;
    }

    std::string_view fields = *reply;
    if ((report == Report::Capabilities || report == Report::Shading) && !fields.empty()
        && fields.back() == ',')
    {
        fields.remove_suffix(1);
    }
    switch (report)
    {
    case Report::Identity: return fields == "2627A";
    case Report::Display: return fields == "+00000,+00000,+00511,+00389,00002.,00002.";
    case Report::Capabilities: return fields == "3,8,2,2,1,0,0,1,1,1,1,2,0,0,0,0";
    case Report::Shading: return fields == "2,8,8";
    }
    return false;
}

std::unique_ptr<gks::Workstation> gks::openHp2627a(const Gconn *connection)
{
    return openHp262xConnection<Hp2627aProtocol>(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openHp2627aPreserving(const Gconn *connection)
{
    return openHp262xConnection<Hp2627aProtocol>(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openHp2627aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format, bool useTablet)
{
    return openHp262xWithMode<Hp2627aProtocol>(std::move(sink), format,
        TerminalOpenMode::Standard, hp::GraphicsCharset::Ascii, useTablet);
}
