#include <gks/plotter_capture.h>
#include <gks/plotter_pen.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>
#include <gks/polyline.h>
#include <gks/tek4661.h>
#include <gks/segment_motion.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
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

bool consumeScale(std::string_view &path, char separator, bool &half)
{
    half = consumePrefix(path, "half");
    if ((!half && !consumePrefix(path, "full")) || path.empty() || path.front() != separator)
    {
        return false;
    }
    path.remove_prefix(1);
    return true;
}

bool parseSetup(std::string_view &path, gks::Tek4661Setup &setup)
{
    if (consumePrefix(path, "address="))
    {
        if (path.size() < 2 || path.front() < '0' || path.front() > '9' || path[1] != ':')
        {
            return false;
        }
        setup.addressGroup = path.front() - '0';
        path.remove_prefix(2);
    }
    if (consumePrefix(path, "scale=")
        && (!consumeScale(path, ',', setup.halfX) || !consumeScale(path, ':', setup.halfY)))
    {
        return false;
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
    setup.relative = consumePrefix(path, "relative:");
    return true;
}

// The bridge accepts each line of the existing calculator record format.
// Send OK only when the calculator interface can accept another operation.
class Tek4661AdapterSink : public gks::TerminalByteSink
{
public:
    explicit Tek4661AdapterSink(std::unique_ptr<gks::TerminalByteSink> endpoint)
        : endpoint(std::move(endpoint)) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (failed)
        {
            return {0, true};
        }
        const std::size_t end = bytes.find('\n');
        if (end == std::string_view::npos || !gks::writeTerminalBytes(*endpoint, bytes.substr(0, end + 1))
            || !ready())
        {
            failed = true;
            return {0, true};
        }
        return {end + 1, false};
    }

private:
    bool ready()
    {
        using Clock = std::chrono::steady_clock;
        using Milliseconds = std::chrono::milliseconds;
        const Clock::time_point deadline = Clock::now() + std::chrono::seconds(30);
        std::array<char, 3> reply{};
        std::size_t received = 0;
        while (received < reply.size() && Clock::now() < deadline)
        {
            const Milliseconds remaining = std::chrono::ceil<Milliseconds>(deadline - Clock::now());
            const std::size_t capacity = reply.size() - received;
            const gks::TerminalReadResult read = endpoint->readSomeFor(reply.data() + received,
                capacity, static_cast<int>(remaining.count()));
            if (read.status != gks::TerminalReadStatus::Data || read.count == 0
                || read.count > capacity)
            {
                return false;
            }
            received += read.count;
        }
        return reply == std::array<char, 3>{'O', 'K', '\n'};
    }

    std::unique_ptr<gks::TerminalByteSink> endpoint;
    bool failed = false;
};

class Tek4661Protocol : public gks::TerminalProtocol, public gks::SegmentMotionDevice
{
public:
    explicit Tek4661Protocol(gks::Tek4661Setup setup) : setup(setup) {}

    void open(std::string &output) override
    {
        output.append("# 4661 ADDRESS ");
        output.push_back(addressDigit());
        output.append(" SCALE ").append(setup.halfX ? "HALF," : "FULL,");
        output.append(setup.halfY ? "HALF\n" : "FULL\n");
        setPenUp(true, output);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        const Glimit bounds = drawingBounds();
        gks::forEachClippedPolyline(devicePoints, bounds, [&](const std::vector<Gpoint> &path) {
            const Gpoint &start = path.front();
            if (std::none_of(path.begin() + 1, path.end(), [&](const Gpoint &point) {
                    return point.x != start.x || point.y != start.y;
                }))
            {
                return;
            }
            gks::forEachDashedPolyline(path, lineType,
                [&](const std::vector<Gpoint> &dash) { drawPath(dash, colorIndex, output); },
                static_cast<Gfloat>(gks::tek4661NibSteps));
        });
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        gks::plotIndexedCells(array, transform, gks::tek4661Raster, gks::tek4661NibSteps,
            [&](const std::vector<Gpoint> &span, Gint color) { drawPath(span, color, output); },
            [&](Gpoint point, Gint color) { drawMarker(point, GMK_DOT, color, output); });
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        gks::forEachPlotterFillSpan(area, transform, gks::tek4661NibSteps,
            [&](const std::vector<Gpoint> &span) { polyline(span, GLN_SOLID, area.colorIndex, output, 1.0f); });
        return true;
    }

    bool supportsStrokeText() const override { return true; }
    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            gks::tek4661Raster, gks::tek4661NibSteps, gks::tek4661MaxLineWidth,
            [&](const std::vector<Gpoint> &stroke) { drawPath(stroke, color, output); });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        const Glimit bounds = drawingBounds();
        if (canWrite() && color == 1 && point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax)
        {
            setPenUp(true, output);
            moveTo(stepsAt(point), output);
            sheet.mark();
            setPenUp(false, output);
            setPenUp(true, output);
        }
        return true;
    }

    gks::ColorRead realizedColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        const std::array<Gcobundl, 2> loaded{gks::tek4661Inks[0], setup.ink};
        if (first < 0 || static_cast<std::size_t>(first) > loaded.size()
            || count > loaded.size() - static_cast<std::size_t>(first))
        {
            return gks::ColorRead::Unavailable;
        }
        std::copy_n(loaded.begin() + first, count, colors);
        return gks::ColorRead::Complete;
    }

    void prepareUpdate(std::string &output) override { setPenUp(true, output); }

    void outputCompleted(bool written) override
    {
        penUp.outputCompleted(written);
        position.outputCompleted(written);
        xOperand.outputCompleted(written);
        sheet.outputCompleted(written);
    }

    bool canWrite() const override { return sheet.canWrite(); }

    bool motionAvailable() const override { return canWrite(); }

    std::optional<Gint> motionPen(Gint color) const override
    {
        return color == 1 ? std::optional<Gint>{1} : std::nullopt;
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        const Glimit bounds = drawingBounds();
        if (!(point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax))
        {
            return std::nullopt;
        }
        const Position address = stepsAt(point);
        return Gpoint{static_cast<Gfloat>(address[0]), static_cast<Gfloat>(address[1])};
    }

    Gfloat motionPadding() const override { return gks::tek4661NibSteps; }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        return type == GMK_DOT ? gks::MotionMarker::Dot : gks::MotionMarker::Strokes;
    }
    bool canClear() const override { return canWrite() && !sheet.marked(); }

    void clear(std::string &output) override
    {
        if (sheet.pending())
        {
            output.clear();
            sheet.discard();
            penUp.discardQueued();
            position.discardQueued();
            xOperand.discardQueued();
        }
    }

    void close(std::string &output) override
    {
        if (canWrite())
        {
            setPenUp(true, output);
        }
    }

    // A partial record cannot be repaired in the current session.
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    static constexpr Glimit drawingBounds()
    {
        return {0, gks::tek4661Raster.x - 1.0f, 0, gks::tek4661Raster.y - 1.0f};
    }

    char addressDigit() const { return static_cast<char>('0' + setup.addressGroup); }

    void remote(Gint function, std::string &output) const
    {
        output.append("REMOTE ");
        output.push_back(addressDigit());
        output.push_back(static_cast<char>('0' + function));
    }


    void appendCoordinate(Gint function, Gint steps, bool halfScale, std::string &output) const
    {
        const Gint thousandths = std::abs(steps) * (1000 / gks::tek4661StepsPerInch) * (halfScale ? 2 : 1);
        const Gint fraction = thousandths % 1000;
        remote(function, output);
        output.push_back(' ');
        if (steps < 0)
        {
            output.push_back('-');
        }
        output.append(std::to_string(thousandths / 1000));
        if (fraction)
        {
            // Keep each significant decimal digit without rounding the
            // calculator operand or changing the retained X operation.
            output.push_back('.');
            output.push_back(static_cast<char>('0' + fraction / 100));
            if (fraction % 100)
            {
                output.push_back(static_cast<char>('0' + (fraction / 10) % 10));
            }
            if (fraction % 10)
            {
                output.push_back(static_cast<char>('0' + fraction % 10));
            }
        }
        output.push_back('\n');
    }

    void setPenUp(bool up, std::string &output)
    {
        if (penUp.select(up))
        {
            remote(up ? 4 : 3, output);
            output.push_back('\n');
        }
    }

    using Position = std::array<Gint, 2>;

    static Position stepsAt(Gpoint point)
    {
        return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
    }

    void moveTo(const Position &target, std::string &output, bool relative = false)
    {
        const Position previous = position.current().value_or(target);
        if (position.select(target))
        {
            const Gint x = relative ? target[0] - previous[0] : target[0];
            const Gint y = relative ? target[1] - previous[1] : target[1];
            if (xOperand.select({x, relative}))
            {
                appendCoordinate(relative ? 5 : 1, x, setup.halfX, output);
            }
            appendCoordinate(relative ? 6 : 2, y, setup.halfY, output);
        }
    }

    void drawPath(const std::vector<Gpoint> &path, Gint color, std::string &output)
    {
        if (!canWrite() || path.size() < 2 || color != 1)
        {
            return;
        }
        const Position start = stepsAt(path.front());
        if (position.current() != start)
        {
            setPenUp(true, output);
            moveTo(start, output);
        }
        sheet.mark();
        setPenUp(false, output);
        for (std::size_t index = 1; index < path.size(); ++index)
        {
            moveTo(stepsAt(path[index]), output, setup.relative);
        }
    }

    const gks::Tek4661Setup setup;
    gks::PlotterSheet sheet;
    gks::TerminalAttribute<bool> penUp;
    gks::TerminalAttribute<Position> position;
    gks::TerminalAttribute<std::pair<Gint, bool>> xOperand;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4661(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    Tek4661Setup setup;
    if (!parseSetup(path, setup))
    {
        return nullptr;
    }
    if (path.substr(0, 7) == "duplex:" && path.size() > 7)
    {
        return openTek4661WithAdapter(openTerminalByteStream(path.data()), setup);
    }
    return isPlotterCapturePath(path)
        ? openTek4661WithSink(openTerminalByteStream(path.data()), setup) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openTek4661WithSink(
    std::unique_ptr<TerminalByteSink> sink, Tek4661Setup setup)
{
    if (setup.addressGroup < 0 || setup.addressGroup > 9)
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4661Protocol>(setup),
        tek4661Raster);
}

std::unique_ptr<gks::Workstation> gks::openTek4661WithAdapter(
    std::unique_ptr<TerminalByteSink> adapter, Tek4661Setup setup)
{
    if (!adapter || !adapter->supportsRead())
    {
        return nullptr;
    }
    return openTek4661WithSink(std::make_unique<Tek4661AdapterSink>(std::move(adapter)), setup);
}
