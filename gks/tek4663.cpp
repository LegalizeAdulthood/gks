#include <gks/tek4663.h>
#include <gks/segment_motion.h>
#include <gks/gdp.h>
#include <gks/tek4663_alpha.h>
#include <gks/tek4663_serial.h>
#include <gks/tek4662_serial.h>
#include <gks/marker.h>
#include <gks/plotter_capture.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>
#include <gks/tek_coordinates.h>
#include <gks/tek_plotter_alpha.h>
#include <gks/polyline.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace
{
bool consumePrefix(std::string_view &value, std::string_view prefix)
{
    if (value.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    value.remove_prefix(prefix.size());
    return true;
}

bool parseAddress(std::string_view &path, char &address)
{
    if (!consumePrefix(path, "address="))
    {
        return true;
    }
    if (path.size() < 2 || path[1] != ':' || path.front() < 'A' || path.front() > 'H')
    {
        return false;
    }
    address = path.front();
    path.remove_prefix(2);
    return true;
}

struct Media
{
    std::string_view name;
    Gpoint drafting;
    Gpoint graphing;
};

constexpr std::array<Media, 6> media{{
    {"C", {533.4f, 393.7f}, {520.7f, 406.4f}},
    {"B", {400.3f, 260.1f}, {381.0f, 254.0f}},
    {"A", {266.7f, 196.6f}, {254.0f, 177.8f}},
    {"A2", {574.0f, 400.0f}, {564.0f, 400.0f}},
    {"A3", {400.0f, 277.0f}, {390.0f, 277.0f}},
    {"A4", {277.0f, 190.0f}, {277.0f, 185.0f}}
}};

std::optional<Gipoint> parsePage(std::string_view &path)
{
    const Media *selected = &media.front();
    if (consumePrefix(path, "paper="))
    {
        const std::size_t end = path.find(':');
        const auto match = std::find_if(media.begin(), media.end(),
            [&](const Media &entry) { return entry.name == path.substr(0, end); });
        if (end == std::string_view::npos || match == media.end())
        {
            return std::nullopt;
        }
        selected = &*match;
        path.remove_prefix(end + 1);
    }
    const bool graphing = consumePrefix(path, "margins=graphing:");
    const bool vertical = consumePrefix(path, "vertical:");
    if (vertical && (selected->name == "C" || selected->name == "A2"))
    {
        // Table 1-6 leaves these platen-clipped dimensions unspecified.
        return std::nullopt;
    }
    const Gpoint bounds = graphing ? selected->graphing : selected->drafting;
    const Gint shortAxis = static_cast<Gint>(std::lround(4096 * bounds.y / bounds.x));
    return vertical ? Gipoint{shortAxis, 4096} : Gipoint{4096, shortAxis};
}

struct MediaChange
{
    bool sheet = false;
    std::optional<Gint> roll;
};

bool parseMediaChange(std::string_view &path, MediaChange &change)
{
    change.sheet = consumePrefix(path, "sheet-change:");
    if (!consumePrefix(path, "roll="))
    {
        return true;
    }
    const std::size_t separator = path.find(':');
    if (change.sheet || separator == std::string_view::npos)
    {
        return false;
    }
    Gint increments = 0;
    const char *end = path.data() + separator;
    const std::from_chars_result parsed = std::from_chars(path.data(), end, increments);
    // The out-of-media sensor needs two sprocket holes (approximately two inches).
    if (parsed.ec != std::errc{} || parsed.ptr != end || increments < 128 || increments > 65535)
    {
        return false;
    }
    change.roll = increments;
    path.remove_prefix(separator + 1);
    return true;
}

struct Connection
{
    char address = 'A';
    Gipoint raster = gks::tek4663Raster;
    Gint format = 3;
    std::array<Gcobundl, 3> inks = gks::tek4663Inks;
    bool circles = false;
    bool option32 = false;
    MediaChange change;
    bool flagging = false;
    bool duplex = false;
    bool verify = false;
    bool locator = false;
    bool locatorModes = false;
    Gint blockSize = 0;
    char signature = 0;
    char prompt = 0;
    std::string_view ending = "\r";
};

bool parseReplyCharacter(std::string_view &path, std::string_view prefix, char &value)
{
    if (!consumePrefix(path, prefix))
    {
        return true;
    }
    if (path.size() < 2 || path[1] != ':' || path.front() < '!' || path.front() > '~')
    {
        return false;
    }
    value = path.front();
    path.remove_prefix(2);
    return true;
}

bool parseBlockSize(std::string_view &path, Gint &size)
{
    if (!consumePrefix(path, "block="))
    {
        return true;
    }
    const std::size_t separator = path.find(':');
    if (separator == std::string_view::npos)
    {
        return false;
    }
    const char *end = path.data() + separator;
    const std::from_chars_result result = std::from_chars(path.data(), end, size);
    if (result.ec != std::errc{} || result.ptr != end || size < 16 || size > 512)
    {
        return false;
    }
    path.remove_prefix(separator + 1);
    return true;
}

std::optional<Connection> parseConnection(std::string_view &path)
{
    Connection settings;
    if (!parseAddress(path, settings.address))
    {
        return std::nullopt;
    }
    const std::optional<Gipoint> raster = parsePage(path);
    if (!raster)
    {
        return std::nullopt;
    }
    settings.raster = *raster;
    if (consumePrefix(path, "format=2:"))
    {
        settings.format = 2;
    }
    else if (consumePrefix(path, "format=4:"))
    {
        settings.format = 4;
    }
    else
    {
        consumePrefix(path, "format=3:");
    }
    if (consumePrefix(path, "pens="))
    {
        const std::optional<Gcobundl> first = gks::consumePlotterInk(path, ',');
        const std::optional<Gcobundl> second = gks::consumePlotterInk(path, ':');
        if (!first || !second)
        {
            return std::nullopt;
        }
        settings.inks[1] = *first;
        settings.inks[2] = *second;
    }
    settings.circles = consumePrefix(path, "option31:");
    settings.option32 = consumePrefix(path, "option32:");
    if (settings.option32 && settings.format != 2)
    {
        return std::nullopt;
    }
    if (!parseMediaChange(path, settings.change))
    {
        return std::nullopt;
    }
    settings.flagging = consumePrefix(path, "flagging:");
    settings.verify = consumePrefix(path, "verify:");
    settings.locatorModes = consumePrefix(path, "locator-modes:");
    settings.locator = settings.locatorModes || consumePrefix(path, "locator:");
    if (!parseBlockSize(path, settings.blockSize))
    {
        return std::nullopt;
    }
    if (consumePrefix(path, "reply=cr-eot:"))
    {
        settings.ending = "\r\x04";
    }
    else if (consumePrefix(path, "reply=none:"))
    {
        settings.ending = {};
    }
    if (!parseReplyCharacter(path, "signature=", settings.signature)
        || !parseReplyCharacter(path, "prompt=", settings.prompt))
    {
        return std::nullopt;
    }
    settings.duplex = path.substr(0, 7) == "duplex:";
    if (((settings.flagging || settings.verify || settings.locator || settings.blockSize || settings.signature || settings.prompt) && !settings.duplex)
        || ((settings.verify || settings.locator || (settings.duplex && settings.change.roll)) && settings.format != 2)
        || (settings.locator && settings.blockSize))
    {
        return std::nullopt;
    }
    return settings;
}

struct AlphaLayout
{
    std::array<Gint, 2> origin;
    std::array<Gint, 2> size;
    Gint ratio;
    Gint rotation;
    Gint slant;
    Gint font;
    bool downloaded;
};

std::string decimal(Gint value, Gint denominator)
{
    const Gint magnitude = std::abs(value);
    return (value < 0 ? "-" : "") + std::to_string(magnitude / denominator)
        + "." + std::to_string(denominator + magnitude % denominator).substr(1);
}

std::optional<AlphaLayout> layoutAlpha(const gks::Text &text, const Gtran &transform,
    Glimit page, bool option32, Gextent &extent)
{
    constexpr double radiansPerTenthDegree = 3.14159265358979323846 / 1800;
    const bool downloaded = text.font.font == GTX_TEK4663_DOWNLOADED_A;
    const Gint font = downloaded ? 12 : text.font.font > 0 ? text.font.font - 1 : -1;
    if (text.font.prec != GP_STRING || text.path != GTP_RIGHT || text.alignment.ver != GAV_BOTTOM
        || text.string.empty() || text.string.size() > 96
        || (downloaded ? !option32 : font < 0 || font > 6)
        || !std::all_of(text.string.begin(), text.string.end(), [&](char c) {
            return downloaded ? c == 'A' : gks::tekPlotterAlphaGlyph(c, font);
        }))
    {
        return std::nullopt;
    }
    const double scale = gks::workstationScale(transform);
    const double base = std::hypot(text.base.x, text.base.y) * scale;
    if (!(scale > 0) || !(base > 0 && base <= 1024))
    {
        return std::nullopt;
    }
    const double angle = std::atan2(text.base.y, text.base.x);
    const Gint rotation = static_cast<Gint>(std::lround(angle / radiansPerTenthDegree));
    const double cos = std::cos(rotation * radiansPerTenthDegree);
    const double sin = std::sin(rotation * radiansPerTenthDegree);
    const double height = std::round(scale * (text.up.y * cos - text.up.x * sin));
    const double width = std::round(base * 0.6 * text.expansion);
    if (!(width >= 1 && width <= 512 && height >= 2 && height <= 512))
    {
        return std::nullopt;
    }
    const double shear = scale * (text.up.x * cos + text.up.y * sin);
    const double slant = std::atan2(shear, height) / radiansPerTenthDegree;
    const double ratio = std::round(1000 * (1.5 + text.spacing * base / width));
    if (!(ratio >= 1000 && ratio <= 6000) || !(std::abs(slant) <= 600))
    {
        return std::nullopt;
    }
    const Gint plottedSlant = static_cast<Gint>(std::lround(slant));
    const double advance = static_cast<double>(text.string.size()) * width * ratio / 1000;
    const double offset = text.alignment.hor == GAH_CENTER ? advance / 2
        : text.alignment.hor == GAH_RIGHT ? advance : 0;
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, static_cast<Gfloat>(scale));
    const double x = std::round(anchor.x - offset * cos);
    const double y = std::round(anchor.y - offset * sin);
    const double dx = height * std::tan(plottedSlant * radiansPerTenthDegree);
    const auto at = [&](double along, double up) -> Gpoint {
        return {static_cast<Gfloat>(x + along * cos - up * sin),
            static_cast<Gfloat>(y + along * sin + up * cos)};
    };
    std::array<Gpoint, 4> corners{at(0, 0), at(advance, 0),
        at(advance + dx, height), at(dx, height)};
    const auto contains = [](Glimit clip, Gpoint point) {
        return point.x >= clip.xmin && point.x <= clip.xmax
            && point.y >= clip.ymin && point.y <= clip.ymax;
    };
    for (Gpoint &point : corners)
    {
        if (!contains(page, point))
        {
            return std::nullopt;
        }
        point = {static_cast<Gfloat>(transform.w.xmin + (point.x - transform.v.xmin) / scale),
            static_cast<Gfloat>(transform.w.ymin + (point.y - transform.v.ymin) / scale)};
        if (!contains(transform.w, point) || (text.clip && !contains(*text.clip, point)))
        {
            return std::nullopt;
        }
    }
    extent = {corners[1], corners[0], corners[1], corners[2], corners[3]};
    return AlphaLayout{{static_cast<Gint>(x), static_cast<Gint>(y)},
        {static_cast<Gint>(width), static_cast<Gint>(height)},
        static_cast<Gint>(ratio), rotation, plottedSlant, font, downloaded};
}

class Tek4663Protocol : public gks::TerminalProtocol, public gks::SegmentMotionDevice
{
public:
    explicit Tek4663Protocol(const Connection &settings)
        : address(settings.address), raster(settings.raster), native(settings.format == 2),
          inks(settings.inks), circles(settings.circles), change(settings.change),
          serial(settings) {}

    void open(std::string &output) override
    {
        control("E", output);
        control("CC" + std::to_string(serial.format) + "\r", output);
        if (native || circles)
        {
            control("BW1,1\r", output);
            control("BV0\r", output);
            control("BO0\r", output);
        }
        if (serial.blockSize)
        {
            control("H" + std::to_string(serial.blockSize) + "\r", output);
        }
    }

    bool writeOutput(gks::TerminalByteSink &sink, std::string_view bytes) override
    {
        if (started && serial.blockSize)
        {
            return writeBlocks(sink, bytes);
        }
        if (!gks::writeTerminalBytes(sink, bytes))
        {
            return false;
        }
        if (std::exchange(started, true))
        {
            if (std::exchange(drainPanel, false))
            {
                return finishPanel(sink);
            }
            return !std::exchange(inputPromptPending, false)
                || gks::writeTerminalBytes(sink, {&serial.prompt, 1});
        }
        return !(serial.verify || (serial.duplex && change.roll)) || verifyDevice(sink);
    }

    bool supportsRequests() const override { return serial.locator; }
    bool supportsContinuousInput() const override { return serial.locatorModes; }
    bool supportsContinuousRequest(GFunction request) const override
    {
        return request == GFN_REQUEST_LOCATOR && supportsContinuousInput();
    }
    bool staysArmedAfterTrigger() const override { return inputMode == GEVENT && panel; }

    void pollInput(std::string &output) override
    {
        if (inputMode == GSAMPLE && inputPhase == InputPhase::Idle)
        {
            control("M", output);
            inputPhase = InputPhase::Waiting;
            inputDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            inputPromptPending = serial.prompt != 0;
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        const bool locator = prompt.function == GFN_REQUEST_LOCATOR;
        stroke = prompt.function == GFN_REQUEST_STROKE && prompt.mode == GREQUEST;
        if (!canWrite() || !serial.locator || (!locator && !stroke))
        {
            return;
        }
        remainingPoints = stroke && prompt.pointLimit > 0 ? std::min(prompt.pointLimit, 64) : 64;
        inputMode = prompt.mode;
        inputPartial = false;
        if (inputMode == GSAMPLE)
        {
            return;
        }
        const std::optional<Position> current = position.current();
        if (prompt.initialPosition && contains(bounds(), *prompt.initialPosition))
        {
            emitMove(quantize(*prompt.initialPosition), output);
        }
        else if (current)
        {
            emitMove(*current, output);
        }
        position = {};
        pen = {};
        const Gint limit = stroke ? remainingPoints : inputMode == GEVENT ? 65535 : 2;
        control("AG" + std::to_string(limit) + "\r", output);
        control("K", output);
        panel = true;
        inputPhase = InputPhase::Waiting;
        inputPromptPending = serial.prompt != 0;
        inputDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    }

    std::optional<gks::InputEvent> decodeInput(std::string &incoming, [[maybe_unused]] std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (inputPhase == InputPhase::Trigger)
        {
            inputPhase = inputMode == GEVENT && panel ? InputPhase::Waiting : InputPhase::Idle;
            inputPromptPending = inputPhase == InputPhase::Waiting && serial.prompt != 0;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (inputPhase != InputPhase::Waiting)
        {
            return std::nullopt;
        }
        const std::optional<gks::Tek4663Reply> reply =
            gks::takeTek4663Ascii(incoming, serial.signature, serial.ending);
        if (!reply)
        {
            inputPartial = !incoming.empty();
            if (inputMode != GEVENT && std::chrono::steady_clock::now() >= inputDeadline)
            {
                return InputEvent{InputEventKind::Break, {}};
            }
            return std::nullopt;
        }
        inputPartial = false;
        if (reply->kind != gks::Tek4663ReplyKind::Data)
        {
            outputCompleted(false);
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (reply->tag >= 2)
        {
            panel = false;
        }
        if (reply->tag == 2 && inputMode != GSAMPLE && (!stroke || remainingPoints > 1))
        {
            inputPhase = InputPhase::Idle;
            return InputEvent{stroke ? InputEventKind::Trigger : InputEventKind::Break, {}};
        }
        const Gpoint point{static_cast<Gfloat>(reply->first), static_cast<Gfloat>(reply->second)};
        if (!contains(bounds(), point))
        {
            outputCompleted(false);
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (inputMode == GSAMPLE)
        {
            if (reply->tag < 2)
            {
                return InputEvent{InputEventKind::Idle, {}};
            }
            inputPhase = InputPhase::Idle;
        }
        else if (stroke && reply->tag < 2)
        {
            --remainingPoints;
            inputPromptPending = serial.prompt != 0 && incoming.empty();
        }
        else
        {
            inputPhase = InputPhase::Trigger;
            if (inputMode == GREQUEST)
            {
                replyBytes = std::exchange(incoming, {});
            }
        }
        return InputEvent{InputEventKind::Position, point};
    }

    void endInput(std::string &output) override
    {
        if (inputPartial || (inputMode == GSAMPLE && inputPhase == InputPhase::Waiting))
        {
            outputCompleted(false);
        }
        if (!canWrite())
        {
            replyBytes.clear();
            return;
        }
        if (panel)
        {
            control("AG0\r", output);
            drainPanel = true;
            panel = false;
        }
        if (serial.locator && inputMode != GSAMPLE)
        {
            control("L", output);
        }
        inputPhase = InputPhase::Idle;
        position = {};
        inputMode = GREQUEST;
        inputPromptPending = false;
    }

    void outputCompleted(bool written) override
    {
        position.outputCompleted(written);
        pen.outputCompleted(written);
        lineMode.outputCompleted(written);
        dashType.outputCompleted(written);
        smoothCurve.outputCompleted(written);
        alphaSize.outputCompleted(written);
        alphaRotation.outputCompleted(written);
        alphaFont.outputCompleted(written);
        alphaSlant.outputCompleted(written);
        alphaRatio.outputCompleted(written);
        glyphLoaded.outputCompleted(written);
        sheet.outputCompleted(written);
        if (!written)
        {
            coordinates.reset();
        }
    }

    void setColor(Gint index, const Gcobundl &color, [[maybe_unused]] std::string &output) override
    {
        if (drawableColor(index))
        {
            slots[index] = gks::nearestPlotterInk(color, inks);
        }
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        if (first < 0 || first > static_cast<Gint>(slots.size())
            || count > slots.size() - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Failed;
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = inks[slots[first + index]];
        }
        return gks::ColorRead::Complete;
    }

    void resynchronize(std::string &output) override
    {
        position = {};
        coordinates.reset();
        pen = {};
        lineMode = {};
        dashType = {};
        smoothCurve = {};
        alphaSize = {};
        alphaRotation = {};
        alphaFont = {};
        alphaSlant = {};
        alphaRatio = {};
        open(output);
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint color, std::string &output, Gfloat width) override
    {
        if (!canWrite() || !drawableColor(color))
        {
            return;
        }
        gks::forEachClippedPolyline(points, bounds(), [&](const std::vector<Gpoint> &path) {
            if (native && width == 1 && gks::lineDashPattern(lineType).size() != 0)
            {
                drawPath(path, color, output, lineType);
            }
            else
            {
                gks::forEachDashedPolyline(path, lineType,
                    [&](const std::vector<Gpoint> &run) { drawPath(run, color, output); }, nib);
            }
        });
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        if (!circles || !canWrite() || curve.identifier != GGDP_ARC
            || stroke.type != GLN_SOLID || stroke.width != 1
            || !gks::gdpBoundsWithin(curve, transform.w)
            || (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return false;
        }
        if (!drawableColor(stroke.color))
        {
            return true;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const auto device = [&](Gpoint point) { return gks::mapWorkstationPoint(point, transform, scale); };
        const double u = std::cos(curve.sweep / 2);
        const double v = std::sin(curve.sweep / 2);
        const Gpoint midpoint{static_cast<Gfloat>(curve.center.x + u * curve.axisX.x + v * curve.axisY.x),
            static_cast<Gfloat>(curve.center.y + u * curve.axisX.y + v * curve.axisY.y)};
        const Glimit page = bounds();
        const Gpoint devicePoints[]{device(curve.start), device(midpoint), device(curve.end)};
        Gpoint encoded[3]{};
        for (std::size_t index = 0; index < 3; ++index)
        {
            if (!contains(page, devicePoints[index]))
            {
                return false;
            }
            const Position point = quantize(devicePoints[index]);
            encoded[index] = {static_cast<Gfloat>(point[0]), static_cast<Gfloat>(point[1])};
        }

        // Rounding a short arc can move its implied center or reverse its sweep.
        const std::optional<gks::GdpPath> quantized = gks::circularGdp(GGDP_ARC, encoded);
        const Gpoint center = device(curve.center);
        if (!quantized || (quantized->sweep < 0) != (curve.sweep < 0)
            || std::hypot(quantized->center.x - center.x, quantized->center.y - center.y) > 1
            || !gks::gdpBoundsWithin(*quantized, page))
        {
            return false;
        }
        if (!gks::gdpBoundsWithin(*quantized, deviceBounds(transform, clip)))
        {
            return false;
        }

        selectPen(stroke.color, output);
        selectLineMode(0, output);
        emitMove(quantize(encoded[0]), output);
        selectCurveSmoothness(output);
        const Position through = quantize(encoded[1]);
        const Position end = quantize(encoded[2]);
        control("AA" + std::to_string(through[0]) + "," + std::to_string(through[1])
            + "," + std::to_string(end[0]) + "," + std::to_string(end[1]) + "\r", output);
        position.select(end);
        coordinates.reset();
        sheet.mark();
        return true;
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area, std::string &output) override
    {
        if (!circles || !canWrite() || curve.identifier != GGDP_CIRCLE || area.interior != GHOLLOW)
        {
            return false;
        }
        const std::optional<gks::AxisAlignedGdp> shape = gks::axisAlignedGdp(curve);
        if (!shape || std::abs(shape->radiusX - shape->radiusY)
            > 8 * std::numeric_limits<Gfloat>::epsilon() * shape->radiusX)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const double radius = std::round(shape->radiusX * scale);
        if (!(radius >= 1 && radius < std::min(raster.x, raster.y)) || !contains(bounds(), center)
            || !gks::gdpBoundsWithin(curve, transform.w)
            || (area.clip && !gks::gdpBoundsWithin(curve, *area.clip)))
        {
            return false;
        }

        const Position point = quantize(center);
        const Gpoint lower{static_cast<Gfloat>(point[0] - radius), static_cast<Gfloat>(point[1] - radius)};
        const Gpoint upper{static_cast<Gfloat>(point[0] + radius), static_cast<Gfloat>(point[1] + radius)};
        const Glimit clip = deviceBounds(transform, area.clip ? &*area.clip : nullptr);
        if (!contains(clip, lower) || !contains(clip, upper)
            || !contains(bounds(), lower) || !contains(bounds(), upper))
        {
            return false;
        }
        if (drawableColor(area.colorIndex))
        {
            selectCurveSmoothness(output);
            emitCircle(point, static_cast<Gint>(radius), area.colorIndex, output);
        }
        return true;
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        return drawScaledMarker(point, type, color, gks::nominalMarkerRadius, output);
    }

    bool drawScaledMarker(const Gpoint &point, Gint type, Gint color, Gfloat radius,
        std::string &output) override
    {
        const bool circle = type == GMK_CIRCLE && circles;
        if (type != GMK_DOT && !circle)
        {
            return false;
        }
        if (!drawableColor(color))
        {
            return true;
        }
        const Glimit page = bounds();
        const Gfloat margin = circle ? std::ceil(radius) : 0.0f;
        if (!(point.x >= page.xmin + margin && point.x <= page.xmax - margin
              && point.y >= page.ymin + margin && point.y <= page.ymax - margin)
            || (circle && radius < 1))
        {
            return false;
        }

        if (circle)
        {
            emitCircle(quantize(point), static_cast<Gint>(std::lround(radius)), color, output);
        }
        else
        {
            drawPoint(point, slots[color], output);
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        if (native)
        {
            const std::optional<AlphaLayout> alpha =
                layoutAlpha(text, transform, bounds(), serial.option32, extent);
            if (alpha && output && canWrite() && drawableColor(text.colorIndex))
            {
                writeAlpha(*alpha, text, *output);
            }
            return alpha.has_value();
        }

        const std::optional<gks::TekPlotterAlpha> label =
            gks::realizeTekPlotterAlpha(text, transform, bounds(), extent);
        if (!label)
        {
            return false;
        }
        if (output && canWrite() && drawableColor(text.colorIndex))
        {
            selectPen(text.colorIndex, *output);
            emitMove(label->origin, *output);
            output->push_back('\x1f');
            if (alphaSize.select({label->characters, label->lines}))
            {
                control("I" + std::to_string(label->characters) + ","
                    + std::to_string(label->lines) + "\r", *output);
            }
            if (alphaRotation.select(label->rotation))
            {
                control("J" + std::to_string(label->rotation) + "\r", *output);
            }
            if (alphaFont.select(label->font))
            {
                control("T" + std::to_string(label->font) + "\r", *output);
            }
            output->append(text.string);
            sheet.mark();
            position = {};
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform, std::string &output) override
    {
        gks::plotIndexedCells(array, transform, raster, nib,
            [&](const std::vector<Gpoint> &span, Gint slot) {
                drawPath(span, slot, output, GLN_SOLID, true);
            },
            [&](Gpoint point, Gint slot) { drawPoint(point, slot, output); },
            [&](Gint color) { return drawableColor(color) ? slots[color] : 0; });
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        gks::forEachPlotterFillSpan(area, transform, nib, [&](const std::vector<Gpoint> &span) {
            polyline(span, GLN_SOLID, area.colorIndex, output, 1);
        });
        return true;
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        if (!drawableColor(color))
        {
            return true;
        }
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            raster, nib, maxWidth, [&](const std::vector<Gpoint> &span) {
                gks::forEachClippedPolyline(span, bounds(), [&](const std::vector<Gpoint> &path) {
                    drawPath(path, color, output);
                });
            });
    }
    bool canWrite() const override { return sheet.canWrite(); }

    bool motionAvailable() const override { return canWrite(); }

    std::optional<Gint> motionPen(Gint color) const override
    {
        return drawableColor(color) ? std::optional<Gint>{slots[color]} : std::nullopt;
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!contains(bounds(), point))
        {
            return std::nullopt;
        }
        const Position address = quantize(point);
        return Gpoint{static_cast<Gfloat>(address[0]), static_cast<Gfloat>(address[1])};
    }

    Gfloat motionPadding() const override { return nib; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        if (type == GMK_DOT)
        {
            return gks::MotionMarker::Dot;
        }
        return type == GMK_CIRCLE && circles ? gks::MotionMarker::Unknown : gks::MotionMarker::Strokes;
    }

    std::array<Gpoint, 2> motionDot(const Gpoint &point) const override
    {
        const Position target = quantize(point);
        return {Gpoint{static_cast<Gfloat>(target[0] == 0 ? 1 : target[0] - 1),
                    static_cast<Gfloat>(target[1])},
            Gpoint{static_cast<Gfloat>(target[0]), static_cast<Gfloat>(target[1])}};
    }
    bool canClear() const override { return canWrite() && !sheet.marked(); }

    void clear(std::string &output) override
    {
        if (sheet.pending())
        {
            output.clear();
            sheet.discard();
            position.discardQueued();
            coordinates.reset();
            pen.discardQueued();
            lineMode.discardQueued();
            dashType.discardQueued();
            alphaSize.discardQueued();
            alphaRotation.discardQueued();
            alphaFont.discardQueued();
            alphaSlant.discardQueued();
            alphaRatio.discardQueued();
            glyphLoaded.discardQueued();
        }
    }

    void close(std::string &output) override
    {
        if (!canWrite())
        {
            return;
        }
        if (sheet.marked() || sheet.pending())
        {
            emitMove(position.current().value_or(Position{0, 0}), output);
            if (change.roll)
            {
                control("BF" + std::to_string(*change.roll) + "\r", output);
            }
            if (change.sheet || change.roll)
            {
                control("BC", output);
            }
        }
        control("F", output);
    }

private:
    void writeAlpha(const AlphaLayout &alpha, const gks::Text &text, std::string &output) const
    {
        // 070-2670-00, Figure 3-15. The opt-in profile reserves font 12.
        if (alpha.downloaded && glyphLoaded.select(true))
        {
            control("CZ12,0,48,0,88\r", output);
            control("CN12,A\r", output);
            control("X0,0\r", output);
            control("Y24,88\r", output);
            control("Y48,0\r", output);
            control("X8,32\r", output);
            control("Y40,32\r", output);
            control("CO\r", output);
        }
        selectPen(text.colorIndex, output);
        emitMove(alpha.origin, output);
        output.push_back('\x1f');
        if (!alphaRatio.current())
        {
            control("AJ0\r", output);
            control("BH1,1\r", output);
        }
        if (alphaRatio.select(alpha.ratio))
        {
            control("BI" + decimal(alpha.ratio, 1000) + ",1.63636\r", output);
        }
        if (alphaSize.select(alpha.size))
        {
            control("BZ" + std::to_string(alpha.size[0]) + "," + std::to_string(alpha.size[1]) + "\r", output);
        }
        if (alphaRotation.select(alpha.rotation))
        {
            control("J" + decimal(alpha.rotation, 10) + "\r", output);
        }
        if (alphaSlant.select(alpha.slant))
        {
            control("BG" + decimal(alpha.slant, 10) + "\r", output);
        }
        if (alphaFont.select(alpha.font))
        {
            control("T" + std::to_string(alpha.font) + "\r", output);
        }
        output.append(text.string);
        sheet.mark();
        position = {};
    }

    enum class Acknowledgement { Accepted, Rejected, Invalid };

    Acknowledgement blockReply(gks::TerminalByteSink &sink)
    {
        if (native)
        {
            const std::optional<gks::Tek4663Reply> reply = readAscii(sink);
            if (reply && reply->kind == gks::Tek4663ReplyKind::Accepted)
            {
                return Acknowledgement::Accepted;
            }
            return reply && reply->kind == gks::Tek4663ReplyKind::Rejected
                ? Acknowledgement::Rejected : Acknowledgement::Invalid;
        }
        gks::Tek4662Setup replySetup;
        replySetup.signature = serial.signature;
        replySetup.prompt = serial.prompt;
        replySetup.replyEnd = serial.ending.empty() ? gks::Tek4662ReplyEnd::None
            : serial.ending.size() == 1 ? gks::Tek4662ReplyEnd::Cr : gks::Tek4662ReplyEnd::CrEot;
        const std::optional<gks::Tek4662Reply> reply =
            gks::readTek4662Reply(sink, replyBytes, replySetup);
        if (!reply || !reply->messageEnd)
        {
            return Acknowledgement::Invalid;
        }
        if (reply->kind == gks::Tek4662ReplyKind::Accepted)
        {
            return Acknowledgement::Accepted;
        }
        return reply->kind == gks::Tek4662ReplyKind::Rejected
            ? Acknowledgement::Rejected : Acknowledgement::Invalid;
    }

    bool sendBlock(gks::TerminalByteSink &sink, std::string_view payload)
    {
        const std::string frame = gks::frameTekPlotterBlock(address, payload, serial.blockSize, false);
        for (Gint attempt = 0; attempt < 3; ++attempt)
        {
            if (!gks::writeTerminalBytes(sink, frame))
            {
                return false;
            }
            switch (blockReply(sink))
            {
            case Acknowledgement::Accepted: return true;
            case Acknowledgement::Rejected: break;
            case Acknowledgement::Invalid: return false;
            }
        }
        return false;
    }

    bool writeBlocks(gks::TerminalByteSink &sink, std::string_view bytes)
    {
        std::string off;
        control("F", off);
        const bool closing = bytes.size() >= off.size()
            && bytes.substr(bytes.size() - off.size()) == off;
        if (closing)
        {
            bytes.remove_suffix(off.size());
        }
        bool graph = graphOnWire;
        const std::optional<std::vector<std::string>> blocks =
            gks::splitTekPlotterBlocks(bytes, graph, serial.blockSize, native ? '\r' : '\x01');
        if (!blocks || !std::all_of(blocks->begin(), blocks->end(),
                [&](const std::string &payload) { return sendBlock(sink, payload); }))
        {
            return false;
        }
        graphOnWire = graph;
        return !closing || gks::writeTerminalBytes(sink, off);
    }

    std::optional<gks::Tek4663Reply> readAscii(gks::TerminalByteSink &sink)
    {
        if (serial.prompt && replyBytes.find(',') == std::string::npos
            && !gks::writeTerminalBytes(sink, {&serial.prompt, 1}))
        {
            return std::nullopt;
        }
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(30);
        do
        {
            if (const std::optional<gks::Tek4663Reply> reply =
                gks::takeTek4663Ascii(replyBytes, serial.signature, serial.ending))
            {
                return reply;
            }
            std::array<char, 64> bytes{};
            const gks::TerminalReadResult read = sink.readSome(bytes.data(), bytes.size());
            if (read.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (read.status != gks::TerminalReadStatus::Data || !read.count || read.count > bytes.size())
            {
                return std::nullopt;
            }
            replyBytes.append(bytes.data(), read.count);
        } while (std::chrono::steady_clock::now() < deadline);
        return std::nullopt;
    }

    std::optional<gks::Tek4663Reply> query(gks::TerminalByteSink &sink, std::string_view command)
    {
        std::string bytes;
        control(command, bytes);
        return gks::writeTerminalBytes(sink, bytes) ? readAscii(sink) : std::nullopt;
    }

    static bool dataTag(const std::optional<gks::Tek4663Reply> &reply, Gint tag)
    {
        return reply && reply->kind == gks::Tek4663ReplyKind::Data && reply->tag == tag;
    }

    bool verifyDevice(gks::TerminalByteSink &sink)
    {
        const std::optional<gks::Tek4663Reply> identity = query(sink, "Q");
        if (!dataTag(identity, 2) || identity->first != 4663)
        {
            return false;
        }
        const std::optional<gks::Tek4663Reply> status = query(sink, "O0\r");
        if (!dataTag(status, 2) || status->first < -32768 || status->first > 65535
            || std::trunc(status->first) != status->first)
        {
            return false;
        }
        const Gint flags = static_cast<Gint>(status->first) & 0xffff;
        const bool roll = (flags & 0x0400) != 0;
        if ((flags & 0x8207) || (change.roll && !roll) || (change.sheet && roll))
        {
            return false;
        }
        if (!serial.verify)
        {
            return true;
        }

        const std::optional<gks::Tek4663Reply> x = query(sink, "CV");
        const std::optional<gks::Tek4663Reply> y = dataTag(x, 0)
            ? readAscii(sink) : std::nullopt;
        return dataTag(y, 2) && x->first == 0 && y->first == 0
            && std::abs(x->second - (raster.x - 1)) <= 1
            && std::abs(y->second - (raster.y - 1)) <= 1;
    }

    bool finishPanel(gks::TerminalByteSink &sink)
    {
        for (int count = 0; count < 65; ++count)
        {
            const std::optional<gks::Tek4663Reply> reply = readAscii(sink);
            if (!reply || reply->kind != gks::Tek4663ReplyKind::Data)
            {
                return false;
            }
            if (reply->tag >= 2)
            {
                replyBytes.clear();
                return true;
            }
        }
        return false;
    }

    enum class InputPhase { Idle, Waiting, Trigger };

    using Position = std::array<Gint, 2>;

    static bool contains(const Glimit &page, Gpoint point)
    {
        return point.x >= page.xmin && point.x <= page.xmax
            && point.y >= page.ymin && point.y <= page.ymax;
    }

    Glimit bounds() const { return {0, raster.x - 1.0f, 0, raster.y - 1.0f}; }

    static Position quantize(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    static constexpr Gint nib = 3;
    static constexpr Gint maxWidth = 8;

    static bool drawableColor(Gint color) { return color > 0 && color < 3; }

    void selectPen(Gint color, std::string &output) const
    {
        selectPenSlot(slots[color], output);
    }

    void selectPenSlot(Gint slot, std::string &output) const
    {
        if (pen.select(slot))
        {
            control("BP" + std::to_string(slot) + "\r", output);
            position = {};
        }
    }

    void emitCircle(const Position &center, Gint radius, Gint color, std::string &output)
    {
        selectPen(color, output);
        selectLineMode(0, output);
        emitMove(center, output);
        sheet.mark();
        control("AC" + std::to_string(radius) + "\r", output);
        coordinates.reset();
        // The interpolator returns to its center; reestablish pen-up before drawing.
        position = {};
    }

    static Glimit deviceBounds(const Gtran &transform, const Glimit *clip)
    {
        Glimit area = transform.w;
        if (clip)
        {
            area = {std::max(area.xmin, clip->xmin), std::min(area.xmax, clip->xmax),
                std::max(area.ymin, clip->ymin), std::min(area.ymax, clip->ymax)};
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint lower = gks::mapWorkstationPoint({area.xmin, area.ymin}, transform, scale);
        const Gpoint upper = gks::mapWorkstationPoint({area.xmax, area.ymax}, transform, scale);
        return {lower.x, upper.x, lower.y, upper.y};
    }

    void selectCurveSmoothness(std::string &output)
    {
        if (smoothCurve.select(true))
        {
            control("BA0\r", output);
        }
    }

    void drawPoint(Gpoint point, Gint slot, std::string &output)
    {
        selectPenSlot(slot, output);
        sheet.mark();
        selectLineMode(3, output);
        const std::array<Gpoint, 2> dot = motionDot(point);
        const Position target = quantize(dot.back());
        emitMove(quantize(dot.front()), output);
        emitDraw(target, output);
        position.select(target);
    }

    void selectLineMode(Gint mode, std::string &output) const
    {
        if (lineMode.select(mode))
        {
            control("BL" + std::to_string(mode) + "\r", output);
        }
    }

    void selectDash(Gint type, std::string &output)
    {
        if (dashType.select(type))
        {
            std::string pattern = "BD";
            Gint length = 0;
            for (Gint element : gks::lineDashPattern(type))
            {
                if (length)
                {
                    pattern.push_back(',');
                }
                pattern.append(std::to_string(element));
                length += element;
            }
            control(pattern + "\r", output);
            control("BS" + std::to_string(length * nib) + "\r", output);
        }
    }

    std::string decimalDraws(Position previous, const std::vector<Position> &points,
        bool relative) const
    {
        std::string commands;
        if (relative)
        {
            control("BO1\r", commands);
        }
        std::string group{"Y"};
        const std::size_t limit = serial.blockSize
            ? static_cast<std::size_t>(serial.blockSize) : std::string::npos;
        for (const Position &next : points)
        {
            const Gint x = relative ? next[0] - previous[0] : next[0];
            const Gint y = relative ? next[1] - previous[1] : next[1];
            // A null numeric X denotes zero. Keep the separator explicit.
            const std::string pair = (x ? std::to_string(x) : std::string{}) + ',' + std::to_string(y);
            // Leave room for attention, address, point separator and CR.
            if (group.size() > 1 && group.size() + pair.size() + 4 > limit)
            {
                control(group + '\r', commands);
                group = "Y";
            }
            if (group.size() > 1)
            {
                group.push_back(',');
            }
            group.append(pair);
            previous = next;
        }
        control(group + '\r', commands);
        if (relative)
        {
            control("BO0\r", commands);
        }
        return commands;
    }

    void drawPath(const std::vector<Gpoint> &path, Gint color, std::string &output,
        Gint type = GLN_SOLID, bool physicalInk = false)
    {
        if (!canWrite() || path.size() < 2 || !drawableColor(color))
        {
            return;
        }
        const Position start = quantize(path.front());
        const auto firstDraw = std::find_if(path.begin() + 1, path.end(),
            [&](Gpoint point) { return quantize(point) != start; });
        if (firstDraw == path.end())
        {
            return;
        }
        selectPenSlot(physicalInk ? color : slots[color], output);
        sheet.mark();
        if (type == GLN_SOLID)
        {
            selectLineMode(0, output);
        }
        else
        {
            selectDash(type, output);
            selectLineMode(1, output);
        }
        if (position.select(start) || type != GLN_SOLID)
        {
            emitMove(start, output);
        }
        const bool combine = native && type == GLN_SOLID;
        std::vector<Position> decimalPoints;
        for (auto point = firstDraw; point != path.end(); ++point)
        {
            const Position next = quantize(*point);
            if (!position.select(next))
            {
                continue;
            }
            if (combine)
            {
                decimalPoints.push_back(next);
            }
            else
            {
                emitDraw(next, output);
            }
        }
        if (!decimalPoints.empty())
        {
            const std::string absolute = decimalDraws(start, decimalPoints, false);
            const std::string relative = decimalDraws(start, decimalPoints, true);
            output.append(relative.size() < absolute.size() ? relative : absolute);
        }
    }

    void emitMove(const Position &point, std::string &output) const
    {
        if (native)
        {
            vector('X', point, output);
        }
        else
        {
            output.push_back('\x1d');
            coordinates.reset();
            coordinates.append(point[0], point[1], output);
        }
    }

    void emitDraw(const Position &point, std::string &output) const
    {
        if (native)
        {
            vector('Y', point, output);
        }
        else
        {
            coordinates.append(point[0], point[1], output);
        }
    }

    void vector(char command, const Position &point, std::string &output) const
    {
        control(std::string(1, command) + std::to_string(point[0]) + ","
            + std::to_string(point[1]) + "\r", output);
    }

    void control(std::string_view command, std::string &output) const
    {
        gks::appendTekPlotterAddress(address, output);
        if (!native && !command.empty() && command.back() == '\r')
        {
            // In Formats 3 and 4, SOH terminates without a visible action.
            output.append(command.substr(0, command.size() - 1)).push_back('\x01');
        }
        else
        {
            output.append(command);
        }
    }

    const char address;
    const Gipoint raster;
    const bool native;
    mutable gks::TekCoordinateEncoder coordinates{true, true, true};
    const std::array<Gcobundl, 3> inks;
    const bool circles;
    const MediaChange change;
    const Connection serial;
    bool started = false;
    bool graphOnWire = false;
    std::string replyBytes;
    InputPhase inputPhase = InputPhase::Idle;
    Gimode inputMode = GREQUEST;
    bool stroke = false;
    Gint remainingPoints = 0;
    bool panel = false;
    bool drainPanel = false;
    bool inputPromptPending = false;
    bool inputPartial = false;
    std::chrono::steady_clock::time_point inputDeadline;
    std::array<Gint, 3> slots{0, 1, 2};
    mutable gks::PlotterSheet sheet;
    mutable gks::TerminalAttribute<Gint> pen;
    mutable gks::TerminalAttribute<Gint> lineMode;
    gks::TerminalAttribute<Gint> dashType;
    gks::TerminalAttribute<bool> smoothCurve;
    mutable gks::TerminalAttribute<Position> alphaSize;
    mutable gks::TerminalAttribute<Gint> alphaRotation;
    mutable gks::TerminalAttribute<Gint> alphaFont;
    mutable gks::TerminalAttribute<Gint> alphaRatio;
    mutable gks::TerminalAttribute<Gint> alphaSlant;
    mutable gks::TerminalAttribute<bool> glyphLoaded;
    mutable gks::TerminalAttribute<Position> position;
};
std::unique_ptr<gks::Workstation> openConfigured(std::unique_ptr<gks::TerminalByteSink> sink,
    const Connection &settings)
{
    if (!sink || (settings.duplex && !sink->supportsRead()))
    {
        return nullptr;
    }
    if (settings.flagging)
    {
        sink = std::make_unique<gks::TekPlotterFlaggedSink>(std::move(sink), std::chrono::seconds(30));
    }
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<Tek4663Protocol>(settings), settings.raster);
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4663(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    const std::optional<Connection> settings = parseConnection(path);
    if (!settings || (settings->duplex ? path.size() <= 7 : !isPlotterCapturePath(path)))
    {
        return nullptr;
    }
    return openConfigured(openTerminalByteStream(path.data()), *settings);
}

std::unique_ptr<gks::Workstation> gks::openTek4663WithSink(
    std::unique_ptr<TerminalByteSink> sink, std::string_view options)
{
    const std::optional<Connection> settings = parseConnection(options);
    if (!settings || (!options.empty() && options != "duplex:"))
    {
        return nullptr;
    }
    return openConfigured(std::move(sink), *settings);
}
