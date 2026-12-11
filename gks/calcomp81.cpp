#include <gks/calcomp81.h>
#include <gks/segment_motion.h>
#include <gks/calcomp81_text.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <thread>
#include <utility>

namespace
{
struct CalcompLabel
{
    Gpoint origin;
    Gpoint advance;
    std::array<Gint, 3> attributes;
    Gint font;
};

bool inside(Gpoint point, const Glimit &bounds)
{
    return point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax;
}

std::optional<CalcompLabel> realizeLabel(const gks::Text &text, const Gtran &transform,
    Gipoint grid, bool fonts, Gextent &extent)
{
    const Gint requested = text.font.font;
    const bool alternate = fonts && requested <= GTXF_CALCOMP81_FONT1
        && requested >= GTXF_CALCOMP81_FONT4;
    if ((requested != 1 && !alternate) || (text.font.prec != GP_STRING && text.font.prec != GP_CHAR)
        || text.path != GTP_RIGHT || text.spacing != 0
        || (text.alignment.ver != GAV_BASE && text.alignment.ver != GAV_BOTTOM
            && text.alignment.ver != GAV_NORMAL)
        || text.string.empty() || text.string.size() > 128
        || !std::all_of(text.string.begin(), text.string.end(),
            [&](char value) {
                return alternate ? (value == ' ' || (value >= 'A' && value <= 'Z')
                    || (value >= 'a' && value <= 'z') || (value >= '0' && value <= '9'))
                    : value >= ' ' && value <= '~';
            }))
    {
        return std::nullopt;
    }

    constexpr Gfloat pi = 3.14159265358979323846f;
    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat width = std::hypot(text.base.x, text.base.y) * scale * 0.6f * text.expansion;
    const Gfloat height = std::hypot(text.up.x, text.up.y) * scale;
    if (!(width >= 6 && width <= 1500 && height >= 6 && height <= 1500)
        || !std::isfinite(text.base.x) || !std::isfinite(text.base.y))
    {
        return std::nullopt;
    }
    const Gint columns = static_cast<Gint>(width) / 6 * 6;
    const Gint rows = static_cast<Gint>(height) / 6 * 6;
    const Gfloat direction = std::atan2(text.base.y, text.base.x) * 180 / pi;
    const Gint degrees = (static_cast<Gint>(std::lround(direction)) + 360) % 360;
    const Gfloat theta = degrees * pi / 180;
    const Gfloat cosine = std::abs(std::cos(theta)) < 0.00001f ? 0 : std::cos(theta);
    const Gfloat sine = std::abs(std::sin(theta)) < 0.00001f ? 0 : std::sin(theta);
    const Gfloat facing = text.up.y * cosine - text.up.x * sine;
    const Gfloat shear = text.up.x * cosine + text.up.y * sine;
    if (!(facing > 0 && std::abs(shear) <= facing * 0.01f))
    {
        return std::nullopt;
    }

    const Gfloat span = static_cast<Gfloat>(text.string.size()) * columns;
    const Gfloat alignment = text.alignment.hor == GAH_CENTER ? span / 2
        : (text.alignment.hor == GAH_RIGHT ? span : 0);
    const Gfloat descent = rows / 3.0f;
    const Gfloat lift = text.alignment.ver == GAV_BOTTOM ? descent : 0;
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gpoint origin{std::trunc(anchor.x - alignment * cosine - lift * sine),
        std::trunc(anchor.y - alignment * sine + lift * cosine)};
    const auto at = [&](Gfloat x, Gfloat y) {
        return Gpoint{origin.x + x * cosine - y * sine, origin.y + x * sine + y * cosine};
    };
    const auto world = [&](Gpoint point) {
        return Gpoint{transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
    };
    const Glimit paper{0, grid.x - 1.0f, 0, grid.y - 1.0f};
    const Gpoint corners[]{at(0, -descent), at(span, -descent), at(span, rows), at(0, rows)};
    for (Gpoint corner : corners)
    {
        if (!inside(corner, paper) || !inside(world(corner), transform.w)
            || (text.clip && !inside(world(corner), *text.clip)))
        {
            return std::nullopt;
        }
    }
    extent = {world(at(span, 0)), world(corners[0]), world(corners[1]),
        world(corners[2]), world(corners[3])};
    const Gint font = alternate ? 1 + GTXF_CALCOMP81_FONT1 - requested : 0;
    return CalcompLabel{origin, {columns * cosine, columns * sine}, {rows, degrees, columns}, font};
}

class Calcomp81FrameSink : public gks::TerminalByteSink
{
public:
    explicit Calcomp81FrameSink(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink)) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        const Block payload = encodeBlock(bytes);
        if (!payload.consumed)
        {
            return {0, true};
        }
        std::string frame = "\x01P ";
        if (first)
        {
            frame.append("& 17 13 255 0 13 0 0 65 71 ");
        }
        frame.append(payload.commands);
        if (!gks::writeTerminalBytes(*sink, frame) || !awaitReady()
            || !gks::writeTerminalBytes(*sink, "\x03"))
        {
            return {0, true};
        }
        first = false;
        return {payload.consumed, false};
    }

private:
    using Clock = std::chrono::steady_clock;

    bool awaitReady()
    {
        const Clock::time_point deadline = Clock::now() + std::chrono::seconds(3);
        while (Clock::now() < deadline)
        {
            if (!gks::writeTerminalBytes(*sink, "\x11\r"))
            {
                return false;
            }
            const std::optional<char> status = readByte(deadline);
            if (!status || (*status != 'A' && *status != 'G') || readByte(deadline) != '\r')
            {
                return false;
            }
            // The Starlink profile uses A for low occupancy and G for full.
            if (*status == 'A')
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    std::optional<char> readByte(Clock::time_point deadline)
    {
        while (Clock::now() < deadline)
        {
            char value = 0;
            const gks::TerminalReadResult result = sink->readSome(&value, 1);
            if (result.status == gks::TerminalReadStatus::Timeout)
            {
                continue;
            }
            if (result.status != gks::TerminalReadStatus::Data || result.count != 1)
            {
                return std::nullopt;
            }
            return value;
        }
        return std::nullopt;
    }

    using Address = std::array<std::string_view, 2>;

    struct Block
    {
        std::string commands;
        std::size_t consumed = 0;
    };

    static std::string encodeCommand(std::string_view command, std::optional<Address> &previous)
    {
        const std::size_t separator = command.find('/');
        if (command.size() < 5 || command.substr(command.size() - 2) != "K "
            || separator == 0 || separator >= command.size() - 3)
        {
            if (command != "H " && command != "I ")
            {
                previous.reset();
            }
            return std::string(command);
        }
        const Address next{command.substr(0, separator),
            command.substr(separator + 1, command.size() - separator - 3)};
        std::string encoded;
        if (previous && *previous != next)
        {
            if ((*previous)[0] != next[0])
            {
                encoded.append(next[0]);
            }
            encoded.push_back('/');
            if ((*previous)[1] != next[1])
            {
                encoded.append(next[1]);
            }
            encoded.append("K ");
        }
        else
        {
            encoded.assign(command);
        }
        previous = next;
        return encoded;
    }

    static Block encodeBlock(std::string_view bytes)
    {
        constexpr std::size_t limit = 64;
        Block block;
        // Starlink's GK0CPA invalidates both axes at a frame boundary.
        std::optional<Address> previous;
        while (block.consumed < bytes.size())
        {
            const char terminator = bytes[block.consumed] == 'B' ? '\r' : ' ';
            const std::size_t end = bytes.find(terminator, block.consumed);
            if (end == std::string_view::npos)
            {
                break;
            }
            const std::string_view command = bytes.substr(block.consumed, end + 1 - block.consumed);
            const std::string encoded = encodeCommand(command, previous);
            if (block.commands.size() + encoded.size() > limit)
            {
                break;
            }
            block.commands.append(encoded);
            block.consumed = end + 1;
        }
        return block;
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    bool first = true;
};

class Calcomp81Protocol : public gks::TerminalProtocol, public gks::SegmentMotionDevice
{
public:
    Calcomp81Protocol(Gipoint grid, gks::Calcomp81Media media, bool framed, bool fonts)
        : grid(grid), media(media), framed(framed), fonts(fonts), viewportWidth(grid.x - 1.0f) {}

    void open(std::string &output) override
    {
        output.append("L0,5 H F0 0/0K ");
        pattern.select(0);
        pen.select(0);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        if (devicePoints.size() < 2 || !selectPen(color, output))
        {
            return;
        }
        if (lineType == GLN_LONG_DASHED)
        {
            gks::forEachDashedPolyline(devicePoints, lineType,
                [&](const std::vector<Gpoint> &run) { polyline(run, GLN_SOLID, color, output, 1); },
                static_cast<Gfloat>(gks::calcomp81NibUnits));
            return;
        }
        selectPattern(lineType, output);
        move(devicePoints.front(), output);
        output.append("I ");
        for (std::size_t index = 1; index < devicePoints.size(); ++index)
        {
            move(devicePoints[index], output);
        }
        output.append("H ");
    }

    bool drawMarker(const Gpoint &point, Gint marker, Gint color, std::string &output) override
    {
        if (marker != GMK_DOT)
        {
            return false;
        }
        if (selectPen(color, output))
        {
            selectPattern(GLN_SOLID, output);
            move(point, output);
            output.append("I H ");
        }
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<CalcompLabel> label = realizeLabel(text, transform, grid, fonts, extent);
        if (!label)
        {
            return false;
        }
        if (output && selectPen(text.colorIndex, *output))
        {
            if (labelFont.select(label->font))
            {
                output->append("#").append(std::to_string(label->font)).push_back(' ');
            }
            if (labelAttributes.select(label->attributes))
            {
                const std::array<Gint, 3> &size = label->attributes;
                output->append("Z").append(std::to_string(size[0])).push_back(',');
                output->append(std::to_string(size[1])).push_back(',');
                output->append(std::to_string(size[2])).push_back(' ');
            }
            for (std::size_t index = 0; index < text.string.size(); ++index)
            {
                const Gfloat offset = static_cast<Gfloat>(index);
                move({label->origin.x + offset * label->advance.x,
                    label->origin.y + offset * label->advance.y}, *output);
                output->push_back('B');
                output->push_back(text.string[index]);
                output->append("\rH ");
                position.reset();
            }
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
        if (area.colorIndex > 0)
        {
            gks::forEachPlotterFillSpan(area, transform, gks::calcomp81NibUnits,
                [&](const std::vector<Gpoint> &span) { polyline(span, GLN_SOLID, area.colorIndex, output, 1); });
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::plotIndexedCells(array, transform, grid, gks::calcomp81NibUnits,
            [&](const std::vector<Gpoint> &span, Gint ink) { polyline(span, GLN_SOLID, ink, output, 1); },
            [&](Gpoint point, Gint ink) { drawMarker(point, GMK_DOT, ink, output); });
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            grid, gks::calcomp81NibUnits, gks::calcomp81MaxWidth, [&](const std::vector<Gpoint> &span) {
                polyline(span, GLN_SOLID, color, output, 1);
            });
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && index < static_cast<Gint>(slots.size()))
        {
            slots[index] = gks::nearestPlotterInk(color, gks::calcomp81Colors);
        }
    }

    void outputCompleted(bool written) override
    {
        position.reset();
        pen.outputCompleted(written);
        pattern.outputCompleted(written);
        labelFont.outputCompleted(written);
        labelAttributes.outputCompleted(written);
        sheet.outputCompleted(written);
    }

    void setViewport(const Glimit &viewport) override
    {
        viewportWidth = viewport.xmax - viewport.xmin;
    }

    bool canWrite() const override { return sheet.canWrite(); }

    bool motionAvailable() const override { return canWrite(); }

    std::optional<Gint> motionPen(Gint color) const override
    {
        if (color <= 0 || static_cast<std::size_t>(color) >= slots.size())
        {
            return std::nullopt;
        }
        return slots[color];
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!(point.x >= 0 && point.x <= grid.x - 1.0f
            && point.y >= 0 && point.y <= grid.y - 1.0f))
        {
            return std::nullopt;
        }
        return Gpoint{std::trunc(point.x), std::trunc(point.y)};
    }

    Gfloat motionPadding() const override { return gks::calcomp81NibUnits; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        return type == GMK_DOT ? gks::MotionMarker::Dot : gks::MotionMarker::Strokes;
    }
    bool canClear() const override { return canWrite() && (!sheet.marked() || feedDistance() > 0); }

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
            advanceFrame(output);
        }
    }

    void close(std::string &output) override
    {
        if ((sheet.marked() || sheet.pending()) && feedDistance() > 0)
        {
            advanceFrame(output);
        }
        output.append("H F0 ");
    }
    // A partial label or feed leaves the parser and media state uncertain.
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    Gint feedDistance() const
    {
        switch (media)
        {
        case gks::Calcomp81Media::RollA4:
        case gks::Calcomp81Media::RollA3:
            return static_cast<Gint>(std::lround((grid.x - 1) / 100.0f)) + 3;
        case gks::Calcomp81Media::RollViewport:
            return static_cast<Gint>(std::lround(viewportWidth / 100.0f));
        default:
            return 0;
        }
    }

    void advanceFrame(std::string &output)
    {
        output.append("H F0 F0 0/0K U").append(std::to_string(feedDistance())).push_back(' ');
        resetAttributes();
        sheet.advance();
    }

    void resetAttributes()
    {
        position.reset();
        pen = {};
        pattern = {};
        labelFont = {};
        labelAttributes = {};
        sheet.discard();
    }

    void selectPattern(Gint lineType, std::string &output)
    {
        Gint code = 0;
        switch (lineType)
        {
        case GLN_DASHED: code = 2; break;
        case GLN_DOTTED: code = 1; break;
        case GLN_DASHDOT: code = 4; break;
        }
        if (pattern.select(code))
        {
            output.append("L").append(std::to_string(code)).append(",5 ");
        }
    }

    const Gipoint grid;
    const gks::Calcomp81Media media;
    const bool framed;
    const bool fonts;
    Gfloat viewportWidth;
    mutable gks::PlotterSheet sheet;
    gks::TerminalAttribute<Gint> pattern;
    mutable gks::TerminalAttribute<Gint> labelFont;
    mutable gks::TerminalAttribute<std::array<Gint, 3>> labelAttributes;

    bool selectPen(Gint color, std::string &output) const
    {
        if (!canWrite() || color <= 0 || color >= static_cast<Gint>(slots.size()))
        {
            return false;
        }
        sheet.mark();
        if (pen.select(slots[color]))
        {
            output.append("F").append(std::to_string(slots[color])).push_back(' ');
        }
        return true;
    }

    std::array<Gint, gks::calcomp81Colors.size()> slots{0, 1, 2, 3, 4, 5, 6, 7};
    mutable gks::TerminalAttribute<Gint> pen;

    void move(Gpoint point, std::string &output) const
    {
        const std::array<Gint, 2> address{static_cast<Gint>(point.x), static_cast<Gint>(point.y)};
        if (!framed && position == address)
        {
            return;
        }
        if (framed || !position || (*position)[0] != address[0])
        {
            output.append(std::to_string(address[0]));
        }
        output.push_back('/');
        if (framed || !position || (*position)[1] != address[1])
        {
            output.append(std::to_string(address[1]));
        }
        output.append("K ");
        position = address;
    }

    mutable std::optional<std::array<Gint, 2>> position;
};
} // namespace

Gcobundl gks::realizeCalcomp81Ink(const Gcobundl &color)
{
    return calcomp81Colors[nearestPlotterInk(color, calcomp81Colors)];
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    constexpr std::string_view prefix = "paper=";
    const std::string_view address(connection);
    Calcomp81Media media = Calcomp81Media::SheetA4;
    if (address.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = address.find(':');
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        const std::string_view paper = address.substr(prefix.size(), separator - prefix.size());
        if (paper == "A3") { media = Calcomp81Media::SheetA3; }
        else if (paper == "roll-A4") { media = Calcomp81Media::RollA4; }
        else if (paper == "roll-A3") { media = Calcomp81Media::RollA3; }
        else if (paper == "roll-viewport") { media = Calcomp81Media::RollViewport; }
        else if (paper != "A4") { return nullptr; }
        connection += separator + 1;
    }
    constexpr std::string_view fontPrefix = "fonts:";
    const bool fonts = std::string_view(connection).substr(0, fontPrefix.size()) == fontPrefix;
    if (fonts)
    {
        connection += fontPrefix.size();
    }
    constexpr std::string_view starlink = "starlink:";
    constexpr std::string_view duplex = "duplex:";
    const bool framed = std::string_view(connection).substr(0, starlink.size()) == starlink;
    if (framed)
    {
        connection += starlink.size();
    }
    if (framed != (std::string_view(connection).substr(0, duplex.size()) == duplex))
    {
        return nullptr;
    }
    return openCalcomp81WithSink(openTerminalByteStream(connection), media, framed, fonts);
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81WithSink(
    std::unique_ptr<TerminalByteSink> sink, Calcomp81Media media, bool framed, bool fonts)
{
    if (framed)
    {
        if (!sink || !sink->supportsRead())
        {
            return nullptr;
        }
        sink = std::make_unique<Calcomp81FrameSink>(std::move(sink));
    }
    const Gipoint grid = calcomp81Grid(media);
    return openCharacterTerminal(std::move(sink),
        std::make_unique<Calcomp81Protocol>(grid, media, framed, fonts), grid);
}
