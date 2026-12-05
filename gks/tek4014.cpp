#include <gks/character_terminal.h>
#include <gks/polyline.h>
#include <gks/raster_cell.h>
#include <gks/tek4014.h>
#include <gks/tek_profile.h>
#include <gks/terminal_stroke.h>
#include <gks/wy370.h>
#include <gks/wy370_palette.h>

#include <map>
#include <gks/tek_gin.h>

#include <gks/tek_coordinates.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr char graphMode = '\x1d';
constexpr char pointPlotMode = '\x1c';
constexpr char alphaMode = '\x1f';
constexpr char solidVectors = '`';
constexpr char transientSolidVectors = 'p';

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

class TekStorageProtocol : public gks::TerminalProtocol
{
public:
    TekStorageProtocol(gks::tek::Profile profile, gks::TekGinTerminator terminator,
        std::optional<gks::Wy370Options> wyse = std::nullopt)
        : gin(terminator, wyse.has_value()), profile(profile), wyse(wyse) {}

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

    void endInput(std::string &output) override
    {
        output.push_back(alphaMode);
        if (!wyse)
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
        if (hasNativeLineStyles() || usedWriteThrough)
        {
            appendVectorMode(solidVectors, output);
        }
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
            appendPointPlot(deviceCenter, output);
        }
        else
        {
            // The first address moves the dark beam. The second writes the dot.
            beginGraph(deviceCenter, output);
            appendAddress(deviceCenter, output);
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

    void appendAddress(const Gpoint &point, std::string &output) const
    {
        const bool enhanced = isEnhanced();
        const int x = wireCoordinate(point.x, profile.raster.x, profile.wireMaximum.x);
        const int y = wireCoordinate(point.y, profile.raster.y, profile.wireMaximum.y);

        gks::appendTekCoordinate(x, y, enhanced, wyse && wyse->escapeDel, output);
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

    void appendPointPlot(const Gpoint &point, std::string &output) const
    {
        output.push_back(pointPlotMode);
        appendAddress(point, output);
        output.push_back(alphaMode);
    }

    void beginGraph(const Gpoint &point, std::string &output) const
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        appendAddress(point, output);
    }

    void appendGraph(const std::vector<Gpoint> &points, std::string &output) const
    {
        beginGraph(points.front(), output);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendAddress(points[i], output);
        }
    }

    gks::TekGin gin;
    const gks::tek::Profile profile;
    std::optional<gks::Wy370Options> wyse;
    gks::TerminalAttribute<char> vectorMode;
    std::map<Gint, Gint> colorSelectors;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> selectedColors;
    mutable gks::TerminalAttribute<char> alphaSize;
    mutable bool needsGin = false;
    bool sampleGin = false;
    bool continuousGin = false;
    bool inquiriesOutstanding = false;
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

std::unique_ptr<gks::Workstation> gks::openTek4010(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection), GWSTYPE_TEK4010);
}

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4014Enhanced(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection), GWSTYPE_TEK4014_ENHANCED);
}

static std::unique_ptr<gks::Workstation> openTekStorageWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, gks::TekGinTerminator terminator,
    gks::TerminalOpenMode mode);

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
    gks::TerminalOpenMode mode)
{
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<TekStorageProtocol>(gks::tek::storageProfile(type), terminator),
        std::nullopt, mode);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardTekPreserving(const Gconn *connection, Gwstype type)
{
    return openWhizzardEmulation(connection, type, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openTekStoragePreserving(const Gconn *connection, Gwstype type)
{
    return openTekStorageWithMode(openTerminalByteStream(connection), type,
        TekGinTerminator::Optional, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, Gwstype type, TekGinTerminator terminator)
{
    return openTekStorageWithMode(std::move(sink), type, terminator, TerminalOpenMode::Standard);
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
