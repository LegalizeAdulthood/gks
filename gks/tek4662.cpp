#include <gks/plotter_capture.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>
#include <gks/polyline.h>
#include <gks/tek_coordinates.h>
#include <gks/tek4662.h>
#include <gks/tek4662_gpib.h>
#include <gks/tek4662_serial.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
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

bool parseNumber(std::string_view &path, std::string_view prefix, Gint &value)
{
    if (!consumePrefix(path, prefix))
    {
        return true;
    }
    const std::size_t separator = path.find(':');
    if (separator == std::string_view::npos)
    {
        return false;
    }
    const char *end = path.data() + separator;
    const std::from_chars_result parsed = std::from_chars(path.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value < 1)
    {
        return false;
    }
    path.remove_prefix(separator + 1);
    return true;
}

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

bool validSetup(const gks::Tek4662Setup &setup)
{
    return setup.address >= 'A' && setup.address <= 'D'
        && (!setup.flagging || setup.option31)
        && (!setup.modifiedUnits || (setup.option31 && setup.firmware >= 5))
        && (setup.speed == 0 || (setup.option31 && setup.firmware >= 5
            && setup.speed >= 10 && setup.speed <= 570 && setup.speed % 10 == 0));
}

bool parseSetup(std::string_view &path, gks::Tek4662Setup &setup)
{
    if (consumePrefix(path, "address="))
    {
        if (path.size() < 2 || path[1] != ':')
        {
            return false;
        }
        setup.address = path.front();
        path.remove_prefix(2);
    }
    setup.option31 = consumePrefix(path, "option31:");
    if (setup.option31 && consumePrefix(path, "pens="))
    {
        for (std::size_t slot = 1; slot < setup.turretInks.size(); ++slot)
        {
            const char separator = slot + 1 == setup.turretInks.size() ? ':' : ',';
            const std::optional<Gcobundl> ink = gks::consumePlotterInk(path, separator);
            if (!ink)
            {
                return false;
            }
            setup.turretInks[slot] = *ink;
        }
    }
    if (consumePrefix(path, "ink="))
    {
        const std::optional<Gcobundl> ink = gks::consumePlotterInk(path, ':');
        if (!ink)
        {
            return false;
        }
        setup.ink = *ink;
    }
    if (!parseNumber(path, "firmware=", setup.firmware) || !parseNumber(path, "speed=", setup.speed))
    {
        return false;
    }
    setup.modifiedUnits = consumePrefix(path, "units=modified:");
    setup.flagging = consumePrefix(path, "flagging:");
    setup.verifyPage = consumePrefix(path, "verify:");
    setup.block = consumePrefix(path, "block:");
    setup.locator = consumePrefix(path, "locator:");
    setup.continuousLocator = consumePrefix(path, "locator-modes:");
    setup.locator = setup.locator || setup.continuousLocator;
    if (consumePrefix(path, "reply=none:"))
    {
        setup.replyEnd = gks::Tek4662ReplyEnd::None;
    }
    else if (consumePrefix(path, "reply=cr-eot:"))
    {
        setup.replyEnd = gks::Tek4662ReplyEnd::CrEot;
    }
    return parseReplyCharacter(path, "signature=", setup.signature)
        && parseReplyCharacter(path, "prompt=", setup.prompt) && validSetup(setup);
}

Gipoint plotterRaster(const gks::Tek4662Setup &setup, bool gpib = false)
{
    return setup.modifiedUnits || gpib ? Gipoint{3001, 2001} : gks::tek4662Raster;
}

class Tek4662Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4662Protocol(gks::Tek4662Setup setup, bool gpib = false) : setup(setup), gpib(gpib) {}

    void open(std::string &output) override
    {
        if (gpib)
        {
            return;
        }
        control("E", output);
        if (setup.modifiedUnits)
        {
            control("BV3\r", output);
        }
        if (setup.speed)
        {
            control("BY" + std::to_string(setup.speed) + "\r", output);
        }
        if (setup.block)
        {
            control("H125\r", output);
        }
    }

    bool writeOutput(gks::TerminalByteSink &sink, std::string_view bytes) override
    {
        if (!writeCommands(sink, bytes))
        {
            return false;
        }
        return !std::exchange(inputPromptPending, false)
            || gks::writeTerminalBytes(sink, {&setup.prompt, 1});
    }

    bool writeCommands(gks::TerminalByteSink &sink, std::string_view bytes)
    {
        if (opened && setup.block)
        {
            return writeBlocks(sink, bytes);
        }
        if (!gks::writeTerminalBytes(sink, bytes))
        {
            return false;
        }
        if (std::exchange(opened, true) || !setup.verifyPage)
        {
            return true;
        }
        std::string query;
        control("Q", query);
        if (!gks::writeTerminalBytes(sink, query))
        {
            return false;
        }
        const std::optional<gks::Tek4662Reply> reply = gks::readTek4662Reply(sink, replies, setup);
        return reply && reply->kind == gks::Tek4662ReplyKind::Size && reply->messageEnd
            && reply->first == (15 << 8) + 10
            && ((reply->second & 0x8000) != 0) == setup.option31
            && (!setup.firmware || (reply->second & 15) == setup.firmware);
    }

    bool supportsRequests() const override { return setup.locator; }
    bool supportsContinuousInput() const override { return setup.continuousLocator && !setup.block && !gpib; }
    bool staysArmedAfterTrigger() const override { return inputMode == GEVENT; }

    void pollInput(std::string &output) override
    {
        if (inputMode == GSAMPLE && inputPhase == InputPhase::Idle)
        {
            control("M", output);
            inputPhase = InputPhase::Waiting;
            inputDeadline = std::chrono::steady_clock::now() + setup.timeout;
            inputPromptPending = setup.prompt != 0;
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (!canWrite() || !setup.locator || prompt.function != GFN_REQUEST_LOCATOR)
        {
            return;
        }
        inputPartial = false;
        inputMode = prompt.mode;
        if (inputMode == GSAMPLE)
        {
            return;
        }
        std::optional<Position> starting = position.current();
        if (prompt.initialPosition && contains(bounds(), *prompt.initialPosition))
        {
            starting = quantize(*prompt.initialPosition);
        }
        position = {};
        if (starting)
        {
            moveTo(*starting, output);
        }
        if (gpib)
        {
            output.append(setup.gpibImmediate ? "G\r" : "T1\rC\r");
        }
        else
        {
            control("K", output);
        }
        inputPhase = InputPhase::Waiting;
        inputDeadline = std::chrono::steady_clock::now() + setup.timeout;
        inputPromptPending = setup.prompt != 0 && !setup.block;
    }

    std::optional<gks::InputEvent> decodeInput(std::string &incoming, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (inputPhase == InputPhase::Trigger)
        {
            inputPhase = inputMode == GEVENT ? InputPhase::Waiting : InputPhase::Done;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (inputPhase != InputPhase::Waiting)
        {
            return std::nullopt;
        }
        if (gpib)
        {
            const gks::Tek4662GpibPoint reply = gks::takeTek4662GpibPoint(incoming);
            inputPartial = !incoming.empty();
            if (reply.complete)
            {
                if (reply.endOfCall && !setup.gpibImmediate)
                {
                    turnOffPrompt(output);
                    inputPhase = InputPhase::Idle;
                    return InputEvent{InputEventKind::Break, {}};
                }
                if (reply.valid && contains(bounds(), reply.position))
                {
                    return acceptPoint(reply.position, output);
                }
                outputCompleted(false);
                return InputEvent{InputEventKind::Failed, {}};
            }
            return std::chrono::steady_clock::now() >= inputDeadline
                ? std::optional<InputEvent>{InputEvent{InputEventKind::Break, {}}} : std::nullopt;
        }
        const std::optional<gks::Tek4662Reply> reply = gks::takeTek4662Reply(incoming, setup);
        inputPartial = !incoming.empty();
        if (!reply)
        {
            if (inputMode != GEVENT && std::chrono::steady_clock::now() >= inputDeadline)
            {
                return InputEvent{InputEventKind::Break, {}};
            }
            return std::nullopt;
        }
        if (reply->kind == gks::Tek4662ReplyKind::Invalid)
        {
            outputCompleted(false);
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (reply->kind == gks::Tek4662ReplyKind::Status && inputMode != GSAMPLE)
        {
            turnOffPrompt(output);
            inputPhase = InputPhase::Done;
            return InputEvent{InputEventKind::Break, {}};
        }
        if (reply->kind != gks::Tek4662ReplyKind::Point)
        {
            return InputEvent{InputEventKind::Idle, {}};
        }
        const Gpoint point{static_cast<Gfloat>(reply->first), static_cast<Gfloat>(reply->second)};
        if (!contains(bounds(), point))
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        return acceptPoint(point, output);
    }

    gks::InputEvent acceptPoint(Gpoint point, std::string &output)
    {
        position = {};
        if (inputMode == GSAMPLE)
        {
            inputPhase = InputPhase::Idle;
        }
        else
        {
            if (inputMode == GREQUEST)
            {
                turnOffPrompt(output);
            }
            inputPhase = InputPhase::Trigger;
            inputPromptPending = inputMode == GEVENT && setup.prompt != 0;
        }
        return {gks::InputEventKind::Position, point};
    }

    void endInput(std::string &output) override
    {
        if (inputPartial || (inputPhase == InputPhase::Waiting && (gpib || inputMode == GSAMPLE)))
        {
            outputCompleted(false);
        }
        if (canWrite() && (inputMode == GEVENT
                || (inputMode == GREQUEST && inputPhase == InputPhase::Waiting)))
        {
            turnOffPrompt(output);
        }
        inputPartial = false;
        inputMode = GREQUEST;
        inputPhase = InputPhase::Idle;
        position = {};
    }

    void turnOffPrompt(std::string &output) const
    {
        if (gpib)
        {
            if (!setup.gpibImmediate)
            {
                output.append("T0\r");
            }
        }
        else
        {
            control("L", output);
        }
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint color,
        std::string &output, [[maybe_unused]] Gfloat width) override
    {
        gks::forEachClippedPolyline(points, bounds(), [&](const std::vector<Gpoint> &path) {
            gks::forEachDashedPolyline(path, lineType,
                [&](const std::vector<Gpoint> &run) { drawPath(run, color, output); },
                static_cast<Gfloat>(nib()));
        });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Glimit page = bounds();
        if (!canWrite() || !drawableColor(color) || !contains(page, point))
        {
            return true;
        }
        if (setup.stationaryDot && !gpib)
        {
            selectPen(color, output);
            const Position target = quantize(point);
            moveTo(target, output);
            output.append("\x1d\x07");
            address(target, output);
            sheet.mark();
        }
        else
        {
            const Gfloat x = std::clamp(point.x - 1.0f, 0.0f, page.xmax - 2.0f);
            drawPath({{x, point.y}, {x + 2.0f, point.y}}, color, output);
        }
        return true;
    }

    std::optional<Gint> realizableColorCount() const override { return activeColors(); }

    void setColor(Gint index, const Gcobundl &color, [[maybe_unused]] std::string &output) override
    {
        if (setup.option31 && drawableColor(index))
        {
            slots[index] = gks::nearestPlotterInk(color, setup.turretInks);
        }
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        const std::size_t size = static_cast<std::size_t>(activeColors());
        if (first < 0 || static_cast<std::size_t>(first) > size
            || count > size - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Unavailable;
        }
        for (std::size_t offset = 0; offset < count; ++offset)
        {
            const std::size_t index = static_cast<std::size_t>(first) + offset;
            colors[offset] = setup.option31 ? setup.turretInks[slots[index]]
                : (index == 0 ? gks::tek4662StandardInks[0] : setup.ink);
        }
        return gks::ColorRead::Complete;
    }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<Alpha> label = gpib ? std::nullopt : realizeAlpha(text, transform, extent);
        if (!label)
        {
            return false;
        }
        if (output && canWrite() && drawableColor(text.colorIndex))
        {
            selectPen(text.colorIndex, *output);
            writeLabel(text, *label, *output);
            sheet.mark();
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform, std::string &output) override
    {
        gks::plotIndexedCells(array, transform, raster(), nib(),
            [&](const std::vector<Gpoint> &span, Gint color) { drawPath(span, color, output); },
            [&](Gpoint point, Gint color) { drawMarker(point, GMK_DOT, color, output); },
            [&](Gint color) { return cellInk(color); });
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        gks::forEachPlotterFillSpan(area, transform, nib(), [&](const std::vector<Gpoint> &span) {
            polyline(span, GLN_SOLID, area.colorIndex, output, 1.0f);
        });
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint type, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, type, width, clip,
            raster(), nib(), gks::tek4662MaxLineWidth,
            [&](const std::vector<Gpoint> &span) { drawPath(span, color, output); });
    }

    void outputCompleted(bool written) override
    {
        position.outputCompleted(written);
        alphaSize.outputCompleted(written);
        alphaFont.outputCompleted(written);
        alphaRotation.outputCompleted(written);
        selectedPen.outputCompleted(written);
        sheet.outputCompleted(written);
    }

    bool canWrite() const override { return sheet.canWrite(); }
    bool canClear() const override { return canWrite() && !sheet.marked(); }

    void clear(std::string &output) override
    {
        if (sheet.pending())
        {
            output.clear();
            sheet.discard();
            position.discardQueued();
            selectedPen.discardQueued();
            alphaSize.discardQueued();
            alphaFont.discardQueued();
            alphaRotation.discardQueued();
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
            emitMove(position.current().value_or(Position{}), output);
        }
        if (selectedPen.current())
        {
            control("BP0\r", output);
        }
        if (!gpib)
        {
            control("F", output);
        }
    }
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    bool sendBlock(gks::TerminalByteSink &sink, std::string_view payload)
    {
        const std::string frame = gks::frameTek4662Block(setup.address, payload);
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            if (!gks::writeTerminalBytes(sink, frame))
            {
                return false;
            }
            const std::optional<gks::Tek4662Reply> reply = gks::readTek4662Reply(sink, replies, setup);
            if (!reply || !reply->messageEnd)
            {
                return false;
            }
            if (reply->kind == gks::Tek4662ReplyKind::Accepted)
            {
                return true;
            }
            if (reply->kind != gks::Tek4662ReplyKind::Rejected)
            {
                return false;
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
        const std::optional<std::vector<std::string>> payloads = gks::splitTek4662Blocks(bytes, graph);
        if (!payloads || !std::all_of(payloads->begin(), payloads->end(),
                [&](const std::string &payload) { return sendBlock(sink, payload); }))
        {
            return false;
        }
        graphOnWire = graph;
        return !closing || gks::writeTerminalBytes(sink, off);
    }

    using Position = std::array<Gint, 2>;

    Gipoint raster() const { return plotterRaster(setup, gpib); }
    Gint nib() const { return setup.modifiedUnits || gpib ? 2 : gks::tek4662Nib; }

    Glimit bounds() const
    {
        const Gipoint size = raster();
        return {0, size.x - 1.0f, 0, size.y - 1.0f};
    }

    static bool contains(const Glimit &clip, Gpoint point)
    {
        return point.x >= clip.xmin && point.x <= clip.xmax
            && point.y >= clip.ymin && point.y <= clip.ymax;
    }

    static Position quantize(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    void address(const Position &point, std::string &output) const
    {
        gks::appendTekCoordinate(point[0], point[1], true, false, output);
    }

    Gint activeColors() const { return setup.option31 ? 9 : 2; }

    bool drawableColor(Gint color) const { return color > 0 && color < activeColors(); }

    Gint cellInk(Gint color) const
    {
        if (!drawableColor(color))
        {
            return 0;
        }
        const auto last = slots.begin() + color;
        return static_cast<Gint>(std::find(slots.begin() + 1, last, slots[color]) - slots.begin());
    }

    void selectPen(Gint color, std::string &output) const
    {
        if (setup.option31 && selectedPen.select(slots[color]))
        {
            control("BP" + std::to_string(slots[color]) + "\r", output);
            position = {};
        }
    }

    void moveTo(const Position &point, std::string &output) const
    {
        if (position.select(point))
        {
            emitMove(point, output);
        }
    }

    void drawPath(const std::vector<Gpoint> &path, Gint color, std::string &output)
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
        selectPen(color, output);
        moveTo(start, output);
        sheet.mark();
        for (auto point = firstDraw; point != path.end(); ++point)
        {
            const Position next = quantize(*point);
            if (position.select(next))
            {
                emitDraw(next, output);
            }
        }
    }

    struct Alpha
    {
        Position origin;
        Gint characters;
        Gint lines;
        Gint rotation;
        Gint font;
    };

    static std::optional<Gint> alphaAngle(const gks::Text &text)
    {
        if (text.base.x > 0 && text.base.y == 0 && text.up.x == 0 && text.up.y > 0)
        {
            return 0;
        }
        if (text.base.x == 0 && text.base.y > 0 && text.up.x < 0 && text.up.y == 0)
        {
            return 90;
        }
        if (text.base.x < 0 && text.base.y == 0 && text.up.x == 0 && text.up.y < 0)
        {
            return 180;
        }
        if (text.base.x == 0 && text.base.y < 0 && text.up.x > 0 && text.up.y == 0)
        {
            return 270;
        }
        return std::nullopt;
    }

    static bool alphaGlyph(char value, Gint font)
    {
        if (font == 0)
        {
            return value >= ' ' && value <= '~';
        }
        // Use the alphanumerics common to the old and new resident tables.
        return value == ' ' || (value >= '0' && value <= '9')
            || (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
    }

    std::optional<Alpha> realizeAlpha(const gks::Text &text, const Gtran &transform,
        Gextent &extent) const
    {
        const std::optional<Gint> angle = alphaAngle(text);
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat height = std::hypot(text.up.x, text.up.y) * scale;
        if (!angle || !(scale > 0) || !(height >= 2 && height <= 512)
            || text.font.font < 1 || text.font.font > 7 || text.font.prec != GP_STRING
            || text.path != GTP_RIGHT || text.alignment.ver != GAV_BOTTOM
            || text.expansion != 1 || text.spacing != 0 || text.string.empty()
            || text.string.size() > 96)
        {
            return std::nullopt;
        }
        const Gint font = text.font.font - 1;
        if (!std::all_of(text.string.begin(), text.string.end(),
                [font](char value) { return alphaGlyph(value, font); }))
        {
            return std::nullopt;
        }

        const Gint characters = static_cast<Gint>(std::lround(height * 0.9f));
        const Gint lines = static_cast<Gint>(std::lround(height * 18.0f / 11.0f));
        const Gfloat advance = static_cast<Gfloat>(text.string.size() * characters);
        const Gfloat glyphHeight = lines * (11.0f / 18.0f);
        const Gfloat offset = text.alignment.hor == GAH_CENTER ? advance / 2
            : (text.alignment.hor == GAH_RIGHT ? advance : 0.0f);
        static constexpr Gpoint axes[]{{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        const Gpoint direction = axes[*angle / 90];
        const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
        if (!std::isfinite(anchor.x) || !std::isfinite(anchor.y))
        {
            return std::nullopt;
        }
        const Gpoint origin{std::round(anchor.x - offset * direction.x),
            std::round(anchor.y - offset * direction.y)};
        const auto at = [&](Gfloat along, Gfloat up) -> Gpoint {
            return {origin.x + along * direction.x - up * direction.y,
                origin.y + along * direction.y + up * direction.x};
        };
        std::array<Gpoint, 4> corners{origin, at(advance, 0), at(advance, glyphHeight), at(0, glyphHeight)};
        const Glimit page = bounds();
        for (Gpoint &point : corners)
        {
            if (!contains(page, point))
            {
                return std::nullopt;
            }
            point = {transform.w.xmin + (point.x - transform.v.xmin) / scale,
                transform.w.ymin + (point.y - transform.v.ymin) / scale};
            if (!contains(transform.w, point) || (text.clip && !contains(*text.clip, point)))
            {
                return std::nullopt;
            }
        }
        extent = {corners[1], corners[0], corners[1], corners[2], corners[3]};
        return Alpha{quantize(origin), characters, lines, *angle, font};
    }

    void writeLabel(const gks::Text &text, const Alpha &label, std::string &output) const
    {
        output.push_back('\x1d');
        address(label.origin, output);
        output.push_back('\x1f');
        if (alphaSize.select({label.characters, label.lines}))
        {
            control("I" + std::to_string(label.characters) + "," + std::to_string(label.lines) + "\r", output);
        }
        if (alphaRotation.select(label.rotation))
        {
            control("J" + std::to_string(label.rotation) + "\r", output);
        }
        if (alphaFont.select(label.font))
        {
            control("T" + std::to_string(label.font) + "\r", output);
        }
        output.append(text.string);
        position = {};
    }

    static std::string gdu(Gint steps)
    {
        std::string number = std::to_string(steps / 20);
        const Gint hundredths = (steps % 20) * 5;
        if (hundredths)
        {
            number.push_back('.');
            number.push_back(static_cast<char>('0' + hundredths / 10));
            if (hundredths % 10 != 0)
            {
                number.push_back(static_cast<char>('0' + hundredths % 10));
            }
        }
        return number;
    }

    static void gpibVector(char command, const Position &point, std::string &output)
    {
        output.push_back(command);
        output.append(gdu(point[0])).push_back(',');
        output.append(gdu(point[1])).push_back('\r');
    }

    void emitMove(const Position &point, std::string &output) const
    {
        if (gpib)
        {
            gpibVector('M', point, output);
        }
        else
        {
            output.push_back('\x1d');
            address(point, output);
        }
    }

    void emitDraw(const Position &point, std::string &output) const
    {
        if (gpib)
        {
            gpibVector('D', point, output);
        }
        else
        {
            address(point, output);
        }
    }

    void control(std::string_view command, std::string &output) const
    {
        if (gpib)
        {
            output.append(command);
            return;
        }
        output.push_back('\x1b');
        output.push_back(setup.address);
        if (!command.empty() && command.back() == '\r')
        {
            // SUB terminates the argument without a reprocessed Alpha CR.
            output.append(command.substr(0, command.size() - 1)).push_back('\x1a');
        }
        else
        {
            output.append(command);
        }
    }

    const gks::Tek4662Setup setup;
    const bool gpib;
    std::string replies;
    bool opened = false;
    bool graphOnWire = false;
    enum class InputPhase { Idle, Waiting, Trigger, Done };
    InputPhase inputPhase = InputPhase::Idle;
    Gimode inputMode = GREQUEST;
    std::chrono::steady_clock::time_point inputDeadline;
    bool inputPromptPending = false;
    bool inputPartial = false;
    mutable gks::PlotterSheet sheet;
    mutable gks::TerminalAttribute<Position> position;
    mutable gks::TerminalAttribute<Position> alphaSize;
    mutable gks::TerminalAttribute<Gint> alphaFont;
    mutable gks::TerminalAttribute<Gint> alphaRotation;
    mutable gks::TerminalAttribute<Gint> selectedPen;
    std::array<Gint, 9> slots{0, 1, 2, 3, 4, 5, 6, 7, 8};
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4662(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    Tek4662Setup setup;
    if (!parseSetup(path, setup))
    {
        return nullptr;
    }
    const bool duplex = path.substr(0, 7) == "duplex:";
    if (!duplex && (setup.flagging || setup.verifyPage || setup.block || setup.locator
        || !isPlotterCapturePath(path)))
    {
        return nullptr;
    }
    return openTek4662WithSink(openTerminalByteStream(path.data()), setup);
}

std::unique_ptr<gks::Workstation> gks::openTek4662WithSink(
    std::unique_ptr<TerminalByteSink> sink, Tek4662Setup setup)
{
    if (!validSetup(setup))
    {
        return nullptr;
    }
    if ((setup.verifyPage || setup.block || setup.locator) && (!sink || !sink->supportsRead()))
    {
        return nullptr;
    }
    if (setup.flagging)
    {
        if (!sink || !sink->supportsRead())
        {
            return nullptr;
        }
        sink = std::make_unique<Tek4662FlaggedSink>(std::move(sink), setup.timeout);
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4662Protocol>(setup),
        plotterRaster(setup));
}

std::unique_ptr<gks::Workstation> gks::openTek4662WithController(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa, Tek4662Setup setup)
{
    if (!validSetup(setup) || setup.flagging || setup.block || setup.verifyPage
        || setup.modifiedUnits || setup.speed || setup.prompt)
    {
        return nullptr;
    }
    return openCharacterTerminal(openTek4662GpibStream(std::move(controller), address, msa),
        std::make_unique<Tek4662Protocol>(setup, true), plotterRaster(setup, true));
}
