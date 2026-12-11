#include <gks/hpgl.h>
#include <gks/segment_motion.h>
#include <gks/terminal_escapes.h>
#include <gks/terminal_control.h>
#include <gks/gdp.h>
#include <gks/stroke_text.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_sheet.h>
#include <gks/plotter_raster.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>

#include <thread>
#include <utility>

namespace
{
bool inside(Gpoint point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

void appendDecimal(Gfloat value, std::string &output)
{
    char digits[32]{};
    const std::to_chars_result result =
        std::to_chars(digits, digits + sizeof(digits), value, std::chars_format::fixed, 4);
    output.append(digits, result.ptr);
}

struct HpglLabel
{
    Gpoint origin;
    std::array<Gint, 2> size;
    std::array<Gint, 2> direction;
    Gint slant;
    Gint characterSet;
};

std::optional<std::array<Gint, 2>> labelDirectionFor(const gks::Text &text, bool classic)
{
    if (text.base.y == 0 && text.base.x > 0 && (classic || text.up.x == 0) && text.up.y > 0)
    {
        return std::array<Gint, 2>{1, 0};
    }
    if (text.base.y == 0 && text.base.x < 0 && (classic || text.up.x == 0) && text.up.y < 0)
    {
        return std::array<Gint, 2>{-1, 0};
    }
    if (text.base.x == 0 && (classic || text.up.y == 0))
    {
        if (text.base.y > 0 && text.up.x < 0)
        {
            return std::array<Gint, 2>{0, 1};
        }
        if (text.base.y < 0 && text.up.x > 0)
        {
            return std::array<Gint, 2>{0, -1};
        }
    }
    return std::nullopt;
}

std::optional<HpglLabel> realizeLabel(const gks::Text &text, const Gtran &transform,
    Gipoint plotter, bool classic, Gextent &extent)
{
    const Gfloat scale = gks::workstationScale(transform);
    const bool german = classic && text.font.font == GTX_HPGL_GERMAN;
    if (!(scale > 0) || (text.font.font != 1 && !german)
        || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.alignment.ver != GAV_BOTTOM || !(text.expansion > 0)
        || (!classic && text.expansion != 1) || text.spacing != 0
        || text.string.empty() || text.string.size() > 128
        || !std::all_of(text.string.begin(), text.string.end(),
            [](char value) { return value >= ' ' && value <= '~'; }))
    {
        return std::nullopt;
    }
    const std::optional<std::array<Gint, 2>> direction = labelDirectionFor(text, classic);
    if (!direction)
    {
        return std::nullopt;
    }
    const auto [dx, dy] = *direction;
    const Gfloat height = (dx * text.up.y - dy * text.up.x) * scale;
    const Gfloat width = height * 0.6f * text.expansion;
    const Gfloat slant = (dx * text.up.x + dy * text.up.y) * scale / height;
    if (!(height >= 2 && height < 32000 && width >= 1 && width < 32000 && std::abs(slant) <= 1))
    {
        return std::nullopt;
    }
    const Gint encodedSlope = std::lround(slant * 10000);
    const Gfloat slope = encodedSlope / 10000.0f;
    const Gint characterWidth = std::lround(width);
    const Gint characterHeight = std::lround(height);
    const Gfloat advance = text.string.size() * characterWidth * 1.5f;
    const Gfloat aligned = text.alignment.hor == GAH_CENTER ? advance / 2
        : (text.alignment.hor == GAH_RIGHT ? advance : 0);
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{std::round(anchor.x - aligned * dx), std::round(anchor.y - aligned * dy)};
    const Glimit paper{0, plotter.x - 1.0f, 0, plotter.y - 1.0f};
    const auto at = [&](Gfloat along, Gfloat above) -> Gpoint {
        along += slope * above;
        return {origin.x + along * dx - above * dy, origin.y + along * dy + above * dx};
    };
    const auto world = [&](Gpoint point) -> Gpoint {
        return {transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };

    const std::array<Gpoint, 4> device{origin, at(advance, 0),
        at(advance, static_cast<Gfloat>(characterHeight)), at(0, static_cast<Gfloat>(characterHeight))};
    std::array<Gpoint, 4> corners{};
    for (std::size_t index = 0; index < corners.size(); ++index)
    {
        corners[index] = world(device[index]);
        if (!inside(device[index], paper) || !inside(corners[index], transform.w)
            || (text.clip && !inside(corners[index], *text.clip)))
        {
            return std::nullopt;
        }
    }
    extent = {corners[1], corners[0], corners[1], corners[2], corners[3]};
    return HpglLabel{origin, {characterWidth, characterHeight}, *direction, encodedSlope, german ? 3 : 0};
}

Gint closestPen(const Gcobundl &color)
{
    return gks::nearestPlotterInk(color, gks::hpglColors);
}

using HpglClock = std::chrono::steady_clock;

std::optional<std::string> readHpglReply(gks::TerminalByteSink &sink, HpglClock::time_point deadline,
    std::size_t limit)
{
    std::string reply;
    while (HpglClock::now() < deadline)
    {
        char value = 0;
        const gks::TerminalReadResult result = sink.readSome(&value, 1);
        if (result.status == gks::TerminalReadStatus::Timeout)
        {
            continue;
        }
        if (result.status != gks::TerminalReadStatus::Data || result.count != 1)
        {
            return std::nullopt;
        }
        if (value == '\r')
        {
            return reply;
        }
        if (reply.size() == limit)
        {
            return std::nullopt;
        }
        reply.push_back(value);
    }
    return std::nullopt;
}

// ESC . B reports free space on the RS-232 transport, outside HP-GL.
class BufferedHpglSink : public gks::TerminalByteSink
{
public:
    explicit BufferedHpglSink(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink)) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (credit == 0 && !waitForCredit())
        {
            return {0, true};
        }
        const std::size_t count = std::min(credit, bytes.size());
        const gks::TerminalWriteResult result = sink->writeSome(bytes.substr(0, count));
        if (result.count > count)
        {
            return {0, true};
        }
        credit -= result.count;
        return result;
    }

private:
    using Clock = std::chrono::steady_clock;

    bool waitForCredit()
    {
        const Clock::time_point deadline = Clock::now() + std::chrono::seconds(3);
        while (Clock::now() < deadline)
        {
            if (!gks::writeTerminalBytes(*sink, "\x1b.B"))
            {
                return false;
            }
            const std::optional<std::string> reply = readHpglReply(*sink, deadline, 4);
            const std::optional<std::size_t> available =
                reply ? gks::parseHpglCredit(*reply, 1024) : std::nullopt;
            if (!available)
            {
                return false;
            }
            if (*available != 0)
            {
                credit = *available;
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::size_t credit = 0;
};

std::optional<gks::HpglPaper> consumePaper(std::string_view &address)
{
    using gks::HpglPaper;
    constexpr std::string_view prefix = "paper=";
    if (address.substr(0, prefix.size()) != prefix)
    {
        return HpglPaper::A;
    }
    const std::size_t separator = address.find(':');
    if (separator == std::string_view::npos)
    {
        return std::nullopt;
    }
    const std::string_view name = address.substr(prefix.size(), separator - prefix.size());
    address.remove_prefix(separator + 1);
    if (name == "A") { return HpglPaper::A; }
    if (name == "A4") { return HpglPaper::A4; }
    if (name == "B") { return HpglPaper::B; }
    if (name == "A3") { return HpglPaper::A3; }
    return std::nullopt;
}

bool ibm7371AcceptsPaper(gks::HpglPaper paper)
{
    return paper == gks::HpglPaper::A || paper == gks::HpglPaper::A4;
}

bool consumePrefix(std::string_view &address, std::string_view prefix)
{
    if (address.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    address.remove_prefix(prefix.size());
    return true;
}

std::optional<Gcobundl> consumeSecondInk(std::string_view &address)
{
    if (!consumePrefix(address, "ink="))
    {
        return gks::ibm7371Inks[2];
    }
    return gks::consumePlotterInk(address, ':');
}

bool consumeSixPens(std::string_view &address, gks::Ibm7372Options &options)
{
    if (!consumePrefix(address, "pens="))
    {
        return true;
    }
    for (std::size_t station = 1; station < options.inks.size(); ++station)
    {
        const char separator = station + 1 == options.inks.size() ? ':' : ',';
        const std::optional<Gcobundl> ink = gks::consumePlotterInk(address, separator);
        if (!ink)
        {
            return false;
        }
        options.inks[station] = *ink;
    }
    return true;
}

enum class HpglModel { Classic, Ibm7371, Ibm7372 };

struct HpglOptions
{
    bool locator = false;
    std::chrono::milliseconds locatorTimeout{30000};
    bool penExchange = false;
    std::array<Gcobundl, gks::hpglColors.size()> inks = gks::hpglColors;
    bool circularGdps = false;
    bool packedPolylines = false;
};

std::optional<Gpoint> parseHpglLocatorPoint(std::string_view reply, Gipoint size)
{
    const std::size_t xEnd = reply.find(',');
    if (xEnd == std::string_view::npos)
    {
        return std::nullopt;
    }
    const std::optional<std::size_t> x = gks::parseHpglCredit(reply.substr(0, xEnd), size.x - 1);
    reply.remove_prefix(xEnd + 1);
    const std::size_t yEnd = reply.find(',');
    if (yEnd == std::string_view::npos)
    {
        return std::nullopt;
    }
    const std::optional<std::size_t> y = gks::parseHpglCredit(reply.substr(0, yEnd), size.y - 1);
    reply.remove_prefix(yEnd + 1);
    if (!x || !y || (reply != "0" && reply != "1"))
    {
        return std::nullopt;
    }
    return Gpoint{static_cast<Gfloat>(*x), static_cast<Gfloat>(*y)};
}

enum class LocatorPhase { Idle, Status, Point, Trigger, Done };

class HpglProtocol : public gks::TerminalProtocol, public gks::SegmentMotionDevice
{
public:
    HpglProtocol(Gipoint size, bool automaticFeed, HpglModel model,
        const HpglOptions &options = {})
        : size(size), automaticFeed(automaticFeed), model(model), locatorEnabled(options.locator),
          locatorTimeout(options.locatorTimeout), penExchangeEnabled(options.penExchange),
          installedInks(options.inks), requestedInks(options.inks), circularGdps(options.circularGdps),
          packedPolylines(options.packedPolylines)
    {
    }

    void open(std::string &output) override
    {
        output.append("IN;PU;PA;");
        activeVelocity = {};
        activeVelocity.select(0);
        appendVelocity(output);
        linePattern.select(0);
        labelSlant.select(0);
        labelSet.select(0);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (model != HpglModel::Classic)
        {
            const Glimit bounds{0, size.x - 1.0f, 0, size.y - 1.0f};
            gks::forEachClippedPolyline(devicePoints, bounds, [&](const std::vector<Gpoint> &path) {
                emitPolyline(path, lineType, colorIndex, output);
            });
            return;
        }
        emitPolyline(devicePoints, lineType, colorIndex, output);
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && static_cast<std::size_t>(index) < colorCount())
        {
            requestedInks[index] = color;
            inkSlots[index] = gks::nearestPlotterInk(color, installedInks, colorCount());
        }
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        if (!circularGdps || curve.identifier != GGDP_ARC || stroke.type != GLN_SOLID
            || stroke.width != 1)
        {
            return false;
        }
        const std::optional<HpglCircle> circle = qualifyCircle(curve, transform, clip);
        if (!circle)
        {
            return false;
        }

        const Gpoint start = roundedPoint(gks::mapWorkstationPoint(curve.start, transform, circle->scale));
        const Gpoint end = gks::mapWorkstationPoint(curve.end, transform, circle->scale);
        const Gint sweep = static_cast<Gint>(std::lround(circle->angles.sweep * degreesPerRadian));
        const double angle = sweep / degreesPerRadian;
        const double dx = start.x - circle->center.x;
        const double dy = start.y - circle->center.y;
        const double x = circle->center.x + dx * std::cos(angle) - dy * std::sin(angle);
        const double y = circle->center.y + dx * std::sin(angle) + dy * std::cos(angle);
        const std::optional<Gint> chord = chordAngle(std::hypot(dx, dy), sweep);
        if (!sweep || !chord || std::hypot(x - end.x, y - end.y) > 1
            || !fitsCircle(circle->bounds, circle->center, std::hypot(dx, dy)))
        {
            return false;
        }
        if (preparePen(stroke.color, output))
        {
            selectPattern(GLN_SOLID, output);
            movePen(start, output);
            output.append("PD;AA");
            appendPoint(circle->center, output);
            output.append("," + std::to_string(sweep) + "," + std::to_string(*chord) + ";PU;");
            penPosition = {};
        }
        return true;
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area, std::string &output) override
    {
        const bool circleGdp = curve.identifier == GGDP_CIRCLE && area.interior == GHOLLOW;
        const bool wedge = model == HpglModel::Classic && curve.identifier == GGDP_SECTOR
            && (area.interior == GHOLLOW || area.interior == GSOLID);
        if (!circularGdps || (!circleGdp && !wedge))
        {
            return false;
        }
        const std::optional<HpglCircle> circle = qualifyCircle(curve, transform,
            area.clip ? &*area.clip : nullptr);
        if (!circle)
        {
            return false;
        }

        const double radius = std::round(circle->angles.radiusX * circle->scale);
        const Gint sweep = wedge ? static_cast<Gint>(std::lround(circle->angles.sweep * degreesPerRadian)) : 360;
        const std::optional<Gint> chord = chordAngle(radius, sweep);
        if (!chord || !fitsCircle(circle->bounds, circle->center, radius))
        {
            return false;
        }
        const Gint start = static_cast<Gint>(std::lround(circle->angles.start * degreesPerRadian));
        if (wedge && (std::abs(sweep) > 90 * *chord
                || !matchesWedgeEdge(curve.start, transform, *circle, radius, start)
                || !matchesWedgeEdge(curve.end, transform, *circle, radius, start + sweep)))
        {
            return false;
        }
        if (preparePen(area.colorIndex, output))
        {
            selectPattern(GLN_SOLID, output);
            if (area.interior == GSOLID)
            {
                selectSolidFill(output);
            }
            movePen(circle->center, output);
            output.append(circleGdp ? "CI" : area.interior == GHOLLOW ? "EW" : "WG");
            output.append(std::to_string(static_cast<Gint>(radius))).push_back(',');
            if (wedge)
            {
                output.append(std::to_string(start) + "," + std::to_string(sweep) + ",");
            }
            output.append(std::to_string(*chord)).push_back(';');
        }
        return true;
    }

    bool drawMarker(const Gpoint &point, Gint marker, Gint color, std::string &output) override
    {
        return drawScaledMarker(point, marker, color, gks::nominalMarkerRadius, output);
    }

    bool drawScaledMarker(const Gpoint &point, Gint marker, Gint color, Gfloat radius,
        std::string &output) override
    {
        const bool symbol = model != HpglModel::Classic && marker == GMK_PLUS;
        if (!symbol && marker != GMK_DOT && marker != GMK_CIRCLE)
        {
            return false;
        }
        const Gfloat extent = marker == GMK_DOT ? 0.0f : radius;
        const Glimit paper{0, size.x - 1.0f, 0, size.y - 1.0f};
        if ((symbol && !(radius >= 1 && radius <= gks::maxMarkerRadius))
            || (model != HpglModel::Classic
                && (!inside({point.x - extent, point.y - extent}, paper)
                    || !inside({point.x + extent, point.y + extent}, paper))))
        {
            return false;
        }
        if (!preparePen(color, output))
        {
            return true;
        }
        selectPattern(GLN_SOLID, output);
        if (symbol)
        {
            const Gint diameter = std::lround(2 * radius);
            selectLabelDirection({1, 0}, output);
            selectLabelSize({diameter, diameter}, output);
            output.append("SM+;PA");
            appendPoint(point, output);
            output.append(";SM;");
            penPosition.select(encodedPoint(point));
            return true;
        }
        movePen(point, output);
        if (marker == GMK_DOT)
        {
            output.append("PD;PU;");
        }
        else
        {
            output.append("CI").append(std::to_string(std::lround(radius))).push_back(';');
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<HpglLabel> label = realizeLabel(text, transform, size,
            model == HpglModel::Classic, extent);
        if (!label)
        {
            return false;
        }
        if (output && preparePen(text.colorIndex, *output))
        {
            selectLabelDirection(label->direction, *output);
            selectLabelSize(label->size, *output);
            if (labelSlant.select(label->slant))
            {
                output->append("SL");
                appendDecimal(label->slant / 10000.0f, *output);
                output->push_back(';');
            }
            if (labelSet.select(label->characterSet))
            {
                output->append("CS").append(std::to_string(label->characterSet)).push_back(';');
            }
            movePen(label->origin, *output);
            output->append("LB").append(text.string).push_back('\x03');
            output->append("PU;");
            penPosition = {};
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        if (area.colorIndex <= 0)
        {
            return true;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return true;
        }
        if (model == HpglModel::Classic && gks::isAxisAlignedRectangle(area.points)
            && std::all_of(area.points.begin(), area.points.end(), [&](Gpoint point) {
                return inside(point, transform.w) && (!area.clip || inside(point, *area.clip));
            }))
        {
            shadeRectangle(area, transform, scale, output);
            return true;
        }
        gks::forEachPlotterFillSpan(area, transform, gks::hpglNibUnits,
            [&](const std::vector<Gpoint> &span) { polyline(span, GLN_SOLID, area.colorIndex, output, 1); });
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::plotIndexedCells(array, transform, size, gks::hpglNibUnits,
            [&](const std::vector<Gpoint> &span, Gint ink) { polyline(span, GLN_SOLID, ink, output, 1); },
            [&](Gpoint point, Gint ink) { drawMarker(point, GMK_DOT, ink, output); },
            [&](Gint color) { return cellInkIndex(color); });
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            size, gks::hpglNibUnits, gks::hpglMaxWidth, [&](const std::vector<Gpoint> &span) {
                polyline(span, GLN_SOLID, color, output, 1);
            });
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        if (model == HpglModel::Classic || first < 0
            || static_cast<std::size_t>(first) > colorCount()
            || count > colorCount() - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Unavailable;
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = installedInks[inkSlots[first + index]];
        }
        return gks::ColorRead::Complete;
    }

    GError setVelocity(const Gpenvelocity &request, std::string &output)
    {
        if (model == HpglModel::Classic)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (request.centimetersPerSecond < 0 || request.centimetersPerSecond > 38)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (!canWrite())
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        wantedVelocity = request.centimetersPerSecond;
        appendVelocity(output);
        return GERROR_NONE;
    }

    bool supportsPenExchange() const override { return penExchangeEnabled; }

    GError exchangePen(gks::TerminalByteSink &sink, const Gcobundl &ink,
        Gibm7371penhandler handler, void *context) override
    {
        if (!gks::writeTerminalBytes(sink, "PU;SP0;"))
        {
            outputCompleted(false);
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        selectedPen = {};
        penPosition = {};
        if (handler(GIBM7371_VERIFY_PARKED, &ink, context)
            && handler(GIBM7371_REPLACE_PEN, &ink, context))
        {
            installedInks[2] = ink;
            for (std::size_t index = 1; index < colorCount(); ++index)
            {
                inkSlots[index] = gks::nearestPlotterInk(requestedInks[index], installedInks, colorCount());
            }
        }
        return GERROR_NONE;
    }

    bool supportsRequests() const override { return locatorEnabled; }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (locatorEnabled && prompt.function == GFN_REQUEST_LOCATOR)
        {
            output.append("PU;");
            const Glimit paper{0, size.x - 1.0f, 0, size.y - 1.0f};
            if (prompt.initialPosition && inside(*prompt.initialPosition, paper))
            {
                movePen(*prompt.initialPosition, output);
            }
            output.append("DP;OS;");
            locatorDeadline = HpglClock::now() + locatorTimeout;
            locatorPhase = LocatorPhase::Status;
            locatorReplyOutstanding = true;
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (locatorPhase == LocatorPhase::Trigger)
        {
            locatorPhase = LocatorPhase::Done;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (locatorPhase != LocatorPhase::Status && locatorPhase != LocatorPhase::Point)
        {
            return std::nullopt;
        }
        const std::size_t terminator = bytes.find('\r');
        if (terminator == std::string::npos)
        {
            if (HpglClock::now() >= locatorDeadline || bytes.size() > 15)
            {
                return InputEvent{InputEventKind::Failed, {}};
            }
            return std::nullopt;
        }
        if (terminator > 15 || terminator + 1 != bytes.size())
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        const std::string reply = bytes.substr(0, terminator);
        bytes.clear();
        locatorReplyOutstanding = false;
        if (locatorPhase == LocatorPhase::Status)
        {
            return readLocatorStatus(reply, output);
        }
        const std::optional<Gpoint> position = parseHpglLocatorPoint(reply, size);
        if (!position)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        restoreAfterDigitizing(output);
        locatorPhase = LocatorPhase::Trigger;
        return InputEvent{InputEventKind::Position, *position};
    }

    std::optional<int> inputReadTimeoutMilliseconds() const override
    {
        if (locatorPhase != LocatorPhase::Status && locatorPhase != LocatorPhase::Point)
        {
            return std::nullopt;
        }
        const std::chrono::milliseconds remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(locatorDeadline - HpglClock::now());
        return static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(remaining.count(), 1, 100));
    }

    void endInput(std::string &output) override
    {
        const LocatorPhase previous = std::exchange(locatorPhase, LocatorPhase::Idle);
        if (std::exchange(locatorReplyOutstanding, false))
        {
            // A late reply could be mistaken for the response to the next query.
            outputCompleted(false);
            return;
        }
        if (previous == LocatorPhase::Status || previous == LocatorPhase::Point)
        {
            restoreAfterDigitizing(output);
        }
    }

    void outputCompleted(bool written) override
    {
        selectedPen.outputCompleted(written);
        activeVelocity.outputCompleted(written);
        linePattern.outputCompleted(written);
        labelDirection.outputCompleted(written);
        labelSize.outputCompleted(written);
        labelSlant.outputCompleted(written);
        labelSet.outputCompleted(written);
        solidFill.outputCompleted(written);
        penPosition.outputCompleted(written);
        sheet.outputCompleted(written);
    }

    bool canWrite() const override { return sheet.canWrite(); }

    bool motionAvailable() const override { return canWrite(); }

    std::optional<Gint> motionPen(Gint color) const override
    {
        if (color <= 0 || static_cast<std::size_t>(color) >= colorCount())
        {
            return std::nullopt;
        }
        return inkSlots[color];
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!inside(point, {0, size.x - 1.0f, 0, size.y - 1.0f}))
        {
            return std::nullopt;
        }
        const std::array<Gint, 2> address = encodedPoint(point);
        return Gpoint{static_cast<Gfloat>(address[0]), static_cast<Gfloat>(address[1])};
    }

    Gfloat motionPadding() const override { return gks::hpglNibUnits; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        if (type == GMK_DOT)
        {
            return gks::MotionMarker::Dot;
        }
        if (model != HpglModel::Classic && (type == GMK_PLUS || type == GMK_CIRCLE))
        {
            // A symbol at a paper edge can fall back to strokes with a
            // different endpoint from the native symbol command.
            return gks::MotionMarker::Unknown;
        }
        return type == GMK_CIRCLE ? gks::MotionMarker::Glyph : gks::MotionMarker::Strokes;
    }
    bool canClear() const override { return canWrite() && (!sheet.marked() || automaticFeed); }

    void clear(std::string &output) override
    {
        if (sheet.pending())
        {
            output.clear();
            resetAttributes();
            open(output);
        }
        if (sheet.marked())
        {
            output.append("PU;AF;");
            resetAttributes();
            sheet.advance();
        }
    }
    void close(std::string &output) override { output.append("PU;SP0;"); }
    // A truncated label has no safe in-band reset. Leave the stream alone.
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    void appendVelocity(std::string &output)
    {
        if (activeVelocity.select(wantedVelocity))
        {
            output.append("VS");
            if (wantedVelocity)
            {
                output.append(std::to_string(wantedVelocity));
            }
            output.push_back(';');
        }
    }

    Gint wantedVelocity = 0;
    gks::TerminalAttribute<Gint> activeVelocity;

    static constexpr std::size_t pairsPerCommand = 16;

    static void appendPackedOperand(Gint coordinate, std::string &command)
    {
        // Low-order base-32 groups come first. The final group
        // carries the operand terminator.
        const long long signedValue = coordinate;
        unsigned long long digits = signedValue < 0 ? -signedValue * 2 + 1 : signedValue * 2;
        while (digits >= 32)
        {
            command.push_back(static_cast<char>(63 + digits % 32));
            digits /= 32;
        }
        command.push_back(static_cast<char>(95 + digits));
    }

    static std::string packedPolyline(const std::vector<Gpoint> &points)
    {
        std::string commands{"PE7"};
        std::array<Gint, 2> previous = encodedPoint(points.front());
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            if (index > 1 && (index - 1) % pairsPerCommand == 0)
            {
                commands.append(";PE7");
            }
            const std::array<Gint, 2> next = encodedPoint(points[index]);
            appendPackedOperand(next[0] - previous[0], commands);
            appendPackedOperand(next[1] - previous[1], commands);
            previous = next;
        }
        commands.append(";PU;");
        return commands;
    }

    static std::string plotPolyline(const std::vector<Gpoint> &points, bool relative)
    {
        std::string commands = relative ? "PR;PD" : "PD";
        std::array<Gint, 2> previous = encodedPoint(points.front());
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            if (index > 1)
            {
                // Keep the pen down and respect the coordinate-list limit.
                commands.append((index - 1) % pairsPerCommand == 0
                    ? (relative ? ";PR" : ";PA") : ",");
            }
            const std::array<Gint, 2> next = encodedPoint(points[index]);
            const std::array<Gint, 2> value = relative
                ? std::array<Gint, 2>{next[0] - previous[0], next[1] - previous[1]} : next;
            appendPair(value, commands);
            previous = next;
        }
        commands.append(relative ? ";PU;PA;" : ";PU;");
        return commands;
    }

    void emitPolyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output)
    {
        if (devicePoints.size() < 2 || !preparePen(colorIndex, output))
        {
            return;
        }
        selectPattern(lineType, output);
        movePen(devicePoints.front(), output);
        const std::string absolute = plotPolyline(devicePoints, false);
        const std::string relative = model == HpglModel::Classic
            ? plotPolyline(devicePoints, true) : std::string{};
        std::string_view shortest = !relative.empty() && relative.size() < absolute.size() ? relative : absolute;
        const std::string packed = packedPolylines ? packedPolyline(devicePoints) : std::string{};
        if (!packed.empty() && packed.size() < shortest.size())
        {
            shortest = packed;
        }
        output.append(shortest);
        penPosition.select(encodedPoint(devicePoints.back()));
    }

    std::optional<gks::InputEvent> readLocatorStatus(std::string_view reply, std::string &output)
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        const std::optional<std::size_t> status = gks::parseHpglCredit(reply, 255);
        if (!status)
        {
            // An unknown status leaves the digitizer and command stream unverified.
            locatorPhase = LocatorPhase::Done;
            outputCompleted(false);
            return InputEvent{InputEventKind::Failed, {}};
        }
        if ((*status & 4) != 0)
        {
            locatorPhase = LocatorPhase::Point;
            output.append("OD;");
        }
        else
        {
            if (HpglClock::now() >= locatorDeadline)
            {
                endInput(output);
                return InputEvent{InputEventKind::Break, {}};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            output.append("OS;");
        }
        locatorReplyOutstanding = true;
        return InputEvent{InputEventKind::Idle, {}};
    }

    void restoreAfterDigitizing(std::string &output)
    {
        output.append("DC;PU;");
        penPosition = {};
    }

    void selectLabelDirection(const std::array<Gint, 2> &direction, std::string &output) const
    {
        if (labelDirection.select(direction))
        {
            output.append("DI").append(std::to_string(direction[0])).push_back(',');
            output.append(std::to_string(direction[1])).push_back(';');
        }
    }

    void selectLabelSize(const std::array<Gint, 2> &size, std::string &output) const
    {
        if (labelSize.select(size))
        {
            output.append("SI");
            appendDecimal(size[0] / 400.0f, output);
            output.push_back(',');
            appendDecimal(size[1] / 400.0f, output);
            output.push_back(';');
        }
    }

    void resetAttributes()
    {
        selectedPen = {};
        penPosition = {};
        linePattern = {};
        labelDirection = {};
        labelSize = {};
        labelSlant = {};
        labelSet = {};
        solidFill = {};
        sheet.discard();
    }

    void selectSolidFill(std::string &output)
    {
        if (solidFill.select(true))
        {
            output.append("FT1;PT");
            appendDecimal(gks::hpglNibUnits / 40.0f, output);
            output.push_back(';');
        }
    }

    void shadeRectangle(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        std::string &output)
    {
        if (!preparePen(area.colorIndex, output))
        {
            return;
        }
        selectPattern(GLN_SOLID, output);
        selectSolidFill(output);
        const Gpoint a = gks::mapWorkstationPoint(area.points[0], transform, scale);
        const Gpoint b = gks::mapWorkstationPoint(area.points[2], transform, scale);
        movePen({std::min(a.x, b.x), std::min(a.y, b.y)}, output);
        output.append("RA");
        appendPoint({std::max(a.x, b.x), std::max(a.y, b.y)}, output);
        output.push_back(';');
    }

    std::size_t colorCount() const
    {
        return model == HpglModel::Ibm7371 ? gks::ibm7371Inks.size() : installedInks.size();
    }

    Gint cellInkIndex(Gint color) const
    {
        if (model == HpglModel::Classic || color <= 0 || static_cast<std::size_t>(color) >= colorCount())
        {
            return color;
        }
        const auto last = inkSlots.begin() + color;
        return static_cast<Gint>(std::find(inkSlots.begin() + 1, last, inkSlots[color])
            - inkSlots.begin());
    }

    bool preparePen(Gint color, std::string &output) const
    {
        if (!canWrite() || color <= 0 || static_cast<std::size_t>(color) >= colorCount())
        {
            return false;
        }
        sheet.mark();
        const Gint slot = inkSlots[color];
        if (selectedPen.select(slot))
        {
            output.append("SP").append(std::to_string(slot)).push_back(';');
        }
        return true;
    }

    void selectPattern(Gint lineType, std::string &output)
    {
        Gint pattern = 0;
        switch (lineType)
        {
        case GLN_DOTTED: pattern = 1; break;
        case GLN_DASHED: pattern = 2; break;
        case GLN_DASHDOT: pattern = 4; break;
        case GLN_LONG_DASHED: pattern = model == HpglModel::Classic ? 0 : 3; break;
        }
        if (linePattern.select(pattern))
        {
            output.append("LT");
            if (pattern != 0)
            {
                output.append(std::to_string(pattern));
            }
            output.push_back(';');
        }
    }

    static constexpr double degreesPerRadian = 57.2957795130823208768;

    struct HpglCircle
    {
        gks::AxisAlignedGdp angles;
        Gpoint center;
        Gfloat scale;
        Glimit bounds;
    };

    static Gpoint roundedPoint(Gpoint point)
    {
        return {std::round(point.x), std::round(point.y)};
    }

    static bool fitsCircle(const Glimit &bounds, Gpoint center, double radius)
    {
        return radius >= 1 && center.x - radius >= bounds.xmin && center.x + radius <= bounds.xmax
            && center.y - radius >= bounds.ymin && center.y + radius <= bounds.ymax;
    }

    static std::optional<Gint> chordAngle(double radius, Gint sweep)
    {
        if (!(radius >= 1) || sweep == 0)
        {
            return std::nullopt;
        }
        const double maximum = 2 * std::acos(1 - 0.25 / radius) * degreesPerRadian;
        Gint degrees = static_cast<Gint>(std::floor(std::min(5.0, maximum)));
        // Divide the sweep exactly so firmware cannot round the chord angle up.
        while (degrees > 1 && sweep % degrees != 0)
        {
            --degrees;
        }
        return degrees >= 1 ? std::optional<Gint>{degrees} : std::nullopt;
    }

    static bool matchesWedgeEdge(Gpoint point, const Gtran &transform,
        const HpglCircle &circle, double radius, Gint angle)
    {
        const Gpoint edge = gks::mapWorkstationPoint(point, transform, circle.scale);
        const double radians = angle / degreesPerRadian;
        return std::hypot(circle.center.x + radius * std::cos(radians) - edge.x,
            circle.center.y + radius * std::sin(radians) - edge.y) <= 1;
    }

    std::optional<HpglCircle> qualifyCircle(const gks::GdpPath &curve,
        const Gtran &transform, const Glimit *clip) const
    {
        const std::optional<gks::AxisAlignedGdp> shape = gks::axisAlignedGdp(curve);
        if (!shape || std::abs(shape->radiusX - shape->radiusY)
            > 8 * std::numeric_limits<Gfloat>::epsilon() * shape->radiusX
            || !gks::gdpBoundsWithin(curve, transform.w)
            || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        Glimit area = transform.w;
        if (clip)
        {
            area = {std::max(area.xmin, clip->xmin), std::min(area.xmax, clip->xmax),
                std::max(area.ymin, clip->ymin), std::min(area.ymax, clip->ymax)};
        }
        const Gpoint lo = gks::mapWorkstationPoint({area.xmin, area.ymin}, transform, scale);
        const Gpoint hi = gks::mapWorkstationPoint({area.xmax, area.ymax}, transform, scale);
        const Glimit bounds{std::max(0.0f, lo.x), std::min(size.x - 1.0f, hi.x),
            std::max(0.0f, lo.y), std::min(size.y - 1.0f, hi.y)};
        const Gpoint center = roundedPoint(gks::mapWorkstationPoint(curve.center, transform, scale));
        return fitsCircle(bounds, center, shape->radiusX * scale)
            ? std::optional<HpglCircle>{{*shape, center, scale, bounds}} : std::nullopt;
    }

    const Gipoint size;
    const bool automaticFeed;
    const HpglModel model;
    const bool locatorEnabled;
    const std::chrono::milliseconds locatorTimeout;
    const bool penExchangeEnabled;
    std::array<Gcobundl, gks::hpglColors.size()> installedInks;
    std::array<Gcobundl, gks::hpglColors.size()> requestedInks;
    const bool circularGdps;
    const bool packedPolylines;
    LocatorPhase locatorPhase = LocatorPhase::Idle;
    HpglClock::time_point locatorDeadline;
    bool locatorReplyOutstanding = false;
    mutable gks::PlotterSheet sheet;
    gks::TerminalAttribute<Gint> linePattern;
    gks::TerminalAttribute<bool> solidFill;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> labelDirection;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> labelSize;
    mutable gks::TerminalAttribute<Gint> labelSlant;
    mutable gks::TerminalAttribute<Gint> labelSet;
    std::array<Gint, gks::hpglColors.size()> inkSlots{0, 1, 2, 3, 4, 5, 6};
    mutable gks::TerminalAttribute<Gint> selectedPen;

    static std::array<Gint, 2> encodedPoint(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    static void appendPair(const std::array<Gint, 2> &coordinates, std::string &output)
    {
        output.append(std::to_string(coordinates[0]));
        output.push_back(',');
        output.append(std::to_string(coordinates[1]));
    }

    static void appendPoint(Gpoint point, std::string &output)
    {
        appendPair(encodedPoint(point), output);
    }

    void movePen(Gpoint point, std::string &output) const
    {
        if (penPosition.select(encodedPoint(point)))
        {
            output.append("PA");
            appendPoint(point, output);
            output.push_back(';');
        }
    }

    mutable gks::TerminalAttribute<std::array<Gint, 2>> penPosition;
};
} // namespace

std::optional<std::size_t> gks::parseHpglCredit(std::string_view response, std::size_t limit)
{
    if (response.empty())
    {
        return std::nullopt;
    }
    std::size_t available = 0;
    const char *end = response.data() + response.size();
    const std::from_chars_result parsed = std::from_chars(response.data(), end, available);
    return parsed.ec == std::errc{} && parsed.ptr == end && available <= limit
        ? std::optional<std::size_t>{available} : std::nullopt;
}

Gtxfac gks::hpglTextFacilities()
{
    Gtxfac facilities = terminalTextFacilities();
    static std::vector<Gtxfp> fonts = [&facilities]
    {
        std::vector<Gtxfp> available(facilities.fp_list, facilities.fp_list + facilities.fps);
        available.push_back({GTX_HPGL_GERMAN, GP_STRING});
        return available;
    }();
    facilities.fp_list = fonts.data();
    facilities.fps = static_cast<Gint>(fonts.size());
    return facilities;
}

Gcobundl gks::realizeHpglInk(const Gcobundl &color)
{
    return hpglColors[closestPen(color)];
}

static std::unique_ptr<gks::Workstation> openClassicHpgl(const Gconn *connection, bool locator)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view selection(connection);
    const bool packedPolylines = consumePrefix(selection, "hpgl2:");
    const bool curves7475 = consumePrefix(selection, "curves=7475a:");
    connection = selection.data();
    constexpr std::string_view feed = "feed=af:";
    const bool automaticFeed = std::string_view(connection).substr(0, feed.size()) == feed;
    if (automaticFeed)
    {
        connection += feed.size();
    }
    selection = connection;
    const std::optional<gks::HpglPaper> paper = consumePaper(selection);
    if (!paper)
    {
        return nullptr;
    }
    connection = selection.data();
    constexpr std::string_view buffer = "buffer:";
    const bool checkBuffer = std::string_view(connection).substr(0, buffer.size()) == buffer;
    if (checkBuffer)
    {
        connection += buffer.size();
        constexpr std::string_view duplex = "duplex:";
        if (std::string_view(connection).substr(0, duplex.size()) != duplex)
        {
            return nullptr;
        }
    }
    return gks::openHpglWithSink(gks::openTerminalByteStream(connection), *paper,
        automaticFeed, checkBuffer, locator, curves7475, packedPolylines);
}

std::unique_ptr<gks::Workstation> gks::openHpgl(const Gconn *connection)
{
    return openClassicHpgl(connection, false);
}

std::unique_ptr<gks::Workstation> gks::openHpglLocator(const Gconn *connection)
{
    return openClassicHpgl(connection, true);
}

std::unique_ptr<gks::Workstation> gks::openHpglWithSink(
    std::unique_ptr<TerminalByteSink> sink, HpglPaper paper, bool automaticFeed, bool checkBuffer,
    bool locator, bool curves7475, bool packedPolylines)
{
    if ((checkBuffer || locator) && (!sink || !sink->supportsRead()))
    {
        return nullptr;
    }
    if (checkBuffer)
    {
        sink = std::make_unique<BufferedHpglSink>(std::move(sink));
    }
    const Gipoint size = hpglRaster(paper);
    HpglOptions options;
    options.locator = locator;
    options.circularGdps = curves7475;
    options.packedPolylines = packedPolylines;
    return openCharacterTerminal(std::move(sink),
        std::make_unique<HpglProtocol>(size, automaticFeed, HpglModel::Classic, options), size);
}

Gcobundl gks::realizeIbm7371Ink(const Gcobundl &color)
{
    return ibm7371Inks[nearestPlotterInk(color, ibm7371Inks)];
}

GError gks::setPlotterVelocity(Workstation &display, const Gpenvelocity &request)
{
    HpglProtocol *target = dynamic_cast<HpglProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->setVelocity(request, output); });
}

std::unique_ptr<gks::Workstation> gks::openIbm7371(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    const std::optional<HpglPaper> paper = consumePaper(address);
    // The 7470A software credit query is unconfirmed on IBM hardware.
    if (!paper || !ibm7371AcceptsPaper(*paper) || address.substr(0, 7) == "buffer:")
    {
        return nullptr;
    }
    const std::optional<Gcobundl> ink = consumeSecondInk(address);
    Ibm7371Options options;
    options.circularGdps = consumePrefix(address, "curves:");
    options.locator = consumePrefix(address, "locator:");
    options.penExchange = consumePrefix(address, "pen-change:");
    if (!ink || ((options.locator || options.penExchange) && address.substr(0, 7) != "duplex:"))
    {
        return nullptr;
    }
    options.secondInk = *ink;
    return openIbm7371WithSink(openTerminalByteStream(address.data()), *paper, options);
}

std::unique_ptr<gks::Workstation> gks::openIbm7371WithSink(
    std::unique_ptr<TerminalByteSink> sink, HpglPaper paper, Ibm7371Options options)
{
    if (!sink || !ibm7371AcceptsPaper(paper)
        || ((options.locator || options.penExchange) && !sink->supportsRead()))
    {
        return nullptr;
    }
    const Gipoint size = ibm7371Raster(paper);
    HpglOptions profile{options.locator, options.locatorTimeout, options.penExchange};
    profile.inks[2] = options.secondInk;
    profile.circularGdps = options.circularGdps;
    return openCharacterTerminal(std::move(sink),
        std::make_unique<HpglProtocol>(size, false, HpglModel::Ibm7371, profile), size);
}

std::optional<gks::Ibm7372Connection> gks::parseIbm7372Connection(std::string_view address)
{
    const std::optional<HpglPaper> paper = consumePaper(address);
    Ibm7372Options options;
    // IBM pacing is configured in the transport until its credit reply is known.
    if (!paper || !consumeSixPens(address, options)
        || address.empty() || address.substr(0, 7) == "buffer:")
    {
        return std::nullopt;
    }
    options.circularGdps = consumePrefix(address, "curves:");
    options.locator = consumePrefix(address, "locator:");
    if (options.locator && address.substr(0, 7) != "duplex:")
    {
        return std::nullopt;
    }
    return Ibm7372Connection{*paper, options, address};
}

std::unique_ptr<gks::Workstation> gks::openIbm7372(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    const std::optional<Ibm7372Connection> config = parseIbm7372Connection(connection);
    if (!config)
    {
        return nullptr;
    }
    return openIbm7372WithSink(openTerminalByteStream(config->transport.data()),
        config->paper, config->options);
}

std::unique_ptr<gks::Workstation> gks::openIbm7372WithSink(
    std::unique_ptr<TerminalByteSink> sink, HpglPaper paper, Ibm7372Options options)
{
    if (options.locator && (!sink || !sink->supportsRead()))
    {
        return nullptr;
    }
    const Gipoint size = hpglRaster(paper);
    HpglOptions profile{options.locator, options.locatorTimeout};
    profile.inks = options.inks;
    profile.circularGdps = options.circularGdps;
    return openCharacterTerminal(std::move(sink),
        std::make_unique<HpglProtocol>(size, false, HpglModel::Ibm7372, profile), size);
}
