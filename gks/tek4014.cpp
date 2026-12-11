#include <gks/character_terminal.h>
#include <gks/gdp.h>
#include <gks/hardcopy.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/tek4014.h>
#include <gks/segment_motion.h>
#include <gks/tek_profile.h>
#include <gks/terminal_control.h>
#include <gks/terminal_stroke.h>
#include <gks/wy370.h>
#include <gks/wy370_palette.h>

#include <map>
#include <gks/tek_gin.h>

#include <gks/tek_coordinates.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>

namespace
{
constexpr char graphMode = '\x1d';
constexpr char pointPlotMode = '\x1c';
constexpr char incrementalPlotMode = '\x1e';
constexpr char alphaMode = '\x1f';
constexpr char solidVectors = '`';
constexpr char transientSolidVectors = 'p';
constexpr std::string_view ginArm = "\x1b\x1a";
constexpr std::string_view ginEnquiry = "\x1b\x05";
// The terminal requires at least 15 ms between arming and enquiring.
constexpr int echoReadMilliseconds = 30;
constexpr std::size_t ginCoordinateBytes = 4;

enum class EchoGin { Inactive, Armed, Enquired, Sampled, TriggerReady, Finished };

struct Wy370Label
{
    Gpoint origin;
    char size;
};

std::optional<Wy370Label> realizeWy370Label(
    const gks::Text &text, const Gtran &transform, Gextent &extent)
{
    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat height = text.up.y * scale;
    if (!(scale > 0) || !std::isfinite(scale) || !std::isfinite(text.anchor.x)
        || !std::isfinite(text.anchor.y))
    {
        return std::nullopt;
    }
    if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
        || text.up.x != 0 || text.base.y != 0 || text.base.x <= 0
        || (std::abs(height - 8) > 0.0001f && std::abs(height - 13) > 0.0001f)
        || text.string.empty() || text.string.size() > 127
        || !std::all_of(text.string.begin(), text.string.end(),
            [](char character) { return character >= ' ' && character <= '~'; }))
    {
        return std::nullopt;
    }

    const bool small = height < 10;
    const Gfloat width = (small ? 5.0f : 8.0f) * text.string.size();
    const Gfloat cellHeight = small ? 8.0f : 480.0f / 36;
    const Gfloat aligned = text.alignment.hor == GAH_CENTER ? width / 2
        : (text.alignment.hor == GAH_RIGHT ? width : 0);
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{std::round(anchor.x - aligned), std::round(anchor.y)};
    const Gpoint farCorner{origin.x + width, origin.y + cellHeight};
    // Leave room for the terminal cursor advance after the last character.
    if (origin.x < 0 || origin.y < 0 || farCorner.x > 639 || farCorner.y > 479)
    {
        return std::nullopt;
    }
    const auto toWorld = [&](Gpoint point) {
        return Gpoint{transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };
    const auto contained = [](Gpoint point, const Glimit &bounds) {
        return point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax;
    };
    const Gpoint lower = toWorld(origin);
    const Gpoint upper = toWorld(farCorner);
    if (!contained(lower, transform.w) || !contained(upper, transform.w)
        || (text.clip && (!contained(lower, *text.clip) || !contained(upper, *text.clip))))
    {
        return std::nullopt;
    }
    const Gpoint right{upper.x, lower.y};
    extent = {right, lower, right, upper, {lower.x, upper.y}};
    return Wy370Label{origin, small ? ':' : '8'};
}

char vectorStyle(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DOTTED: return 'a';
    case GLN_DASHDOT: return 'b';
    case GLN_DASHED: return 'c';
    case GLN_LONG_DASHED: return 'd';
    default: return solidVectors;
    }
}

enum class StorageCopier { Absent, Submission, Completion };

// The reply to ESC ENQ outside GIN contains status and four coordinate bytes.
std::optional<unsigned char> readTekCopyStatus(gks::TerminalByteSink &sink,
    gks::TekGinTerminator terminator, int timeoutMilliseconds, std::string &queuedInput)
{
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::milliseconds;
    const Clock::time_point deadline = Clock::now() + Milliseconds(timeoutMilliseconds);
    const std::string_view suffix = terminator == gks::TekGinTerminator::Cr ? "\r"
        : terminator == gks::TekGinTerminator::CrEot ? "\r\x04"
        : terminator == gks::TekGinTerminator::EotCr ? "\x04\r" : "";
    constexpr std::size_t payload = 5;
    std::array<char, payload + 2> frame{};
    const std::size_t expected = payload + suffix.size();
    std::size_t read = 0;
    while (read < expected)
    {
        const Milliseconds remaining = std::chrono::duration_cast<Milliseconds>(deadline - Clock::now());
        if (remaining.count() <= 0)
        {
            break;
        }
        const gks::TerminalReadResult part =
            sink.readSomeFor(frame.data() + read, expected - read, static_cast<int>(remaining.count()));
        if (part.status != gks::TerminalReadStatus::Data || part.count == 0)
        {
            break;
        }
        read += part.count;
        if (terminator == gks::TekGinTerminator::Optional)
        {
            // The previous optional report may have left control delimiters.
            const std::size_t first = std::string_view(frame.data(), read).find_first_not_of("\r\x04");
            if (first == std::string_view::npos)
            {
                read = 0;
            }
            else if (first != 0)
            {
                std::move(frame.begin() + first, frame.begin() + read, frame.begin());
                read -= first;
            }
        }
    }

    const bool framed = read == expected
        && std::equal(suffix.begin(), suffix.end(), frame.begin() + payload);
    const auto field = [](unsigned char byte) { return (byte & 0x60) == 0x20; };
    if (!framed || !std::all_of(frame.begin(), frame.begin() + payload, field))
    {
        queuedInput.append(frame.data(), read);
        return std::nullopt;
    }
    if (terminator == gks::TekGinTerminator::Optional)
    {
        char separator = 0;
        for (int index = 0; index < 2; ++index)
        {
            const gks::TerminalReadResult tail = sink.pollSome(&separator, 1);
            if (tail.status != gks::TerminalReadStatus::Data || tail.count == 0)
            {
                break;
            }
            if (separator != '\r' && separator != '\x04')
            {
                queuedInput.push_back(separator);
                break;
            }
        }
    }
    return static_cast<unsigned char>(frame.front());
}

char wyseSpecialPointCode(Gint percent)
{
    // Appendix H, Table H-7. Choose one character for each intensity.
    constexpr std::array<Gint, 38> levels{0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
        10, 11, 12, 13, 14, 16, 17, 19, 20, 22, 23, 25, 28, 31, 34, 38,
        41, 44, 47, 50, 56, 62, 69, 75, 81, 88, 94, 100};
    constexpr std::string_view codes = "@AGLPSVXYZ[\\]_ !\"#$%&'()*+,-./01234567";
    static_assert(codes.size() == levels.size());
    const std::array<Gint, 38>::const_iterator next =
        std::upper_bound(levels.begin(), levels.end(), percent);
    return codes[next - levels.begin() - 1];
}

class TekStorageProtocol : public gks::TerminalProtocol, public gks::TerminalNativePolyline,
    public gks::TerminalHardcopy, public gks::SegmentMotionDevice
{
public:
    TekStorageProtocol(gks::tek::Profile profile, gks::TekGinTerminator terminator,
        std::optional<gks::Wy370Options> wyse = std::nullopt, StorageCopier copier = StorageCopier::Absent,
        std::optional<Gwstype> storageType = std::nullopt)
        : gin(terminator, wyse.has_value()), profile(profile), storageType(storageType), wyse(wyse),
          statusTerminator(terminator), copier(copier) {}

    bool motionAvailable() const override
    {
        return (storageType == GWSTYPE_TEK4010 || storageType == GWSTYPE_TEK4014
                || storageType == GWSTYPE_TEK4014_ENHANCED)
            && vectorMode.current() != transientSolidVectors;
    }

    std::optional<Gint> motionPen(Gint color) const override
    {
        // Measure stored marks only. Color zero can select write-through.
        return color == 1 ? std::optional<Gint>{1} : std::nullopt;
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!(point.x >= 0 && point.x <= profile.raster.x - 1.0f
            && point.y >= 0 && point.y <= profile.raster.y - 1.0f))
        {
            return std::nullopt;
        }
        const Gipoint address = wirePoint(point);
        return Gpoint{static_cast<Gfloat>(address.x), static_cast<Gfloat>(address.y)};
    }

    Gfloat motionPadding() const override { return isEnhanced() ? 16.0f : 4.0f; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        return type == GMK_DOT ? gks::MotionMarker::Dot : gks::MotionMarker::Strokes;
    }

    GError setPointIntensity(const Gwy370pointintensity &request)
    {
        if (!wyse)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (request.percent < -1 || request.percent > 100)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        wysePointIntensity = request.percent < 0 ? '\0' : wyseSpecialPointCode(request.percent);
        return GERROR_NONE;
    }

    GError validateCopy(const gks::TerminalByteSink &sink, const Ghardcopy &request) const override
    {
        if (copier == StorageCopier::Absent || !sink.supportsRead() || request.destination != GHC_STORAGE_COPIER)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        return request.dimensions.x == 0 && request.copies == 1 && request.options == 0
            && request.paperOffset.x == 0 && request.paperOffset.y == 0 && request.unit == 0
            ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
    }

    GError copyPicture(gks::TerminalByteSink &sink, [[maybe_unused]] const Ghardcopy &request,
        Ghardcopyresult &result, std::string &queuedInput) override
    {
        if (!gks::writeTerminalBytes(sink, "\x1f\x1b\x05"))
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        const std::optional<unsigned char> ready = readTekCopyStatus(sink, statusTerminator,
            1000, queuedInput);
        constexpr unsigned char copierNotReady = 0x10;
        if (!ready || (*ready & copierNotReady))
        {
            return gks::writeTerminalBytes(sink, "\x1f")
                ? GERROR_IO_ERROR_WHILE_READING_WS : GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        const bool waitForCopy = copier == StorageCopier::Completion;
        if (!gks::writeTerminalBytes(sink, waitForCopy ? "\x1b\x17\x1b\x05" : "\x1b\x17"))
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        if (!waitForCopy)
        {
            result.completion = GHC_SUBMITTED;
            return GERROR_NONE;
        }
        // The 4014 reports the immediate enquiry after the copy finishes.
        const std::optional<unsigned char> finished = readTekCopyStatus(sink, statusTerminator,
            45000, queuedInput);
        if (!gks::writeTerminalBytes(sink, "\x1f"))
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        if (!finished || (*finished & copierNotReady))
        {
            return GERROR_IO_ERROR_WHILE_READING_WS;
        }
        result.completion = GHC_COMPLETED;
        return GERROR_NONE;
    }

    void open(std::string &output) override
    {
        if (wyse)
        {
            switch (wyse->personality)
            {
            case gks::Wy370Personality::Ansi: output.append("\x1b[?38h"); break;
            case gks::Wy370Personality::Ascii: output.append("\x1b->"); break;
            case gks::Wy370Personality::Tek: break;
            }
        }
        output.push_back(alphaMode);
        resetEnhancedVectorMode(output);
    }

    bool openPreserving(std::string &output) override
    {
        if (wyse && wyse->personality != gks::Wy370Personality::Tek)
        {
            return false;
        }
        open(output);
        return true;
    }

    void outputCompleted(bool written) override
    {
        vectorMode.outputCompleted(written);
        selectedColors.outputCompleted(written);
        alphaSize.outputCompleted(written);
        if (!written && continuousGin)
        {
            inquiriesOutstanding = false;
            needsGin = true;
        }
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (wyse)
        {
            colorSelectors[index] = gks::wyse::nearestSelector(color);
        }
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return supportsRequests(); }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (!gks::usesGraphicsCursor(prompt.function)
            && (wyse || prompt.function != GFN_REQUEST_VALUATOR))
        {
            output.push_back(alphaMode);
        }
        const Gfloat scale = isEnhanced() ? 4.0f : 1.0f;
        const Gpoint coordinateScale = wyse ? Gpoint{639.0f / 1023, 479.0f / 780}
            : Gpoint{scale, scale};
        gin.begin(prompt.function, coordinateScale, output, !wyse);
        previousEcho.clear();
        previousCursor = 0;
        if (wyse && prompt.echo == GECHO && !prompt.initialText.empty()
            && prompt.function == GFN_REQUEST_STRING)
        {
            echoInput(prompt.initialText, prompt.initialText.size(), output);
        }
        continuousGin = wyse && prompt.continuous && gks::usesGraphicsCursor(prompt.function);
        sampleGin = continuousGin && prompt.mode == GSAMPLE;
        needsGin = false;
        inquiriesOutstanding = false;
        const bool outlinedEcho = prompt.promptEchoType == 4 || prompt.promptEchoType == 5;
        echoGin = hasWriteThrough() && !prompt.continuous
                && prompt.function == GFN_REQUEST_LOCATOR && prompt.echo == GECHO
                && outlinedEcho && prompt.initialPosition && prompt.locatorEchoLine
            ? EchoGin::Armed : EchoGin::Inactive;
        storedEchoStyle = vectorMode.current().value_or(solidVectors);
        echoBufferedSize = 0;
        echoReportGap = false;
        optionalEot = false;
    }

    std::optional<int> inputReadTimeoutMilliseconds() const override
    {
        return echoGin == EchoGin::Inactive ? std::nullopt
            : std::optional<int>{echoReadMilliseconds};
    }

    void pollInputOnTimeout(std::string &output) override
    {
        if (echoGin == EchoGin::Armed && echoBufferedSize == 0)
        {
            output.append(ginEnquiry);
            echoGin = EchoGin::Enquired;
        }
        else if (echoGin == EchoGin::Enquired)
        {
            echoReportGap = echoBufferedSize == ginCoordinateBytes;
        }
        else if (echoGin == EchoGin::Sampled)
        {
            output.push_back(alphaMode);
            rearmEcho(output);
        }
    }

    bool pollsNativeEvents() const override { return continuousGin; }

    void pollInput(std::string &output) override
    {
        if (!continuousGin || gin.hasPendingTrigger())
        {
            return;
        }
        if (std::exchange(needsGin, false))
        {
            output.append("\x1b\x1a");
        }
        if (sampleGin && !inquiriesOutstanding)
        {
            output.append("\x1b\x05");
            inquiriesOutstanding = true;
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        if (echoGin != EchoGin::Inactive)
        {
            return decodeEchoInput(bytes);
        }
        if (inquiriesOutstanding && bytes.size() >= 4)
        {
            const std::optional<Gpoint> position =
                gin.decodePosition(std::string_view(bytes).substr(0, 4));
            if (position)
            {
                inquiriesOutstanding = false;
                bytes.erase(0, 4);
                return gks::InputEvent{gks::InputEventKind::Position, *position};
            }
        }
        return gin.decode(bytes, output);
    }

    void echoInput(std::string_view response, std::size_t cursor, std::string &output) override
    {
        if (!wyse || (previousEcho == response && previousCursor == cursor))
        {
            return;
        }
        if (previousEcho.empty())
        {
            output.push_back('\r');
        }
        output.append(previousCursor, '\b');
        output.append(response);
        const std::size_t end = std::max(response.size(), previousEcho.size());
        output.append(end - response.size(), ' ');
        output.append(end - cursor, '\b');
        previousEcho.assign(response);
        previousCursor = cursor;
    }

    void setInputEcho(GFunction request, const std::optional<gks::InputEcho> &frame,
        std::string &output) override
    {
        if (request != GFN_REQUEST_LOCATOR || echoGin != EchoGin::Sampled || !frame)
        {
            return;
        }

        // GIN ends on transmission. US clears the remaining bypass condition.
        output.push_back(alphaMode);
        for (const gks::EchoPath &path : frame->paths)
        {
            appendClippedEcho(path, frame->area, output);
        }
        rearmEcho(output);
    }

    void endInput(std::string &output) override
    {
        if (echoGin == EchoGin::Armed || echoGin == EchoGin::Enquired)
        {
            // CR cancels the crosshair and clears the beam and vector selector.
            output.push_back('\r');
            vectorMode = {};
        }
        output.push_back(alphaMode);
        if (std::exchange(echoGin, EchoGin::Inactive) != EchoGin::Inactive)
        {
            if (hasNativeLineStyles() || usedWriteThrough)
            {
                selectVectorMode(storedEchoStyle, output);
            }
        }
        else if (!wyse)
        {
            vectorMode = {};
        }
        sampleGin = false;
        continuousGin = false;
        inquiriesOutstanding = false;
        needsGin = false;
    }

    void resynchronize(std::string &output) override
    {
        // Allow for an interrupted escape sequence before selecting alpha mode.
        output.append(2, alphaMode);
        if (echoGin == EchoGin::Armed || echoGin == EchoGin::Enquired)
        {
            output.push_back('\r');
        }
        if (hasNativeLineStyles() || usedWriteThrough)
        {
            appendVectorMode(solidVectors, output);
        }
    }

    bool tryNativePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, const Glimit *clip, std::string &output) override
    {
        if ((!isEnhanced() && !wyse) || lineType != GLN_SOLID || (!wyse && colorIndex == 0)
            || vectorMode.current() == transientSolidVectors)
        {
            return false;
        }

        std::string packed;
        bool eligible = true;
        const gks::PolylineVisitor encodePath = [&](const std::vector<Gpoint> &path)
        {
            gks::forEachDevicePolyline(path, transform, [&](const std::vector<Gpoint> &devicePath)
            {
                eligible = eligible && appendIncrementalGraph(devicePath, packed);
            });
        };
        if (clip)
        {
            gks::forEachClippedPolyline(points, *clip, encodePath);
        }
        else
        {
            encodePath(points);
        }
        if (!eligible || packed.empty())
        {
            return false;
        }

        if (wyse)
        {
            selectColors(colorIndex, output);
        }
        if (hasNativeLineStyles())
        {
            selectVectorMode(solidVectors, output);
        }
        output.append(packed);
        return true;
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (wyse)
        {
            selectColors(colorIndex, output);
        }
        // A 4010 and the Whizzard emulation lack write-through.
        if (!wyse && colorIndex == 0 && !hasWriteThrough())
        {
            return;
        }
        if (hasNativeLineStyles())
        {
            if (vectorMode.current() != transientSolidVectors)
            {
                selectVectorMode(vectorStyle(lineType), output);
            }
            appendGraph(devicePoints, output);
            return;
        }
        gks::forEachDashedPolyline(devicePoints, lineType,
            [&](const std::vector<Gpoint> &run) { appendGraph(run, output); });
    }

    bool usesSoftwareLineWidths() const override { return wyse.has_value(); }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip,
            profile.raster, gks::wy370MaxLineWidth, [&](const gks::CellPixelRect &span) {
                selectColors(color, output);
                selectVectorMode(solidVectors, output);
                appendCellSpans(span, profile.raster.y - 1, output);
            });
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        [[maybe_unused]] const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        if (curve.identifier != GGDP_TEK4014_INTENSITY_POINT || wyse
            || !isEnhanced() || !hasNativeLineStyles())
        {
            return false;
        }
        if (!gks::gdpBoundsWithin(curve, transform.w)
            || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return true;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint point = gks::mapWorkstationPoint(curve.center, transform, scale);
        const Gipoint raster = rasterSize();
        if (point.x < 0 || point.y < 0 || point.x > raster.x - 1 || point.y > raster.y - 1)
        {
            return true;
        }

        selectVectorMode(solidVectors, output);
        output.push_back('\x1b');
        output.push_back(pointPlotMode);
        output.push_back(static_cast<char>(curve.intensityCode));
        appendAddress(point, output);
        // The intensity latch survives mode changes. Restore the HOME intensity
        // from the 4014/4015 service manual (13% beam time).
        constexpr char defaultIntensity = '_';
        if (curve.intensityCode != defaultIntensity)
        {
            output.push_back(defaultIntensity);
        }
        output.push_back(alphaMode);
        return true;
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT || (!wyse && colorIndex != 1))
        {
            return false;
        }

        if (wyse)
        {
            selectColors(colorIndex, output);
        }
        if (wyse || isEnhanced())
        {
            if (hasNativeLineStyles())
            {
                selectVectorMode(solidVectors, output);
            }
            appendPointPlot(deviceCenter, output, wysePointIntensity);
        }
        else
        {
            // The first address moves the dark beam. The second writes the dot.
            gks::TekCoordinateEncoder encoder(isEnhanced());
            beginGraph(deviceCenter, output, &encoder);
            appendAddress(deviceCenter, output, &encoder);
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }

        const Gipoint raster = rasterSize();
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const gks::MarkerPixelClip bounds = gks::markerPixelClip(
            transform, clip, scale, raster.x, raster.y);
        if (bounds.left > bounds.right || bounds.top > bounds.bottom)
        {
            return;
        }

        const int bottomRow = raster.y - 1;
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                const Gint color = array.colorAt(column, row);
                // The 4010 has no write-through beam mode.
                if (!wyse && color == 0 && !hasWriteThrough())
                {
                    continue;
                }
                const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                    array.cellRectangle(column, row), transform, scale, bottomRow, bounds);
                if (cell)
                {
                    if (wyse)
                    {
                        selectColors(color, output);
                    }
                    if (hasNativeLineStyles() && (color != 0 || wyse))
                    {
                        selectVectorMode(solidVectors, output);
                    }
                    beginVectors(color, output);
                    appendCellSpans(*cell, bottomRow, output);
                    endVectors(color, output);
                }
            }
        }
    }

    Gint realizeFillColor(Gint colorIndex) const override
    {
        return wyse || colorIndex <= 1 ? colorIndex : 1;
    }

    bool supportsVectorFill() const override { return true; }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<Wy370Label> label = wyse
            ? realizeWy370Label(text, transform, extent) : std::nullopt;
        if (!label)
        {
            return false;
        }
        if (output)
        {
            selectColors(text.colorIndex, *output);
            if (alphaSize.select(label->size))
            {
                output->push_back('\x1b');
                output->push_back(label->size);
            }
            beginGraph(label->origin, *output);
            output->push_back(alphaMode);
            output->append(text.string);
        }
        return true;
    }

    void beginVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && hasWriteThrough())
        {
            selectVectorMode(transientSolidVectors, output);
            usedWriteThrough = true;
        }
    }

    void endVectors(Gint colorIndex, std::string &output) override
    {
        if (colorIndex == 0 && hasWriteThrough())
        {
            selectVectorMode(solidVectors, output);
        }
    }

    void clear(std::string &output) override
    {
        if (wyse)
        {
            const std::optional<std::array<Gint, 2>> &selected = selectedColors.current();
            selectColorPair(selected ? (*selected)[0] : selector(1), output);
            output.append("\x1b\x0c");
            return;
        }
        output.append("\x1b\x0c");
        resetEnhancedVectorMode(output);
    }

    void close(std::string &output) override
    {
        output.push_back(alphaMode);
        if (wyse && wyse->personality != gks::Wy370Personality::Tek)
        {
            output.append("\x1b[?38l");
        }
    }

private:
    static bool samePoint(const Gpoint &first, const Gpoint &second)
    {
        return first.x == second.x && first.y == second.y;
    }

    void appendClippedEcho(const gks::EchoPath &path, const Glimit &area, std::string &output)
    {
        const auto draw = [&](const std::vector<Gpoint> &run) {
            std::vector<Gpoint> distinct = run;
            distinct.erase(std::unique(distinct.begin(), distinct.end(), samePoint), distinct.end());
            if (distinct.size() < 2)
            {
                return;
            }
            appendEchoVectors(distinct, path.line.type, output);
        };
        // The shared locator echo supplies an outline starting at the anchor.
        const std::vector<Gpoint> &points = path.points;
        if (points.size() == 5 && (points[0].x == points[2].x || points[0].y == points[2].y))
        {
            gks::forEachClippedPolyline({points[0], points[2]}, area, draw);
        }
        else
        {
            gks::forEachClippedPolyline(points, area, draw);
        }
    }

    void appendEchoVectors(const std::vector<Gpoint> &points, Gint lineType, std::string &output)
    {
        if (hasNativeLineStyles())
        {
            const char selector = static_cast<char>(
                vectorStyle(lineType) + (transientSolidVectors - solidVectors));
            selectVectorMode(selector, output);
            usedWriteThrough = true;
            appendGraph(points, output);
            return;
        }

        gks::forEachDashedPolyline(points, lineType, [&](const std::vector<Gpoint> &dash) {
            beginVectors(0, output);
            appendGraph(dash, output);
        });
    }

    void rearmEcho(std::string &output)
    {
        output.append(ginArm);
        echoGin = EchoGin::Armed;
        echoBufferedSize = 0;
        echoReportGap = false;
    }

    std::optional<gks::InputEvent> decodeEchoInput(std::string &bytes)
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (echoGin == EchoGin::TriggerReady)
        {
            echoGin = EchoGin::Finished;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (!bytes.empty() && std::exchange(optionalEot, false) && bytes.front() == '\x04')
        {
            bytes.erase(0, 1);
        }
        echoBufferedSize = bytes.size();
        if (bytes.empty())
        {
            return std::nullopt;
        }
        if (bytes.front() == '\x03' || bytes.front() == '\x1b')
        {
            return gks::decodeTerminalKey(bytes);
        }

        const std::string_view report{bytes};
        const bool canBeSample = echoGin == EchoGin::Enquired
            && report.size() >= ginCoordinateBytes
            && gin.decodePosition(report.substr(0, ginCoordinateBytes)).has_value();
        if (canBeSample && report.size() == ginCoordinateBytes && !echoReportGap)
        {
            // A four-byte fragment can also be a printable key and three address bytes.
            return std::nullopt;
        }
        const bool sample = canBeSample && (report.size() == ginCoordinateBytes
            || !gks::TekGin::isCoordinateGroup(report[ginCoordinateBytes]));
        const std::size_t keyBytes = sample ? 0 : 1;
        const std::size_t payload = keyBytes + ginCoordinateBytes;
        const std::string_view suffix = gin.suffix();
        if (report.size() < payload + suffix.size())
        {
            return std::nullopt;
        }
        const std::optional<Gpoint> point = gin.decodePosition(
            report.substr(keyBytes, ginCoordinateBytes));
        if (!point || report.substr(payload, suffix.size()) != suffix)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }

        bytes.erase(0, echoReportSize(report, payload + suffix.size()));
        echoGin = sample ? EchoGin::Sampled : EchoGin::TriggerReady;
        return InputEvent{InputEventKind::Position, *point};
    }

    std::size_t echoReportSize(std::string_view report, std::size_t size)
    {
        if (!gin.hasOptionalTerminator() || size == report.size() || report[size] != '\r')
        {
            return size;
        }
        ++size;
        optionalEot = size == report.size();
        return !optionalEot && report[size] == '\x04' ? size + 1 : size;
    }

    Gint selector(Gint index) const
    {
        const auto selected = colorSelectors.find(index);
        return selected == colorSelectors.end() ? gks::wyse::defaultSelector(index) : selected->second;
    }

    void selectColors(Gint foreground, std::string &output) const
    {
        selectColorPair(selector(foreground), output);
    }

    void selectColorPair(Gint foreground, std::string &output) const
    {
        if (continuousGin && !needsGin)
        {
            output.push_back(alphaMode);
            needsGin = true;
        }
        const std::array<Gint, 2> desired{foreground, selector(0)};
        if (selectedColors.select(desired))
        {
            output.append("\x1b[");
            output.append(std::to_string(desired[0]));
            output.push_back(';');
            output.append(std::to_string(desired[1]));
            output.push_back('x');
        }
    }

    bool isEnhanced() const { return profile.extraBits; }
    bool hasNativeLineStyles() const { return profile.nativeLineStyles; }
    bool hasWriteThrough() const { return profile.writeThrough; }

    void resetEnhancedVectorMode(std::string &output)
    {
        if (hasNativeLineStyles())
        {
            appendVectorMode(solidVectors, output);
        }
    }

    void selectVectorMode(char mode, std::string &output)
    {
        if (vectorMode.current() != mode)
        {
            appendVectorMode(mode, output);
        }
    }

    void appendVectorMode(char mode, std::string &output)
    {
        output.push_back('\x1b');
        output.push_back(mode);
        vectorMode.select(mode);
    }

    Gipoint rasterSize() const { return profile.raster; }

    static int wireCoordinate(Gfloat point, Gint pixels, Gint maximum)
    {
        const Gfloat lastPixel = static_cast<Gfloat>(pixels - 1);
        const Gfloat bounded = std::clamp(point, 0.0f, lastPixel);
        return static_cast<int>(std::lround(lastPixel == maximum
            ? bounded : bounded * maximum / lastPixel));
    }

    Gipoint wirePoint(const Gpoint &point) const
    {
        return {wireCoordinate(point.x, profile.raster.x, profile.wireMaximum.x),
            wireCoordinate(point.y, profile.raster.y, profile.wireMaximum.y)};
    }

    void appendAddress(const Gpoint &point, std::string &output,
        gks::TekCoordinateEncoder *encoder = nullptr) const
    {
        const Gipoint address = wirePoint(point);
        if (encoder)
        {
            encoder->append(address.x, address.y, output);
        }
        else
        {
            gks::appendTekCoordinate(address.x, address.y, isEnhanced(), wyse && wyse->escapeDel, output);
        }
    }

    void appendCellSpans(const gks::CellPixelRect &cell, int bottomRow,
        std::string &output) const
    {
        for (int row = cell.top; row < cell.bottom; ++row)
        {
            const Gfloat y = static_cast<Gfloat>(bottomRow - row);
            const Gpoint first{static_cast<Gfloat>(cell.left), y};
            if (wyse && cell.right == cell.left + 1)
            {
                appendPointPlot(first, output);
            }
            else
            {
                beginGraph(first, output);
                appendAddress({static_cast<Gfloat>(cell.right - 1), y}, output);
            }
        }
    }

    void appendPointPlot(const Gpoint &point, std::string &output, char intensity = '\0') const
    {
        if (intensity)
        {
            output.push_back('\x1b');
        }
        output.push_back(pointPlotMode);
        if (intensity)
        {
            output.push_back(intensity);
        }
        appendAddress(point, output);
        output.push_back(alphaMode);
    }

    void beginGraph(const Gpoint &point, std::string &output,
        gks::TekCoordinateEncoder *encoder = nullptr) const
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        appendAddress(point, output, encoder);
    }

    bool appendIncrementalGraph(const std::vector<Gpoint> &points, std::string &output) const
    {
        if (points.size() < 3)
        {
            return false;
        }

        Gipoint previous = wirePoint(points[1]);
        const Gipoint start = wirePoint(points[0]);
        if (previous.x == start.x && previous.y == start.y)
        {
            return false;
        }

        // Keep the initial dark move and first vector absolute. The first
        // incremental point is one step beyond that already-drawn vector.
        constexpr char directions[3][3]{{'J', 'H', 'I'}, {'B', 0, 'A'}, {'F', 'D', 'E'}};
        gks::TekCoordinateEncoder encoder(isEnhanced(), wyse && wyse->escapeDel);
        std::string graph;
        beginGraph(points[0], graph, &encoder);
        appendAddress(points[1], graph, &encoder);
        const std::size_t prefixBytes = graph.size();
        for (std::size_t i = 2; i < points.size(); ++i)
        {
            appendAddress(points[i], graph, &encoder);
        }
        const std::size_t absoluteBytes = graph.size() - prefixBytes;
        std::string steps{incrementalPlotMode, 'P'};
        for (std::size_t i = 2; i < points.size(); ++i)
        {
            const Gipoint next = wirePoint(points[i]);
            const Gint dx = next.x - previous.x;
            const Gint dy = next.y - previous.y;
            if (dx && dy && (wyse || std::abs(dx) != std::abs(dy)))
            {
                return false;
            }

            const std::size_t count = std::max(std::abs(dx), std::abs(dy));
            if (count == 0 || steps.size() + count + 1 >= absoluteBytes)
            {
                return false;
            }
            const Gint xDirection = 1 + (dx > 0) - (dx < 0);
            const Gint yDirection = 1 + (dy > 0) - (dy < 0);
            steps.append(count, directions[yDirection][xDirection]);
            previous = next;
        }

        output.append(graph, 0, prefixBytes);
        output.append(steps);
        output.push_back(alphaMode);
        return true;
    }

    void appendGraph(const std::vector<Gpoint> &points, std::string &output) const
    {
        gks::TekCoordinateEncoder encoder(isEnhanced(), wyse && wyse->escapeDel);
        beginGraph(points.front(), output, &encoder);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendAddress(points[i], output, &encoder);
        }
    }

    gks::TekGin gin;
    const gks::tek::Profile profile;
    const std::optional<Gwstype> storageType;
    std::optional<gks::Wy370Options> wyse;
    char wysePointIntensity = '\0';
    gks::TerminalAttribute<char> vectorMode;
    std::map<Gint, Gint> colorSelectors;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> selectedColors;
    mutable gks::TerminalAttribute<char> alphaSize;
    mutable bool needsGin = false;
    bool sampleGin = false;
    bool continuousGin = false;
    bool inquiriesOutstanding = false;
    EchoGin echoGin = EchoGin::Inactive;
    char storedEchoStyle = solidVectors;
    std::size_t echoBufferedSize = 0;
    bool echoReportGap = false;
    bool optionalEot = false;
    gks::TekGinTerminator statusTerminator;
    StorageCopier copier;
    std::string previousEcho;
    std::size_t previousCursor = 0;
    bool usedWriteThrough = false;
};
} // namespace

gks::FillFacilities gks::tek4014FillFacilities()
{
    static constexpr Gflinter interiors[]{GHOLLOW, GSOLID, GHATCH};
    static Gint hatches[]{-1, -2, -3, -4, -5, -6, -7, -8, -9, -10, -11, -12};
    return {3, interiors, {12, hatches}, 5};
}

static std::unique_ptr<gks::Workstation> openTekStorageWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, gks::TekGinTerminator terminator,
    gks::TerminalOpenMode mode, bool copier = false);

static std::unique_ptr<gks::Workstation> openTek4014WithMode(
    const Gconn *connection, Gwstype type, gks::TerminalOpenMode mode)
{
    gks::TekGinTerminator terminator = gks::TekGinTerminator::Optional;
    const bool copier = connection && std::string_view(connection).substr(0, 7) == "copier:";
    if (copier)
    {
        connection += 7;
    }
    const std::string_view address = connection ? connection : "";
    if (address.substr(0, 3) == "cr:")
    {
        connection += 3;
        terminator = gks::TekGinTerminator::Cr;
    }
    else if (address.substr(0, 6) == "creot:")
    {
        connection += 6;
        terminator = gks::TekGinTerminator::CrEot;
    }
    else if (address.substr(0, 14) == "no-terminator:")
    {
        connection += 14;
        terminator = gks::TekGinTerminator::None;
    }
    return openTekStorageWithMode(gks::openTerminalByteStream(connection), type, terminator, mode, copier);
}

std::unique_ptr<gks::Workstation> gks::openTek4010(const Gconn *connection)
{
    return openTek4014WithMode(connection, GWSTYPE_TEK4010, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithMode(connection, GWSTYPE_TEK4014, TerminalOpenMode::Standard);
}

std::unique_ptr<gks::Workstation> gks::openTek4014Enhanced(const Gconn *connection)
{
    return openTek4014WithMode(connection, GWSTYPE_TEK4014_ENHANCED, TerminalOpenMode::Standard);
}

static std::unique_ptr<gks::Workstation> openWhizzardEmulation(const Gconn *connection, Gwstype type,
    gks::TerminalOpenMode mode = gks::TerminalOpenMode::Standard)
{
    gks::TekGinTerminator terminator = gks::TekGinTerminator::None;
    if (connection && std::string_view(connection).substr(0, 6) == "eotcr:")
    {
        connection += 6;
        terminator = gks::TekGinTerminator::EotCr;
    }
    else if (connection && std::string_view(connection).substr(0, 3) == "cr:")
    {
        connection += 3;
        terminator = gks::TekGinTerminator::Cr;
    }
    return openTekStorageWithMode(gks::openTerminalByteStream(connection), type, terminator, mode);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTek4014(const Gconn *connection)
{
    return openWhizzardEmulation(connection, GWSTYPE_WHIZZARD1645_TEK4014);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTek4014Enhanced(const Gconn *connection)
{
    return openWhizzardEmulation(connection, GWSTYPE_WHIZZARD1645_TEK4014_ENHANCED);
}

static std::unique_ptr<gks::Workstation> openTekStorageWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, gks::TekGinTerminator terminator,
    gks::TerminalOpenMode mode, bool copier)
{
    const StorageCopier route = !copier ? StorageCopier::Absent
        : type == GWSTYPE_TEK4010 ? StorageCopier::Submission : StorageCopier::Completion;
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<TekStorageProtocol>(gks::tek::storageProfile(type), terminator,
            std::nullopt, route, type),
        std::nullopt, mode);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTekPreserving(const Gconn *connection, Gwstype type)
{
    return openWhizzardEmulation(connection, type, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openTekStoragePreserving(const Gconn *connection, Gwstype type)
{
    return openTek4014WithMode(connection, type, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, TekGinTerminator terminator, bool copier)
{
    return openTekStorageWithMode(std::move(sink), type, terminator, TerminalOpenMode::Standard, copier);
}

namespace gks
{
static std::unique_ptr<Workstation> openWy370WithMode(
    std::unique_ptr<TerminalByteSink> sink, Wy370Options options, TerminalOpenMode mode)
{
    const tek::Profile profile = wy370Profile(options.twelveBit);
    return openCharacterTerminal(std::move(sink),
        std::make_unique<TekStorageProtocol>(profile, options.terminator, options),
        profile.raster, mode);
}

static std::unique_ptr<Workstation> openWy370WithMode(
    const Gconn *connection, TerminalOpenMode mode)
{
    Wy370Options options;
    while (connection)
    {
        const std::string_view remaining(connection);
        if (remaining.substr(0, 6) == "tek12:")
        {
            options.twelveBit = true;
            connection += 6;
        }
        else if (remaining.substr(0, 11) == "escape-del:")
        {
            options.escapeDel = true;
            connection += 11;
        }
        else if (remaining.substr(0, 6) == "eotcr:")
        {
            options.terminator = TekGinTerminator::EotCr;
            connection += 6;
        }
        else if (remaining.substr(0, 3) == "cr:")
        {
            options.terminator = TekGinTerminator::Cr;
            connection += 3;
        }
        else if (remaining.substr(0, 5) == "ansi:")
        {
            options.personality = Wy370Personality::Ansi;
            connection += 5;
        }
        else if (remaining.substr(0, 6) == "ascii:")
        {
            options.personality = Wy370Personality::Ascii;
            connection += 6;
        }
        else
        {
            break;
        }
    }
    if (mode == TerminalOpenMode::PreservePicture && options.personality != Wy370Personality::Tek)
    {
        return nullptr;
    }
    return openWy370WithMode(openTerminalByteStream(connection), options, mode);
}

GError setWy370PointIntensity(Workstation &workstation, const Gwy370pointintensity &request)
{
    TekStorageProtocol *protocol = dynamic_cast<TekStorageProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? protocol->setPointIntensity(request) : GERROR_ESCAPE_NOT_SUPPORTED;
}

std::unique_ptr<Workstation> openWy370(const Gconn *connection)
{
    return openWy370WithMode(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<Workstation> openWy370Preserving(const Gconn *connection)
{
    return openWy370WithMode(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<Workstation> openWy370WithSink(
    std::unique_ptr<TerminalByteSink> sink, Wy370Options options)
{
    return openWy370WithMode(std::move(sink), options, TerminalOpenMode::Standard);
}
} // namespace gks
