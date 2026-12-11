#include <gks/character_terminal.h>
#include <gks/hardcopy.h>
#include <gks/hp2393a.h>
#include <gks/hp2648a.h>
#include <gks/hp_graphics.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/terminal_control.h>
#include <gks/raster_pattern.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <map>

namespace
{
constexpr std::string_view readCursor = "\x1b*s4^\x11";

Glimit fillBounds(const gks::FillArea &area, const Gtran &transform, Gfloat scale)
{
    const Glimit &window = transform.w;
    const Glimit &clip = area.clip ? *area.clip : window;
    const Gpoint lower = gks::mapWorkstationPoint(
        {std::max(window.xmin, clip.xmin), std::max(window.ymin, clip.ymin)}, transform, scale);
    const Gpoint upper = gks::mapWorkstationPoint(
        {std::min(window.xmax, clip.xmax), std::min(window.ymax, clip.ymax)}, transform, scale);
    return {std::max(0.0f, lower.x), std::min(gks::hp2648aWidth - 1.0f, upper.x),
        std::max(0.0f, lower.y), std::min(gks::hp2648aHeight - 1.0f, upper.y)};
}

gks::CellPixelRect clippedCell(const Gpoint &a, const Gpoint &b, const Glimit &bounds)
{
    const Gfloat left = std::ceil(std::max(std::min(a.x, b.x), bounds.xmin));
    const Gfloat right = std::floor(std::min(std::max(a.x, b.x), bounds.xmax));
    const Gfloat bottom = std::ceil(std::max(std::min(a.y, b.y), bounds.ymin));
    const Gfloat top = std::floor(std::min(std::max(a.y, b.y), bounds.ymax));
    if (!(left <= right && bottom <= top))
    {
        return {};
    }
    return {static_cast<Gint>(left), gks::hp2648aHeight - 1 - static_cast<Gint>(top),
        static_cast<Gint>(right) + 1, gks::hp2648aHeight - static_cast<Gint>(bottom)};
}

template<typename Paint>
void forEachFillCell(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
    const Glimit &bounds, const Paint &paint)
{
    if (gks::isAxisAlignedRectangle(area.points))
    {
        const gks::CellPixelRect cell = clippedCell(
            gks::mapWorkstationPoint(area.points[0], transform, scale),
            gks::mapWorkstationPoint(area.points[2], transform, scale), bounds);
        if (cell.width() > 0 && cell.height() > 0)
        {
            paint(cell);
        }
        return;
    }
    const Glimit *clip = area.clip ? &*area.clip : nullptr;
    gks::forEachFillSpan(area.points, transform, clip, [&](const std::vector<Gpoint> &span)
    {
        Gpoint start = gks::mapWorkstationPoint(span.front(), transform, scale);
        Gpoint end = gks::mapWorkstationPoint(span.back(), transform, scale);
        start.y = end.y = std::round(start.y);
        const gks::CellPixelRect row = clippedCell(start, end, bounds);
        if (row.width() > 0 && row.height() > 0)
        {
            paint(row);
        }
    });
}

std::string selectCartridge(Gint drive)
{
    return "\x1b&p" + std::to_string(drive) + "S";
}

class HpRasterTransfer
{
public:
    explicit HpRasterTransfer(gks::TerminalByteSink &sink) : sink(sink) {}

    bool read(char *bytes, std::size_t count)
    {
        while (count > 0)
        {
            const std::chrono::milliseconds remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
            if (remaining.count() <= 0)
            {
                return false;
            }
            const gks::TerminalReadResult received =
                sink.readSomeFor(bytes, count, static_cast<int>(remaining.count()));
            if (received.status != gks::TerminalReadStatus::Data
                || received.count == 0 || received.count > count)
            {
                return false;
            }
            bytes += received.count;
            count -= received.count;
        }
        return true;
    }

    bool match(std::string_view expected)
    {
        std::array<char, 16> data{};
        return expected.size() <= data.size() && read(data.data(), expected.size())
            && std::string_view(data.data(), expected.size()) == expected;
    }

    bool readRow(Gint *row)
    {
        std::array<char, 2> count{};
        if (!match("\x1b*b") || !read(count.data(), count.size()))
        {
            return false;
        }
        if (count == std::array<char, 2>{'0', 'W'})
        {
            return true;
        }
        std::array<char, gks::hp2648aWidth / 8> data{};
        if (count != std::array<char, 2>{'9', '0'} || !match("W") || !read(data.data(), data.size()))
        {
            return false;
        }
        for (std::size_t x = 0; x < gks::hp2648aWidth; ++x)
        {
            row[x] = (static_cast<unsigned char>(data[x / 8]) >> (7 - x % 8)) & 1;
        }
        return true;
    }

private:
    using Clock = std::chrono::steady_clock;
    gks::TerminalByteSink &sink;
    const Clock::time_point deadline = Clock::now() + std::chrono::seconds(95);
};

GError readHpRasterTransfer(gks::TerminalByteSink &sink, Gint drive, Gint *pixels)
{
    if (!gks::writeTerminalBytes(sink, selectCartridge(drive) + "\x1b" "e"))
    {
        return GERROR_IO_ERROR_WHILE_WRITING_WS;
    }
    HpRasterTransfer transfer(sink);
    if (!transfer.match("\x1b*r720s360tA"))
    {
        return GERROR_IO_ERROR_WHILE_READING_WS;
    }
    std::vector<Gint> raster(gks::hp2648aWidth * gks::hp2648aHeight);
    for (Gint y = 0; y < gks::hp2648aHeight; ++y)
    {
        if (!transfer.readRow(raster.data() + y * gks::hp2648aWidth))
        {
            return GERROR_IO_ERROR_WHILE_READING_WS;
        }
    }
    if (!transfer.match(std::string_view("\x1b*rB\0\0", 6)))
    {
        return GERROR_IO_ERROR_WHILE_READING_WS;
    }
    std::copy(raster.begin(), raster.end(), pixels);
    return GERROR_NONE;
}

class Hp2648aProtocol : public gks::TerminalProtocol, public gks::TerminalHardcopy,
    public gks::TerminalNativePolyline
{
public:
    void open(std::string &output) override
    {
        output.append(gks::hp::showGraphics);
    }

    bool openPreserving(std::string &output) override
    {
        open(output);
        return true;
    }

    GError validateCopy(const gks::TerminalByteSink &sink, const Ghardcopy &request) const override
    {
        if (!sink.supportsRead()
            || (request.destination != GHC_CARTRIDGE && request.destination != GHC_PRINTER
                && request.destination != GHC_VIDEO_COPIER))
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const bool validUnit = request.destination == GHC_CARTRIDGE
            ? request.unit == 1 || request.unit == 2
            : request.destination == GHC_VIDEO_COPIER ? request.unit == 4 : request.unit == 0;
        return validUnit && request.dimensions.x == 0 && request.copies == 1 && request.options == 0
            && request.paperOffset.x == 0 && request.paperOffset.y == 0
            ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
    }

    GError copyPicture(gks::TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, std::string &queuedInput) override
    {
        const std::string commands = request.destination == GHC_VIDEO_COPIER ? "\x1b&p4u5C"
            : "\x1b&p" + std::to_string(request.destination == GHC_PRINTER ? 5 : request.unit)
                + "D\x1b&p5u0C";
        const GError status = gks::hp2393a::completeDeviceOperation(sink, commands, queuedInput);
        if (status == GERROR_NONE)
        {
            result.completion = request.destination == GHC_PRINTER ? GHC_COMPLETED : GHC_SUBMITTED;
        }
        return status;
    }

    GError restoreSnapshot(gks::TerminalByteSink &sink, const Ghp2648asnapshot &request,
        std::string &queuedInput)
    {
        std::string output = request.clearBeforeRestore ? "\x1b*rC" : "";
        std::string mode;
        selectMode('4', mode);
        gks::hp::appendModeCommand(mode, output);
        output += selectCartridge(request.drive);
        output += "\x1b&p5u5C";
        const GError status = gks::hp2393a::completeDeviceOperation(sink, output, queuedInput);
        drawingColor.outputCompleted(status == GERROR_NONE);
        raster.invalidate();
        raster.outputCompleted(true);
        return status;
    }

    GError setLinePattern(const Ghp2648alinepattern &pattern, bool &changed)
    {
        const bool standard = pattern.lineType >= GLN_SOLID && pattern.lineType <= GLN_DASHDOT;
        if ((!standard && gks::hp::nativeLinePattern(pattern.lineType) == 1)
            || pattern.mask < 0 || pattern.mask > 255 || pattern.repeat < 1 || pattern.repeat > 16)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const std::pair<Gint, Gint> definition{pattern.mask, pattern.repeat};
        const std::map<Gint, std::pair<Gint, Gint>>::const_iterator prior = lineDefinitions.find(pattern.lineType);
        changed = prior == lineDefinitions.end() || prior->second != definition;
        lineDefinitions.insert_or_assign(pattern.lineType, definition);
        return GERROR_NONE;
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool tryNativePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, const Glimit *clip, std::string &output) override
    {
        return strokePolyline(points, transform, lineType, color, 1.0f, clip, output);
    }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        const std::map<Gint, std::pair<Gint, Gint>>::const_iterator entry = lineDefinitions.find(lineType);
        if (entry == lineDefinitions.end())
        {
            return false;
        }
        replaceRectangleEcho({}, output);
        raster.invalidate();
        const std::pair<Gint, Gint> definition = entry->second;
        gks::hp::renderDefinedLine(points, transform,
            std::min(width, static_cast<Gfloat>(gks::hp2648aWidth)),
            clip, {gks::hp2648aWidth, gks::hp2648aHeight}, definition.first, definition.second,
            [&](const std::vector<Gpoint> &device)
            {
                if (programmedMask.select(definition))
                {
                    output.append("\x1b*m").append(std::to_string(definition.first)).push_back(' ');
                    output.append(std::to_string(definition.second)).push_back('C');
                }
                selectVectorSettings(color, 2, output);
                gks::hp::appendCompactVector(device, output);
            },
            [&](const std::vector<Gpoint> &device)
            {
                selectVectorSettings(color, 1, output);
                gks::hp::appendCompactVector(device, output);
            },
            [&](const gks::CellPixelRect &cell) { appendCell(cell, color, output); });
        return true;
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        graphicsInput = gks::usesGraphicsCursor(prompt.function);
        stroke = prompt.function == GFN_REQUEST_STROKE;
        samplingCursor = prompt.continuous && prompt.mode == GSAMPLE;
        cursorRequestPending = false;
        trigger = false;
        rectangleEcho = graphicsInput && prompt.function == GFN_REQUEST_LOCATOR
            && prompt.echo == GECHO && prompt.promptEchoType == 5;
        if (canUseRubberBand(prompt))
        {
            std::string parameters;
            selectSolidAreaPattern(parameters);
            gks::hp::appendModeCommand(parameters, output);
            gks::hp::appendVector({*prompt.initialPosition}, output);
            // Moving to the anchor lowers the pen, so lift it again for preview.
            output.append("\x1b*pA\x1b*dM");
            rubberBand.select(true);
            usedRubberBand = true;
        }
        if (graphicsInput)
        {
            // A graphics cursor move can pan the zoomed display.
            zoomCenterMayMove = true;
            if (prompt.initialPosition && onRaster(*prompt.initialPosition))
            {
                output.append("\x1b*d");
                gks::hp::appendPosition(*prompt.initialPosition, output);
                output.push_back('O');
            }
            if (prompt.echo == GECHO || !samplingCursor)
            {
                output.append("\x1b*dK");
            }
            requestCursor(output);
        }
    }

    bool pollsNativeEvents() const override { return true; }

    void pollInput(std::string &output) override
    {
        if (graphicsInput && !cursorRequestPending && !trigger)
        {
            requestCursor(output);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (!graphicsInput)
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (trigger)
        {
            trigger = false;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        bytes.erase(0, bytes.find_first_not_of("\x04\n\r"));
        if (!bytes.empty() && (bytes.front() == '\x03' || bytes.front() == '\x1b'))
        {
            return gks::decodeTerminalKey(bytes);
        }
        const std::size_t end = bytes.find_first_of("\r\n\x04");
        if (end == std::string::npos)
        {
            return std::nullopt;
        }
        std::string_view report(bytes.data(), end);
        int x = 0;
        int y = 0;
        int key = 0;
        const bool valid = gks::hp::readDecimal(report, x) && gks::hp::readDecimal(report, y)
            && (samplingCursor || gks::hp::readDecimal(report, key)) && report.empty()
            && onRaster({static_cast<Gfloat>(x), static_cast<Gfloat>(y)})
            && key >= 0 && key <= 127;
        bytes.erase(0, end + 1);
        cursorRequestPending = false;
        // A graphics status report suppresses local echo until the host sends CR.
        output.push_back('\r');
        if (!valid)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (!samplingCursor)
        {
            if (key == 3 || key == 27)
            {
                return InputEvent{InputEventKind::Break, {}};
            }
            trigger = !stroke || key == '\r' || key == '.';
            if (!trigger)
            {
                requestCursor(output);
            }
        }
        return InputEvent{InputEventKind::Position,
            {static_cast<Gfloat>(x), static_cast<Gfloat>(y)}};
    }

    void endInput(std::string &output) override
    {
        stopRubberBand(output);
        if (graphicsInput)
        {
            // This also cancels a pending read and leaves graphics memory intact.
            output.append("\x1b*dL");
        }
        replaceRectangleEcho({}, output);
        rectangleEcho = false;
        graphicsInput = false;
        cursorRequestPending = false;
        trigger = false;
    }

    void setInputEcho(GFunction request, const std::optional<gks::InputEcho> &echo,
        std::string &output) override
    {
        if (request != GFN_REQUEST_LOCATOR || !rectangleEcho)
        {
            return;
        }
        replaceRectangleEcho(echo && output.empty() ? knownOutline(*echo) : RectanglePixels{},
            output);
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const override
    {
        return raster.read(upperLeft, dimensions, colors, stride);
    }

    void outputCompleted(bool written) override
    {
        if (written)
        {
            echoRecovery.clear();
        }
        else
        {
            echoRecovery.insert(activeOutline.begin(), activeOutline.end());
            activeOutline.clear();
            rectangleEcho = false;
        }
        raster.outputCompleted(written);
        rubberBand.outputCompleted(written);
        zoomEnabled.outputCompleted(written);
        zoomSize.outputCompleted(written);
        zoomCenter.outputCompleted(written);
        if (written && pendingZoom)
        {
            committedZoom = pendingZoom;
        }
        pendingZoom.reset();
        resetAttributes(written);
        if (!written)
        {
            cursorRequestPending = false;
        }
    }

    void resetAttributes(bool written)
    {
        drawingColor.outputCompleted(written);
        vectorPattern.outputCompleted(written);
        programmedMask.outputCompleted(written);
        areaPattern.outputCompleted(written);
        textSize.outputCompleted(written);
        textDirection.outputCompleted(written);
        textSlant.outputCompleted(written);
        textOrigin.outputCompleted(written);
    }

    void resynchronize(std::string &output) override
    {
        if (usedRubberBand && rubberBand.select(false))
        {
            output.append("\x1b*dN\x1b*dL");
        }
        if (!echoRecovery.empty())
        {
            output.append("\x1b*dL");
            for (const RectanglePixels::value_type &pixel : echoRecovery)
            {
                const Gint y = pixel.first.first;
                const Gint x = pixel.first.second;
                appendDot({static_cast<Gfloat>(x), static_cast<Gfloat>(y)}, pixel.second, output);
                raster.fill(x, y, x + 1, y + 1, pixel.second);
            }
        }
        open(output);
        if (committedZoom)
        {
            setZoom(*committedZoom, output);
        }
    }

    void setZoom(const Ghp2648azoom &view, std::string &output)
    {
        const std::size_t before = output.size();
        if (view.enabled != 0)
        {
            enableZoom(view, output);
        }
        else if (zoomEnabled.select(false))
        {
            output.append("\x1b*dH");
        }
        if (before != output.size())
        {
            pendingZoom = view;
            cursorRequestPending = false;
        }
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        replaceRectangleEcho({}, output);
        raster.invalidate();
        appendVector(devicePoints, lineType, colorIndex, output);
    }

    void appendVector(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output)
    {
        selectVectorSettings(colorIndex, gks::hp::nativeLinePattern(lineType), output);

        gks::hp::appendCompactVector(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }

        replaceRectangleEcho({}, output);
        raster.invalidate();
        appendDot(deviceCenter, colorIndex, output);
        return true;
    }

    bool supportsDotBatch() const override { return true; }

    void drawDots(const std::vector<Gpoint> &points, Gint colorIndex,
        std::string &output) override
    {
        replaceRectangleEcho({}, output);
        raster.invalidate();
        selectVectorSettings(colorIndex, 11, output);
        appendPoints(points, output);
    }

    static void appendPoints(const std::vector<Gpoint> &points, std::string &output)
    {
        output.append("\x1b*pfa");
        gks::hp::appendPosition(points.front(), output);
        // Draw the first point explicitly after moving with the pen raised.
        output.append("db");
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            if (i != 1)
            {
                output.push_back(' ');
            }
            gks::hp::appendPosition(points[i], output);
        }
        output.push_back('Z');
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        replaceRectangleEcho({}, output);
        gks::forEachRasterCell(array, transform, {gks::hp2648aWidth, gks::hp2648aHeight},
            [&](const gks::CellPixelRect &cell, Gint color) { appendCell(cell, color, output); });
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<gks::hp::NativeLabel> label = gks::hp::realizeLabel(
            text, transform, extent, gks::hp::LabelModel::Hp2648a);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            replaceRectangleEcho({}, *output);
            raster.invalidate();
            std::string parameters;
            selectDrawingColor(text.colorIndex, parameters);
            selectSolidAreaPattern(parameters);
            if (textSize.select(label->size))
            {
                parameters.append(std::to_string(label->size)).push_back('m');
            }
            if (textDirection.select(label->orientation))
            {
                parameters.append(std::to_string(label->orientation)).push_back('n');
            }
            if (textSlant.select(label->slanted))
            {
                parameters.push_back(label->slanted ? 'o' : 'p');
            }
            if (textOrigin.select(label->justification))
            {
                parameters.append(std::to_string(label->justification)).push_back('q');
            }
            gks::hp::appendModeCommand(parameters, *output);
            gks::hp::appendLabel(label->origin, label->bytes(text.string), *output);
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        replaceRectangleEcho({}, output);
        const Glimit bounds = fillBounds(area, transform, scale);
        if (area.indexedPattern)
        {
            return fillPattern(area, transform, scale, bounds, output);
        }
        if (area.interior != GSOLID)
        {
            return false;
        }
        forEachFillCell(area, transform, scale, bounds,
            [&](const gks::CellPixelRect &cell) { appendCell(cell, area.colorIndex, output); });
        return true;
    }

    Gflinter realizeFillInterior([[maybe_unused]] Gflinter interior) const override
    {
        return GHOLLOW;
    }

    void clear(std::string &output) override
    {
        stopRubberBand(output);
        replaceRectangleEcho({}, output);
        cursorRequestPending = false;
        // The clear-graphics command erases only the visible region under zoom.
        appendAreaFill({0, 0, gks::hp2648aWidth, gks::hp2648aHeight}, '1', 1, output);
        raster.clear();
    }

    void close(std::string &output) override
    {
        stopRubberBand(output);
        replaceRectangleEcho({}, output);
        output.append(gks::hp::hideGraphics);
    }

private:
    using RectanglePixels = std::map<std::pair<Gint, Gint>, Gint>;

    RectanglePixels knownOutline(const gks::InputEcho &echo) const
    {
        if (!echo.rectangles.empty() || !echo.labels.empty())
        {
            return {};
        }
        const Glimit bounds{std::max(0.0f, echo.area.xmin),
            std::min(gks::hp2648aWidth - 1.0f, echo.area.xmax),
            std::max(0.0f, echo.area.ymin), std::min(gks::hp2648aHeight - 1.0f, echo.area.ymax)};
        RectanglePixels pixels;
        for (const Gipoint &point : gks::hp::echoRectanglePixels(echo, bounds))
        {
            Gint color = 0;
            if (!raster.read(point, {1, 1}, &color, 1))
            {
                return {};
            }
            pixels.emplace(std::pair<Gint, Gint>{point.y, point.x}, color);
        }
        return pixels;
    }

    void replaceRectangleEcho(RectanglePixels next, std::string &output) const
    {
        if (activeOutline == next)
        {
            return;
        }
        const char previousMode = drawingColor.current().value_or('2');
        const Gint previousPattern = vectorPattern.current().value_or(1);
        std::string parameters;
        selectMode('3', parameters);
        selectPattern(11, parameters);
        gks::hp::appendModeCommand(parameters, output);
        complementOutline(activeOutline, output);
        complementOutline(next, output);
        activeOutline = std::move(next);
        output.append("\x1b*pA");
        parameters.clear();
        selectMode(previousMode, parameters);
        selectPattern(previousPattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    void complementOutline(const RectanglePixels &pixels, std::string &output) const
    {
        if (pixels.empty())
        {
            return;
        }
        // Recover a short write by restoring the original colors absolutely.
        echoRecovery.insert(pixels.begin(), pixels.end());
        std::vector<Gpoint> points;
        points.reserve(pixels.size());
        for (const RectanglePixels::value_type &pixel : pixels)
        {
            points.push_back({static_cast<Gfloat>(pixel.first.second),
                static_cast<Gfloat>(pixel.first.first)});
        }
        appendPoints(points, output);
    }

    void enableZoom(const Ghp2648azoom &view, std::string &output)
    {
        if (zoomCenterMayMove)
        {
            zoomCenter.outputCompleted(false);
        }
        zoomCenterMayMove = graphicsInput;
        const bool turnOn = zoomEnabled.select(true);
        const bool sizeChanged = zoomSize.select(view.magnification);
        const bool centerChanged = zoomCenter.select({view.center.x, view.center.y});
        if (!turnOn && !sizeChanged && !centerChanged)
        {
            return;
        }

        output.append("\x1b*d");
        if (sizeChanged)
        {
            output.append(std::to_string(view.magnification));
            output.push_back(turnOn || centerChanged ? 'i' : 'I');
        }
        if (centerChanged)
        {
            output.append(std::to_string(view.center.x));
            output.push_back(',');
            output.append(std::to_string(view.center.y));
            output.push_back(turnOn ? 'j' : 'J');
        }
        if (turnOn)
        {
            output.push_back('G');
        }
    }

    static bool onRaster(Gpoint point)
    {
        return point.x >= 0 && point.x <= gks::hp2648aWidth - 1
            && point.y >= 0 && point.y <= gks::hp2648aHeight - 1;
    }

    void requestCursor(std::string &output)
    {
        output.append(samplingCursor ? "\x1b*s3^\x11" : readCursor);
        cursorRequestPending = true;
    }

    static bool canUseRubberBand(const gks::InputPrompt &prompt)
    {
        const Glimit &area = prompt.area;
        return prompt.function == GFN_REQUEST_LOCATOR && prompt.promptEchoType == 4
            && prompt.echo == GECHO && prompt.initialPosition
            && area.xmin <= 0 && area.xmax >= gks::hp2648aWidth - 1
            && area.ymin <= 0 && area.ymax >= gks::hp2648aHeight - 1
            && onRaster(*prompt.initialPosition);
    }

    void stopRubberBand(std::string &output)
    {
        if (rubberBand.current() == true)
        {
            rubberBand.select(false);
            output.append("\x1b*dN");
        }
    }

    bool usedRubberBand = false;
    gks::TerminalAttribute<bool> rubberBand;
    mutable gks::TerminalRasterShadow raster{gks::hp2648aWidth, gks::hp2648aHeight};
    static constexpr int bottomRow = gks::hp2648aHeight - 1;

    void selectDrawingColor(Gint colorIndex, std::string &parameters) const
    {
        selectMode(colorIndex == 0 ? '1' : '2', parameters);
    }

    void selectMode(char mode, std::string &parameters) const
    {
        if (drawingColor.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectSolidAreaPattern(std::string &parameters) const
    {
        selectPattern(1, parameters);
    }

    void selectPattern(Gint pattern, std::string &parameters) const
    {
        if (vectorPattern.select(pattern))
        {
            parameters.append(std::to_string(pattern));
            parameters.push_back('b');
        }
    }

    void selectVectorSettings(Gint colorIndex, Gint pattern, std::string &output)
    {
        std::string parameters;
        selectDrawingColor(colorIndex, parameters);
        selectPattern(pattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    bool fillPattern(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        const Glimit &bounds, std::string &output)
    {
        const gks::IndexedPattern &tile = *area.indexedPattern;
        const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
        const bool useAffine = gks::needsAffinePattern(area);
        const gks::AffinePattern affine(gks::mapWorkstationPoint(area.patternReference, transform, scale),
            {area.patternWidth.x * scale, area.patternWidth.y * scale},
            {area.patternHeight.x * scale, area.patternHeight.y * scale});
        if (useAffine && !affine.valid())
        {
            return false;
        }

        const auto wrap = [](Gint offset, Gint period) { return (offset % period + period) % period; };
        const auto pixel = [&](Gint x, Gint y)
        {
            const Gint color = useAffine ? affine.colorAt(tile, {static_cast<Gfloat>(x), static_cast<Gfloat>(y)})
                : gks::indexedPatternColor(tile, grid,
                    wrap(x - grid.xOrigin, grid.width), wrap(-y - grid.yOrigin, grid.height));
            return static_cast<Gint>(color != 0);
        };
        const bool native = !useAffine && 8 % grid.width == 0 && 8 % grid.height == 0
            && gks::isAxisAlignedRectangle(area.points);
        if (native)
        {
            std::array<unsigned, 8> rows{};
            for (Gint y = 0; y < 8; ++y)
            {
                for (Gint x = 0; x < 8; ++x)
                {
                    rows[y] |= static_cast<unsigned>(pixel(x, y)) << (7 - x);
                }
            }
            forEachFillCell(area, transform, scale, bounds, [&](const gks::CellPixelRect &cell)
            {
                if (areaPattern.select(rows))
                {
                    gks::hp::appendAreaPattern(rows, output);
                }
                appendAreaFill(cell, '4', 3, output);
                forEachPatternRun(cell, pixel, [&](const gks::CellPixelRect &run, Gint color)
                {
                    raster.fill(run.left, bottomRow - run.top, run.right, bottomRow - run.top + 1, color);
                });
            });
        }
        else
        {
            forEachFillCell(area, transform, scale, bounds, [&](const gks::CellPixelRect &cell)
            {
                forEachPatternRun(cell, pixel,
                    [&](const gks::CellPixelRect &run, Gint color) { appendCell(run, color, output); });
            });
        }
        return true;
    }

    template<typename Pixel, typename Paint>
    static void forEachPatternRun(const gks::CellPixelRect &cell, const Pixel &pixel, const Paint &paint)
    {
        for (Gint row = cell.top; row < cell.bottom; ++row)
        {
            const Gint y = bottomRow - row;
            for (Gint left = cell.left; left < cell.right;)
            {
                const Gint color = pixel(left, y);
                Gint right = left + 1;
                while (right < cell.right && pixel(right, y) == color)
                {
                    ++right;
                }
                paint(gks::CellPixelRect{left, row, right, row + 1}, color);
                left = right;
            }
        }
    }

    void appendAreaFill(const gks::CellPixelRect &cell, char mode, Gint pattern,
        std::string &output)
    {
        output.append("\x1b*m");
        selectMode(mode, output);
        selectPattern(pattern, output);
        const Gpoint lower{static_cast<Gfloat>(cell.left), static_cast<Gfloat>(bottomRow - cell.bottom + 1)};
        const Gpoint upper{static_cast<Gfloat>(cell.right - 1), static_cast<Gfloat>(bottomRow - cell.top)};
        gks::hp::appendRectangle(lower, upper, output);
    }

    void appendCell(const gks::CellPixelRect &cell, Gint color, std::string &output)
    {
        const Gpoint lower{static_cast<Gfloat>(cell.left),
            static_cast<Gfloat>(bottomRow - (cell.bottom - 1))};
        const Gpoint upper{static_cast<Gfloat>(cell.right - 1),
            static_cast<Gfloat>(bottomRow - cell.top)};

        if (cell.width() > 1 && cell.height() > 1)
        {
            // Absolute area fill accepts inclusive lower-left and upper-right dots.
            appendAreaFill(cell, color == 0 ? '1' : '2', 1, output);
        }
        else if (cell.width() > 1 || cell.height() > 1)
        {
            appendVector({lower, upper}, GLN_SOLID, color, output);
        }
        else
        {
            appendDot(lower, color, output);
        }
        raster.fill(cell.left, bottomRow - cell.bottom + 1, cell.right,
            bottomRow - cell.top + 1, color == 0 ? 0 : 1);
    }

    void appendDot(const Gpoint &point, Gint colorIndex, std::string &output)
    {
        selectVectorSettings(colorIndex, 1, output);
        output.append("\x1b*pfa");
        gks::hp::appendPosition(point, output);
        output.push_back('D');
    }

    mutable gks::TerminalAttribute<char> drawingColor;
    mutable gks::TerminalAttribute<Gint> vectorPattern;
    std::map<Gint, std::pair<Gint, Gint>> lineDefinitions;
    gks::TerminalAttribute<std::pair<Gint, Gint>> programmedMask;
    gks::TerminalAttribute<std::array<unsigned, 8>> areaPattern;
    mutable gks::TerminalAttribute<Gint> textSize;
    mutable gks::TerminalAttribute<Gint> textDirection;
    mutable gks::TerminalAttribute<bool> textSlant;
    mutable gks::TerminalAttribute<Gint> textOrigin;
    gks::TerminalAttribute<bool> zoomEnabled;
    gks::TerminalAttribute<Gint> zoomSize;
    gks::TerminalAttribute<std::pair<Gint, Gint>> zoomCenter;
    std::optional<Ghp2648azoom> committedZoom;
    std::optional<Ghp2648azoom> pendingZoom;
    bool zoomCenterMayMove = false;
    mutable RectanglePixels activeOutline;
    mutable RectanglePixels echoRecovery;
    bool rectangleEcho = false;
    bool graphicsInput = false;
    bool cursorRequestPending = false;
    bool samplingCursor = false;
    bool stroke = false;
    bool trigger = false;
};
}

GError gks::readHp2648aSnapshot(Workstation &workstation, Gint drive, Gint *pixels)
{
    return exchangeCharacterTerminalControl(workstation,
        [drive, pixels](TerminalByteSink &sink, std::string &)
    {
        return readHpRasterTransfer(sink, drive, pixels);
    });
}

GError gks::restoreHp2648aSnapshot(Workstation &workstation,
    const Ghp2648asnapshot &request, bool &changed)
{
    Hp2648aProtocol *protocol = dynamic_cast<Hp2648aProtocol *>(characterTerminalProtocol(workstation));
    if (!protocol)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return exchangeCharacterTerminalControl(workstation,
        [&](TerminalByteSink &sink, std::string &queuedInput)
    {
        changed = true;
        return protocol->restoreSnapshot(sink, request, queuedInput);
    });
}

GError gks::setHp2648aLinePattern(Workstation &workstation, const Ghp2648alinepattern &pattern,
    bool &changed)
{
    Hp2648aProtocol *protocol = dynamic_cast<Hp2648aProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? protocol->setLinePattern(pattern, changed) : GERROR_ESCAPE_NOT_SUPPORTED;
}

GError gks::setHp2648aZoom(Workstation &workstation, const Ghp2648azoom &view)
{
    Hp2648aProtocol *protocol = dynamic_cast<Hp2648aProtocol *>(characterTerminalProtocol(workstation));
    if (!protocol)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    if ((view.enabled != 0 && view.enabled != 1)
        || (view.enabled == 1 && (view.magnification < 1 || view.magnification > 16
            || view.center.x < 0 || view.center.x >= hp2648aWidth
            || view.center.y < 0 || view.center.y >= hp2648aHeight)))
    {
        return GERROR_INVALID_ESCAPE_DATA;
    }
    return writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        protocol->setZoom(view, output);
        return GERROR_NONE;
    });
}

std::unique_ptr<gks::Workstation> gks::openHp2648a(const Gconn *connection)
{
    return openHp2648aWithSink(openTerminalByteStream(connection));
}

static std::unique_ptr<gks::Workstation> openHp2648aWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, gks::TerminalOpenMode mode)
{
    return gks::openCharacterTerminal(std::move(sink), std::make_unique<Hp2648aProtocol>(),
        Gipoint{gks::hp2648aWidth, gks::hp2648aHeight}, mode);
}

std::unique_ptr<gks::Workstation> gks::openHp2648aPreserving(const Gconn *connection)
{
    return openHp2648aWithMode(openTerminalByteStream(connection), TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openHp2648aWithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openHp2648aWithMode(std::move(sink), TerminalOpenMode::Standard);
}
