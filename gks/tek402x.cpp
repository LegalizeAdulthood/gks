#include <gks/character_terminal.h>
#include <gks/gdp.h>
#include <gks/tek402x.h>
#include <gks/tek402x_coordinates.h>
#include <gks/tek_coordinates.h>
#include <gks/plotter_raster.h>
#include <gks/raster_pattern.h>

#include <array>
#include <bitset>
#include <charconv>
#include <string>

namespace
{
constexpr Gint maximumWorkspaceRows = 33;
constexpr Gint characterGlyphHeight = 9;

struct CellLabel
{
    Gipoint origin;
    std::string text;
};

constexpr std::size_t vectorLineBytes = 72;
constexpr Gint maximumStrokeWidth = 32;

struct CrosshairInput
{
    GFunction function;
    Gimode mode;
    bool trigger = false;
    bool reported = false;
    bool ended = false;
};

template<std::size_t Count>
std::optional<std::array<Gint, Count>> reportFields(std::string_view text)
{
    std::array<Gint, Count> fields{};
    for (Gint &field : fields)
    {
        const std::size_t first = text.find_first_not_of(" ,");
        if (first == std::string_view::npos || text.size() - first < 3)
        {
            return std::nullopt;
        }
        text.remove_prefix(first);
        const char *const end = text.data() + 3;
        const std::from_chars_result digits = std::from_chars(text.data(), end, field);
        if (digits.ec != std::errc{} || digits.ptr != end || field < 0 || text.front() == '-')
        {
            return std::nullopt;
        }
        text.remove_prefix(3);
    }
    return text.find_first_not_of(' ') == std::string_view::npos
        ? std::optional<std::array<Gint, Count>>(fields) : std::nullopt;
}

char lineCode(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DOTTED: return '2';
    case GLN_DASHED: return '3';
    case GLN_DASHDOT: return '4';
    case GLN_LONG_DASHED: return '7';
    default: return '1';
    }
}


class Tek402xProtocol : public gks::TerminalProtocol
{
public:
    Tek402xProtocol(Gint rows, bool monochrome) : rows(rows), monochrome(monochrome)
    {
        for (std::size_t index = 0; index < palette.size(); ++index)
        {
            palette[index] = quantize(gks::tek4027Colors[index]);
        }
    }

    void open(std::string &output) override
    {
        output += "!WOR " + std::to_string(rows) + "\r";
        output += "!MON H K\r";
        output += "!GRA 1," + std::to_string(rows) + ",1,80\r";
        output += "!SHR N\r";
        if (!monochrome)
        {
            restorePalette(output);
        }
    }

    void clear(std::string &output) override
    {
        output += monochrome ? "!ERA G\r" : "!ERA G C7\r";
        beam.outputCompleted(false);
        occupied.reset();
        lastLabel.reset();
        patterns.clear();
    }

    void close(std::string &output) override { output += "!MON H K\r"; }
    void resynchronize(std::string &output) override
    {
        if (!monochrome)
        {
            output.push_back('\x1f');
        }
        output += "\r!MON H K\r!SHR N\r";
        if (!monochrome)
        {
            restorePalette(output);
            for (std::size_t index = 0; index < patterns.size(); ++index)
            {
                writePattern(index, output);
            }
        }
    }

    void outputCompleted(bool written) override
    {
        for (gks::TerminalAttribute<ColorLevels> &entry : devicePalette)
        {
            entry.outputCompleted(written);
        }
        selectedColor.outputCompleted(written);
        boundaryColor.outputCompleted(written);
        line.outputCompleted(written);
        beam.outputCompleted(written);
        if (!written)
        {
            occupied.set();
            lastLabel.reset();
        }
    }

    bool supportsVectorFill() const override { return true; }
    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform, Gint lineType,
        Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip,
            raster(), maximumStrokeWidth, [&](const gks::CellPixelRect &span) {
                const Gfloat y = static_cast<Gfloat>(raster().y - 1 - span.top);
                polyline({{static_cast<Gfloat>(span.left), y},
                    {static_cast<Gfloat>(span.right - 1), y}}, GLN_SOLID, color, output, 1);
            });
    }

    void polyline(const std::vector<Gpoint> &points, Gint type, Gint color, std::string &output,
        [[maybe_unused]] Gfloat width) override
    {
        if (monochrome && color == 0 && type != GLN_SOLID)
        {
            // Erase vectors have no dash mode. Erase the realized dash runs.
            gks::forEachDashedPolyline(points, type, [&](const std::vector<Gpoint> &run) {
                polyline(run, GLN_SOLID, color, output, 1);
            });
            return;
        }

        std::vector<Gipoint> coordinates;
        coordinates.reserve(points.size());
        for (Gpoint point : points)
        {
            coordinates.push_back(wirePoint(point));
        }
        const char mode = color == 0 && type == GLN_SOLID ? 'E' : lineCode(type);
        writeVectors(coordinates, mode, color, output);
    }

    bool drawMarker(const Gpoint &center, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }

        const Gipoint point = wirePoint(center);
        writeVectors({point, point}, color == 0 ? 'E' : 'P', color, output);
        return true;
    }

    bool supportsDotBatch() const override { return true; }

    void drawDots(const std::vector<Gpoint> &positions, Gint color, std::string &output) override
    {
        if (color == 0)
        {
            for (Gpoint point : positions)
            {
                drawMarker(point, GMK_DOT, color, output);
            }
            return;
        }
        std::vector<Gipoint> coordinates;
        coordinates.reserve(positions.size() + 1);
        coordinates.push_back(wirePoint(positions.front()));
        for (Gpoint point : positions)
        {
            coordinates.push_back(wirePoint(point));
        }
        writeVectors(coordinates, 'P', color, output);
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform, std::string &output) override
    {
        gks::plotIndexedCells(array, transform, raster(), 1,
            [&](const std::vector<Gpoint> &span, Gint index) {
                polyline(span, GLN_SOLID, index - 1, output, 1);
            },
            [&](Gpoint point, Gint index) { drawMarker(point, GMK_DOT, index - 1, output); },
            [&](Gint index) {
                if (index == 0)
                {
                    return 1;
                }
                return !monochrome && index > 0 && static_cast<std::size_t>(index) < palette.size()
                    ? index + 1 : 2;
            });
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }

    bool supportsContinuousRequest(GFunction request) const override
    {
        return request == GFN_REQUEST_STRING || request == GFN_REQUEST_CHOICE ||
            request == GFN_REQUEST_VALUATOR || (!monochrome && gks::usesGraphicsCursor(request));
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        output += "!MON H K\r!BUF N\r!ECH R\r!EOL 13\r";
        if (!monochrome && gks::usesGraphicsCursor(prompt.function))
        {
            crosshair = CrosshairInput{prompt.function, prompt.mode};
            if (prompt.initialPosition)
            {
                const Gipoint origin = wirePoint(*prompt.initialPosition);
                if ((origin.y & 31) != 31)
                {
                    moveBeam(origin, output);
                }
            }
            beam.outputCompleted(false);
            output += "!INK N\r!ENA\r";
            return;
        }
        if (prompt.echo != GECHO)
        {
            return;
        }
        switch (prompt.function)
        {
        case GFN_REQUEST_CHOICE: output += "Choice> "; break;
        case GFN_REQUEST_VALUATOR: output += "Value> "; break;
        default: output += "String> "; break;
        }
        echoInput(prompt.initialText, prompt.initialText.size(), output);
    }

    void pollInput(std::string &output) override
    {
        if (crosshair && crosshair->mode == GSAMPLE)
        {
            output += "!REP 03\r";
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (crosshair && std::exchange(crosshair->trigger, false))
        {
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (bytes.empty())
        {
            return std::nullopt;
        }
        if (std::exchange(dropGinEndOfLine, false) && bytes.front() == '\r')
        {
            bytes.erase(0, 1);
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (!crosshair)
        {
            return gks::TerminalProtocol::decodeInput(bytes, output);
        }
        if (bytes.front() != '!')
        {
            const std::optional<InputEvent> key = gks::decodeTerminalKey(bytes);
            return key && key->kind == InputEventKind::Break ? *key
                : InputEvent{InputEventKind::Idle, {}};
        }

        const std::size_t end = bytes.find_first_of(";\r");
        if (end == std::string::npos)
        {
            if (bytes.size() <= 48)
            {
                return std::nullopt;
            }
            bytes.erase(0, 1);
            return InputEvent{InputEventKind::Idle, {}};
        }

        const std::string record = bytes.substr(0, end);
        const bool complete = bytes[end] == ';';
        bytes.erase(0, end + 1);
        if (!complete)
        {
            return InputEvent{InputEventKind::Idle, {}};
        }
        const std::optional<InputEvent> event = decodeCrosshair(record);
        if (crosshair->reported && !bytes.empty() && bytes.front() == '\r')
        {
            crosshair->ended = true;
            bytes.erase(0, 1);
        }
        return event.value_or(InputEvent{InputEventKind::Idle, {}});
    }

    void echoInput(std::string_view text, std::size_t cursor, std::string &output) override
    {
        constexpr std::size_t monitorCapacity = 71;
        const std::size_t length = std::min(text.size(), monitorCapacity);
        output.append(monitorCursor, '\b');
        for (char value : text.substr(0, length))
        {
            output.push_back(value >= ' ' && value <= '~' && value != '!' ? value : '?');
        }
        const std::size_t used = std::max(length, monitorLength);
        output.append(used - length, ' ');
        monitorCursor = std::min(cursor, length);
        output.append(used - monitorCursor, '\b');
        monitorLength = length;
    }

    void endInput(std::string &output) override
    {
        if (crosshair)
        {
            dropGinEndOfLine = crosshair->reported && !crosshair->ended;
            output += "!DISA\r";
            crosshair.reset();
            beam.outputCompleted(false);
        }
        output += "\r!ECH L\r";
        monitorCursor = 0;
        monitorLength = 0;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform,
        Gextent &extent, std::string *output) const override
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || text.font.font != 1 || text.font.prec != GP_STRING ||
            text.path != GTP_RIGHT || text.alignment.ver != GAV_BOTTOM ||
            (text.alignment.hor != GAH_LEFT && text.alignment.hor != GAH_NORMAL) ||
            text.up.x != 0 || text.base.y != 0 || text.base.x <= 0 ||
            std::abs(text.up.y * scale - characterGlyphHeight) > 0.001f ||
            text.expansion != 1 || text.spacing != 0 || text.colorIndex != 1 ||
            text.string.empty() || text.string.size() > 60 ||
            !std::all_of(text.string.begin(), text.string.end(),
                [](char value) { return value >= ' ' && value <= '~' && value != '!'; }))
        {
            return false;
        }

        const Gpoint position = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const Gipoint origin = wirePoint(position);
        const Gint width = static_cast<Gint>(text.string.size()) * gks::tek402xCellWidth;
        if (!canPlaceLabel(text, transform, origin, position, width, scale))
        {
            return false;
        }
        const std::string_view delimiters{"/|#~^:?"};
        const std::size_t delimiterIndex = delimiters.find_first_not_of(text.string);
        if (delimiterIndex == std::string_view::npos)
        {
            return false;
        }

        const Gpoint from = text.anchor;
        const Gpoint right{from.x + width / scale, from.y};
        const Gfloat top = from.y + gks::tek402xCellHeight / scale;
        extent = {right, from, right, {right.x, top}, {from.x, top}};
        if (output)
        {
            if (!monochrome && (origin.y & 31) != 31)
            {
                // STRING uses the standard ASCII font colors C0 on C7.
                moveBeam(origin, *output);
            }
            else
            {
                writeVectors({origin, origin}, 'P', text.colorIndex, *output);
            }
            const char delimiter = delimiters[delimiterIndex];
            *output += "!STR ";
            output->push_back(delimiter);
            *output += text.string;
            output->push_back(delimiter);
            output->push_back('\r');
            markCells(origin, {origin.x + width - 1, origin.y});
            lastLabel = CellLabel{origin, text.string};
            beam.outputCompleted(false);
        }
        return true;
    }

    bool nativeGdpStroke(const gks::GdpPath &curve, const Gtran &transform,
        const gks::GdpStroke &stroke, const Glimit *clip, std::string &output) override
    {
        return curve.identifier == GGDP_ARC && stroke.width <= 1.0f && stroke.type == GLN_SOLID
            && drawNativeCircle(curve, transform, clip, stroke.color, false, output);
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform,
        const gks::FillArea &area, std::string &output) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHOLLOW && curve.identifier == GGDP_CIRCLE)
        {
            return drawNativeCircle(curve, transform, clip, area.colorIndex, false, output);
        }
        return area.interior == GSOLID && (curve.identifier == GGDP_CIRCLE || curve.identifier == GGDP_SECTOR)
            && drawNativeCircle(curve, transform, clip, area.colorIndex, true, output);
    }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (monochrome || area.curve || area.points.size() < 3 ||
            (area.interior != GSOLID && area.interior != GPATTERN))
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0))
        {
            return false;
        }
        std::vector<Gipoint> vertices;
        vertices.reserve(area.points.size());
        for (Gpoint point : area.points)
        {
            const Gpoint position = gks::mapWorkstationPoint(point, transform, scale);
            if (!inside(transform.w, point) || (area.clip && !inside(*area.clip, point)) ||
                !inside({0, raster().x - 1.0f, 0, raster().y - 1.0f}, position))
            {
                return false;
            }
            vertices.push_back(wirePoint(position));
        }

        std::optional<std::string> command = gks::encodeTek402xVectors(vertices, '!', beamPosition(), 0);
        if (!command || command->size() > vectorLineBytes)
        {
            return false;
        }
        const char *keyword = (*command)[1] == 'V' ? "POL" : "RPO";
        command->replace(1, 3, keyword);

        std::string color = colorCode(area.colorIndex);
        if (area.interior == GPATTERN)
        {
            const std::optional<std::size_t> pattern = nativePattern(area, transform, scale, output);
            if (!pattern)
            {
                return false;
            }
            color = "P" + std::to_string(*pattern);
        }
        selectFill(color, output);
        selectLine('1', output);
        output += *command;
        markPolygon(vertices);
        return true;
    }

    void setColor(Gint index, const Gcobundl &color, std::string &output) override
    {
        if (!monochrome && index >= 0 && static_cast<std::size_t>(index) < palette.size())
        {
            palette[index] = quantize(color);
            writePaletteEntry(index, output);
        }
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        if (monochrome || first < 0 || static_cast<std::size_t>(first) > palette.size() ||
            count > palette.size() - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Unavailable;
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            const ColorLevels &color = palette[first + index];
            colors[index] = {color[0] / 3.0f, color[1] / 3.0f, color[2] / 3.0f};
        }
        return gks::ColorRead::Complete;
    }

private:
    using ColorLevels = std::array<Gint, 3>;

    static ColorLevels quantize(const Gcobundl &color)
    {
        const auto level = [](Gfloat value) {
            return static_cast<Gint>(std::lround(std::clamp(value, 0.0f, 1.0f) * 3));
        };
        return {level(color.red), level(color.green), level(color.blue)};
    }

    static Gint terminalColor(Gint index)
    {
        return index == 0 ? 7 : index - 1;
    }

    static std::string colorCode(Gint index)
    {
        return "C" + std::to_string(terminalColor(index));
    }

    void writePaletteEntry(Gint index, std::string &output)
    {
        const ColorLevels &requested = palette[index];
        if (devicePalette[index].select(requested))
        {
            output += "!MIX " + colorCode(index) + " "
                + std::to_string((100 * requested[0] + 1) / 3) + ","
                + std::to_string((100 * requested[1] + 1) / 3) + ","
                + std::to_string((100 * requested[2] + 1) / 3) + "\r";
        }
    }

    void restorePalette(std::string &output)
    {
        for (Gint index = 0; index < static_cast<Gint>(palette.size()); ++index)
        {
            writePaletteEntry(index, output);
        }
    }

    Gipoint raster() const { return {gks::tek402xWidth, rows * gks::tek402xCellHeight}; }

    Gipoint wirePoint(Gpoint point) const
    {
        const Gipoint dimensions = raster();
        return {static_cast<Gint>(std::round(std::clamp(point.x, 0.0f, dimensions.x - 1.0f))),
            static_cast<Gint>(std::round(std::clamp(point.y, 0.0f, dimensions.y - 1.0f)))};
    }

    static std::size_t cellIndex(Gint column, Gint row)
    {
        return static_cast<std::size_t>(row * gks::tek402xColumns + column);
    }

    void markCells(Gipoint first, Gipoint last) const
    {
        const Gint left = std::min(first.x, last.x) / gks::tek402xCellWidth;
        const Gint right = std::max(first.x, last.x) / gks::tek402xCellWidth;
        const Gint bottom = std::min(first.y, last.y) / gks::tek402xCellHeight;
        const Gint top = std::max(first.y, last.y) / gks::tek402xCellHeight;
        for (Gint row = bottom; row <= top; ++row)
        {
            for (Gint column = left; column <= right; ++column)
            {
                occupied.set(cellIndex(column, row));
            }
        }
    }

    bool canPlaceLabel(const gks::Text &text, const Gtran &transform,
        Gipoint origin, Gpoint position, Gint width, Gfloat scale) const
    {
        if (std::abs(position.x - origin.x) > 0.001f || std::abs(position.y - origin.y) > 0.001f ||
            origin.x % gks::tek402xCellWidth || origin.y % gks::tek402xCellHeight ||
            origin.x + width > raster().x || origin.y + gks::tek402xCellHeight > raster().y)
        {
            return false;
        }
        const Gpoint upper{text.anchor.x + width / scale, text.anchor.y + gks::tek402xCellHeight / scale};
        const auto inside = [&](const Glimit &bounds) {
            return text.anchor.x >= bounds.xmin && text.anchor.y >= bounds.ymin
                && upper.x <= bounds.xmax && upper.y <= bounds.ymax;
        };
        if (!inside(transform.w) || (text.clip && !inside(*text.clip)))
        {
            return false;
        }
        if (lastLabel && lastLabel->origin.x == origin.x && lastLabel->origin.y == origin.y
            && lastLabel->text == text.string)
        {
            return true;
        }
        const Gint row = origin.y / gks::tek402xCellHeight;
        for (Gint x = origin.x; x < origin.x + width; x += gks::tek402xCellWidth)
        {
            if (occupied.test(cellIndex(x / gks::tek402xCellWidth, row)))
            {
                return false;
            }
        }
        return true;
    }

    void selectLine(char type, std::string &output) const
    {
        if (line.select(type))
        {
            output += "!LIN ";
            output.push_back(type);
            output.push_back('\r');
        }
    }

    std::optional<gks::InputEvent> decodeCrosshair(std::string_view record)
    {
        const auto position = [&](Gint x, Gint y) -> std::optional<gks::InputEvent> {
            if (x >= raster().x || y >= raster().y)
            {
                return std::nullopt;
            }
            return gks::InputEvent{gks::InputEventKind::Position,
                {static_cast<Gfloat>(x), static_cast<Gfloat>(y)}};
        };
        if (record.substr(0, 7) == "!ANS 03")
        {
            const std::optional<std::array<Gint, 3>> fields = reportFields<3>(record.substr(7));
            return fields && (*fields)[0] == 1 ? position((*fields)[1], (*fields)[2]) : std::nullopt;
        }
        if (record.substr(0, 7) != "!DAT 03")
        {
            return std::nullopt;
        }
        const std::optional<std::array<Gint, 4>> fields = reportFields<4>(record.substr(7));
        if (!fields || (*fields)[0] > 127)
        {
            return std::nullopt;
        }

        crosshair->reported = true;
        beam.outputCompleted(false);
        const Gint key = (*fields)[0];
        if (key == 3 || key == 27)
        {
            return gks::InputEvent{gks::InputEventKind::Break, {}};
        }
        const std::optional<gks::InputEvent> result = position((*fields)[1], (*fields)[2]);
        crosshair->trigger = result && crosshair->mode != GSAMPLE &&
            (crosshair->function != GFN_REQUEST_STROKE || key == '\r');
        return result;
    }

    bool drawNativeCircle(const gks::GdpPath &curve, const Gtran &transform,
        const Glimit *clip, Gint color, bool filled, std::string &output)
    {
        if (monochrome || crosshair || color == 0 || !gks::gdpBoundsWithin(curve, transform.w) ||
            (clip && !gks::gdpBoundsWithin(curve, *clip)))
        {
            return false;
        }
        const std::optional<gks::AxisAlignedGdp> circle = gks::axisAlignedGdp(curve);
        if (!circle || std::abs(circle->radiusX - circle->radiusY) > 0.0001)
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const double radius = circle->radiusX * scale;
        const Gipoint dimensions = raster();
        if (!(radius >= 1 && center.x - radius >= 0 && center.y - radius >= 0 &&
            center.x + radius < dimensions.x && center.y + radius < dimensions.y))
        {
            return false;
        }
        const Gipoint origin = wirePoint(center);
        const Gint roundedRadius = static_cast<Gint>(std::lround(radius));
        if ((origin.y & 31) == 31 || std::abs(radius - roundedRadius) > 0.001)
        {
            return false;
        }

        const double degrees = 180.0 / std::acos(-1.0);
        const double start = (circle->sweep >= 0 ? circle->start : circle->start + circle->sweep) * degrees;
        const double sweep = std::abs(circle->sweep) * degrees;
        const Gint startAngle = static_cast<Gint>(std::lround(start));
        const Gint span = static_cast<Gint>(std::lround(sweep));
        if (span <= 0 || std::abs(span - sweep) > 0.001 || std::abs(startAngle - start) > 0.001)
        {
            return false;
        }
        if (filled)
        {
            selectFill(colorCode(color), output);
        }
        else
        {
            selectColor(color, output);
        }
        selectLine('1', output);
        moveBeam(origin, output);
        if (filled)
        {
            output += "!INK N\r!ENA\r!PIE ";
        }
        else
        {
            output += "!CIR ";
        }
        output += std::to_string(roundedRadius);
        if (span != 360)
        {
            output += "," + std::to_string(startAngle) + "," + std::to_string(startAngle + span);
        }
        output.push_back('\r');
        if (filled)
        {
            output += "!DISA\r";
        }
        markPolygon({{origin.x - roundedRadius, origin.y - roundedRadius},
            {origin.x + roundedRadius, origin.y + roundedRadius}});
        return true;
    }

    static void moveBeam(Gipoint point, std::string &output)
    {
        // The first position in 4010 graph mode moves the beam with no mark.
        output.push_back('\x1d');
        gks::appendTekCoordinate(point.x, point.y, false, false, output);
        output.push_back('\x1f');
    }

    static bool inside(const Glimit &bounds, Gpoint point)
    {
        return point.x >= bounds.xmin && point.x <= bounds.xmax &&
            point.y >= bounds.ymin && point.y <= bounds.ymax;
    }

    std::optional<Gipoint> beamPosition() const
    {
        if (!beam.current())
        {
            return std::nullopt;
        }
        return Gipoint{(*beam.current())[0], (*beam.current())[1]};
    }

    void markPolygon(const std::vector<Gipoint> &vertices)
    {
        Gipoint lower = vertices.front();
        Gipoint upper = lower;
        for (Gipoint vertex : vertices)
        {
            lower.x = std::min(lower.x, vertex.x);
            lower.y = std::min(lower.y, vertex.y);
            upper.x = std::max(upper.x, vertex.x);
            upper.y = std::max(upper.y, vertex.y);
        }
        markCells(lower, upper);
        lastLabel.reset();
        beam.outputCompleted(false);
    }

    void selectFill(const std::string &color, std::string &output)
    {
        const bool changed = selectedColor.select(color);
        const bool boundaryChanged = boundaryColor.select(color);
        if (changed || boundaryChanged)
        {
            output += "!COL " + color + " " + color + "\r";
        }
    }

    void writePattern(std::size_t number, std::string &output) const
    {
        output += "!PAT P" + std::to_string(number) + patterns[number] + "\r";
    }

    std::optional<std::size_t> nativePattern(const gks::FillArea &area,
        const Gtran &transform, Gfloat scale, std::string &output)
    {
        if (!area.indexedPattern || gks::needsAffinePattern(area))
        {
            return std::nullopt;
        }
        const gks::RasterPattern tile = gks::realizeIndexedPattern(area, transform, scale, 0);
        if (tile.width != gks::tek402xCellWidth || tile.height != gks::tek402xCellHeight)
        {
            return std::nullopt;
        }
        const Gint background = gks::indexedPatternColor(*area.indexedPattern, tile, 0, 0);
        Gint foreground = background;
        std::array<unsigned, gks::tek402xCellHeight> rows{};
        for (Gint row = 0; row < gks::tek402xCellHeight; ++row)
        {
            const Gint displayY = gks::tek402xCellHeight - 1 - row;
            for (Gint column = 0; column < gks::tek402xCellWidth; ++column)
            {
                const Gint x = (column - tile.xOrigin % tile.width + tile.width) % tile.width;
                const Gint y = (-displayY - tile.yOrigin % tile.height + 2 * tile.height) % tile.height;
                const Gint index = gks::indexedPatternColor(*area.indexedPattern, tile, x, y);
                if (index != background)
                {
                    if (foreground != background && foreground != index)
                    {
                        return std::nullopt;
                    }
                    foreground = index;
                    rows[row] |= 1u << (gks::tek402xCellWidth - 1 - column);
                }
            }
        }
        std::string body = " " + colorCode(background) + " " + colorCode(foreground) + " ";
        for (unsigned bits : rows)
        {
            body += std::to_string(bits) + ",";
        }
        body.pop_back();
        const auto found = std::find(patterns.begin(), patterns.end(), body);
        if (found != patterns.end())
        {
            return static_cast<std::size_t>(found - patterns.begin());
        }
        constexpr std::size_t patternCapacity = 120;
        if (patterns.size() == patternCapacity)
        {
            return std::nullopt;
        }
        const std::size_t number = patterns.size();
        patterns.push_back(std::move(body));
        writePattern(number, output);
        return number;
    }

    void selectColor(Gint index, std::string &output) const
    {
        if (!monochrome && selectedColor.select(colorCode(index)))
        {
            output += "!COL " + colorCode(index) + "\r";
        }
    }

    void writeVectors(const std::vector<Gipoint> &points, char lineType, Gint color,
        std::string &output) const
    {
        const std::optional<std::string> command = gks::encodeTek402xVectors(
            points, '!', beamPosition(), vectorLineBytes);
        if (command)
        {
            if (lineType != 'E')
            {
                selectColor(color, output);
            }
            selectLine(lineType, output);
            output += *command;
            lastLabel.reset();
            for (std::size_t i = 1; i < points.size(); ++i)
            {
                markCells(lineType == 'P' ? points[i] : points[i - 1], points[i]);
            }
            beam.select({points.back().x, points.back().y});
        }
    }

    Gint rows;
    bool monochrome;
    std::array<ColorLevels, gks::tek4027Colors.size()> palette;
    std::array<gks::TerminalAttribute<ColorLevels>, gks::tek4027Colors.size()> devicePalette;
    std::optional<CrosshairInput> crosshair;
    bool dropGinEndOfLine = false;
    std::size_t monitorCursor = 0;
    std::size_t monitorLength = 0;
    mutable std::bitset<maximumWorkspaceRows * gks::tek402xColumns> occupied;
    mutable std::optional<CellLabel> lastLabel;
    mutable gks::TerminalAttribute<std::string> selectedColor;
    gks::TerminalAttribute<std::string> boundaryColor;
    std::vector<std::string> patterns;
    mutable gks::TerminalAttribute<char> line;
    mutable gks::TerminalAttribute<std::array<Gint, 2>> beam;
};

bool readOption(std::string_view &address, std::string_view prefix, Gint &value)
{
    address.remove_prefix(prefix.size());
    const std::size_t end = address.find(':');
    if (end == std::string_view::npos)
    {
        return false;
    }
    const char *const last = address.data() + end;
    const std::from_chars_result parsed = std::from_chars(address.data(), last, value);
    address.remove_prefix(end + 1);
    return parsed.ec == std::errc{} && parsed.ptr == last;
}
std::unique_ptr<gks::Workstation> openTek402xWithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, Gint rows, bool monochrome)
{
    if (rows < 2 || rows > maximumWorkspaceRows)
    {
        return nullptr;
    }

    return gks::openCharacterTerminal(std::move(sink), std::make_unique<Tek402xProtocol>(rows, monochrome),
        Gipoint{gks::tek402xWidth, rows * gks::tek402xCellHeight});
}

std::unique_ptr<gks::Workstation> openTek402x(const Gconn *connection, Gint rows, bool monochrome)
{
    if (!connection)
    {
        return nullptr;
    }

    std::string_view address{connection};
    // The 4025 needs graphics memory option 23, 24, 25, or 26. These
    // options affect available glyph storage. Cell dimensions are fixed.
    if (address.substr(0, 7) == "memory=")
    {
        Gint option = 0;
        if (!monochrome || !readOption(address, "memory=", option) || option < 23 || option > 26)
        {
            return nullptr;
        }
    }
    if (address.substr(0, 5) == "rows=" && !readOption(address, "rows=", rows))
    {
        return nullptr;
    }

    if (address.empty() || rows < 2 || rows > maximumWorkspaceRows)
    {
        return nullptr;
    }
    return openTek402xWithSink(gks::openTerminalByteStream(address.data()), rows, monochrome);
}
}

std::unique_ptr<gks::Workstation> gks::openTek4025(const Gconn *connection)
{
    return openTek402x(connection, tek4025DefaultRows, true);
}

std::unique_ptr<gks::Workstation> gks::openTek4027(const Gconn *connection)
{
    return openTek402x(connection, tek4027DefaultRows, false);
}

std::unique_ptr<gks::Workstation> gks::openTek4025WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint rows)
{
    return openTek402xWithSink(std::move(sink), rows, true);
}

std::unique_ptr<gks::Workstation> gks::openTek4027WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint rows)
{
    return openTek402xWithSink(std::move(sink), rows, false);
}
