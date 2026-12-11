#include <gks/calcomp_drum.h>
#include <gks/segment_motion.h>
#include <gks/plotter_capture.h>
#include <gks/plotter_raster.h>
#include <gks/plotter_sheet.h>
#include <gks/polyline.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace
{
bool samePoint(Gipoint first, Gipoint second)
{
    return first.x == second.x && first.y == second.y;
}

Gipoint quantize(Gpoint point)
{
    return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
}
}

Gpoint gks::CalcompDrumModel::meters() const
{
    const double stepMeters = stepMicrometers / 1000000.0;
    return {static_cast<Gfloat>(travel.x * stepMeters), static_cast<Gfloat>(travel.y * stepMeters)};
}

namespace
{
class DrumCommandBuffer : public gks::CalcompDrumCommandSink
{
public:
    explicit DrumCommandBuffer(std::string &commands) : commands(commands) {}

    bool send(gks::CalcompDrumCommand command) override
    {
        commands.push_back(static_cast<char>(command));
        return true;
    }

private:
    std::string &commands;
};

class RecordingCalcompDrumIo : public gks::CalcompDrumDigitalIo
{
public:
    explicit RecordingCalcompDrumIo(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink)) {}

    bool setOutputs(unsigned char mask) override
    {
        return gks::writeTerminalBytes(*sink, "OUT " + std::to_string(mask) + "\n");
    }

    bool wait(std::chrono::microseconds duration) override
    {
        return gks::writeTerminalBytes(*sink, "WAIT " + std::to_string(duration.count()) + "\n");
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
};

class CalcompDrumStream : public gks::TerminalByteSink
{
public:
    CalcompDrumStream(std::unique_ptr<gks::CalcompDrumDigitalIo> digitalIo,
        gks::CalcompDrumTiming timing) : io(std::move(digitalIo)), adapter(*io, timing) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        std::size_t written = 0;
        for (const unsigned char byte : bytes)
        {
            if (!adapter.send(static_cast<gks::CalcompDrumCommand>(byte)))
            {
                return {written, true};
            }
            ++written;
        }
        return {written, false};
    }

private:
    std::unique_ptr<gks::CalcompDrumDigitalIo> io;
    gks::CalcompDrumAmsterdamAdapter adapter;
};

class CalcompDrumProtocol : public gks::TerminalProtocol, public gks::SegmentMotionDevice
{
public:
    explicit CalcompDrumProtocol(gks::CalcompDrumModel model) : model(model) {}

    void open(std::string &output) override
    {
        DrumCommandBuffer buffer(output);
        path.raisePen(buffer);
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        if (color != 1 || !canWrite())
        {
            return;
        }
        gks::forEachClippedPolyline(points, drawingBounds(), [&](const std::vector<Gpoint> &clipped) {
            gks::forEachDashedPolyline(clipped, lineType, [&](const std::vector<Gpoint> &run) {
                plot(run, color, output);
            }, static_cast<Gfloat>(nib()));
        });
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint color, std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        if (color == 1 && canWrite())
        {
            DrumCommandBuffer buffer(output);
            const std::size_t before = output.size();
            path.dab(point, drawingBounds(), buffer);
            markIfChanged(before, output);
        }
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        if (canWrite())
        {
            gks::plotIndexedCells(array, transform, model.raster(), nib(),
                [&](const std::vector<Gpoint> &run, Gint color) { plot(run, color, output); },
                [&](Gpoint point, Gint color) { drawMarker(point, GMK_DOT, color, output); });
        }
    }

    bool supportsStrokeText() const override { return true; }
    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior != GSOLID)
        {
            return false;
        }
        if (area.colorIndex == 1 && canWrite())
        {
            gks::forEachPlotterFillSpan(area, transform, nib(),
                [&](const std::vector<Gpoint> &span) { plot(span, area.colorIndex, output); });
        }
        return true;
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokePlotterPolyline(points, transform, lineType, width, clip,
            model.raster(), nib(), gks::calcompDrumMaximumWidth,
            [&](const std::vector<Gpoint> &run) { plot(run, color, output); });
    }

    void outputCompleted(bool written) override
    {
        job.outputCompleted(written);
        if (written)
        {
            transmittedPath = path;
        }
    }

    bool canWrite() const override { return job.canWrite(); }

    bool motionAvailable() const override { return canWrite(); }

    std::optional<Gint> motionPen(Gint color) const override
    {
        return color == 1 ? std::optional<Gint>{1} : std::nullopt;
    }

    std::optional<Gpoint> motionAddress(const Gpoint &point) const override
    {
        if (!(point.x >= 0 && point.x <= model.travel.x
            && point.y >= 0 && point.y <= model.travel.y))
        {
            return std::nullopt;
        }
        const Gipoint address = quantize(point);
        return Gpoint{static_cast<Gfloat>(address.x), static_cast<Gfloat>(address.y)};
    }

    Gfloat motionPadding() const override { return static_cast<Gfloat>(nib()); }

    gks::MotionMarker motionMarker(Gint type) const override
    {
        return type == GMK_DOT ? gks::MotionMarker::Dot : gks::MotionMarker::Strokes;
    }

    double repositionDistance(const Gpoint &from, const Gpoint &to) const override
    {
        // The step encoder moves the two axes simultaneously when it can.
        return std::max(std::abs(static_cast<double>(to.x) - from.x),
            std::abs(static_cast<double>(to.y) - from.y));
    }
    bool canClear() const override { return canWrite() && !job.marked(); }

    void clear(std::string &output) override
    {
        output.clear();
        path = transmittedPath;
        job.discard();
    }

    void close(std::string &output) override
    {
        if (canWrite())
        {
            DrumCommandBuffer buffer(output);
            path.raisePen(buffer);
        }
    }

    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    Glimit drawingBounds() const
    {
        return {0, static_cast<Gfloat>(model.travel.x), 0, static_cast<Gfloat>(model.travel.y)};
    }

    Gint nib() const { return std::max(1, 254 / model.stepMicrometers); }

    void plot(const std::vector<Gpoint> &points, Gint color, std::string &output)
    {
        if (color != 1 || !canWrite())
        {
            return;
        }
        DrumCommandBuffer buffer(output);
        const std::size_t before = output.size();
        path.draw(points, drawingBounds(), buffer);
        markIfChanged(before, output);
    }

    void markIfChanged(std::size_t before, const std::string &output)
    {
        if (output.size() != before)
        {
            job.mark();
        }
    }

    const gks::CalcompDrumModel model;
    gks::CalcompDrumPath path;
    gks::CalcompDrumPath transmittedPath;
    gks::PlotterSheet job;
};
}

namespace
{
bool parseDrumStepOption(std::string_view &address, gks::CalcompDrumModel &model)
{
    constexpr std::string_view prefix = "step=";
    if (address.substr(0, prefix.size()) != prefix)
    {
        return true;
    }
    const std::size_t separator = address.find(':');
    if (model.number != 563 || separator == std::string_view::npos)
    {
        return false;
    }

    struct StepOption
    {
        std::string_view name;
        Gint micrometers;
        Gint rate;
    };
    constexpr StepOption options[]{{"0.010in", 254, 200}, {"0.005in", 127, 300},
        {"0.1mm", 100, 300}};
    const std::string_view name = address.substr(prefix.size(), separator - prefix.size());
    for (const StepOption &option : options)
    {
        if (option.name == name)
        {
            model = gks::makeCalcompDrumModel(model.number, gks::calcompDrumWideDrawingMicrometers,
                option.micrometers, option.rate);
            address.remove_prefix(separator + 1);
            return true;
        }
    }
    return false;
}
}

std::unique_ptr<gks::Workstation> gks::openCalcompDrum(const Gconn *connection,
    CalcompDrumModel model)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    if (!parseDrumStepOption(address, model))
    {
        return nullptr;
    }
    constexpr std::string_view providerPrefix = "provider:";
    if (address.substr(0, providerPrefix.size()) == providerPrefix)
    {
        address.remove_prefix(providerPrefix.size());
        const std::size_t separator = address.find('|');
        if (separator == 0 || separator == std::string_view::npos)
        {
            return nullptr;
        }
        std::unique_ptr<TerminalByteSink> stream =
            openCalcompProviderStream(address.substr(0, separator), address.data() + separator + 1, model);
        return openCharacterTerminal(std::move(stream),
            std::make_unique<CalcompDrumProtocol>(model), model.raster());
    }
    return isPlotterCapturePath(address)
        ? openCalcompDrumWithSink(openTerminalByteStream(address.data()), model) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openCalcompDrumWithSink(
    std::unique_ptr<TerminalByteSink> sink, CalcompDrumModel model)
{
    if (!sink || !writeTerminalBytes(*sink, "CALCOMP-DRUM 1 " + std::to_string(model.number)
        + " " + std::to_string(model.stepMicrometers) + "\n"))
    {
        return nullptr;
    }
    return openCalcompDrumWithIo(std::make_unique<RecordingCalcompDrumIo>(std::move(sink)), model);
}

std::unique_ptr<gks::Workstation> gks::openCalcompDrumWithIo(
    std::unique_ptr<CalcompDrumDigitalIo> io, CalcompDrumModel model)
{
    if (!io)
    {
        return nullptr;
    }
    return openCharacterTerminal(std::make_unique<CalcompDrumStream>(std::move(io), model.timing),
        std::make_unique<CalcompDrumProtocol>(model), model.raster());
}

bool gks::CalcompDrumPath::draw(const std::vector<Gpoint> &points, const Glimit &bounds,
    CalcompDrumCommandSink &sink)
{
    bool drawn = true;
    forEachClippedPolyline(points, bounds, [&](const std::vector<Gpoint> &clipped) {
        if (drawn)
        {
            drawn = drawClippedPath(clipped, sink);
        }
    });
    return drawn;
}

bool gks::CalcompDrumPath::drawClippedPath(const std::vector<Gpoint> &points,
    CalcompDrumCommandSink &sink)
{
    const Gipoint start = quantize(points.front());
    const std::vector<Gpoint>::const_iterator firstMovement = std::find_if(points.begin() + 1,
        points.end(), [&](Gpoint point) { return !samePoint(start, quantize(point)); });
    if (firstMovement == points.end())
    {
        return true;
    }
    if (!samePoint(position, start) && (!raisePen(sink) || !moveTo(start, sink)))
    {
        return false;
    }
    return setPen(true, sink) && std::all_of(firstMovement, points.end(),
        [&](Gpoint point) { return moveTo(quantize(point), sink); });
}

bool gks::CalcompDrumPath::dab(Gpoint point, const Glimit &bounds, CalcompDrumCommandSink &sink)
{
    if (!(point.x >= bounds.xmin && point.x <= bounds.xmax
        && point.y >= bounds.ymin && point.y <= bounds.ymax))
    {
        return true;
    }
    const Gipoint target = quantize(point);
    if (!samePoint(position, target) && (!raisePen(sink) || !moveTo(target, sink)))
    {
        return false;
    }
    return setPen(true, sink) && raisePen(sink);
}

bool gks::CalcompDrumPath::raisePen(CalcompDrumCommandSink &sink)
{
    return setPen(false, sink);
}

bool gks::CalcompDrumPath::setPen(bool lowered, CalcompDrumCommandSink &sink)
{
    if (penLowered != lowered)
    {
        if (!sendCalcompDrumPen(lowered, sink))
        {
            return false;
        }
        penLowered = lowered;
    }
    return true;
}

bool gks::CalcompDrumPath::moveTo(Gipoint target, CalcompDrumCommandSink &sink)
{
    const std::int64_t width = std::abs(static_cast<std::int64_t>(target.x) - position.x);
    const std::int64_t height = -std::abs(static_cast<std::int64_t>(target.y) - position.y);
    const Gint stepX = target.x > position.x ? 1 : -1;
    const Gint stepY = target.y > position.y ? 1 : -1;
    std::int64_t error = width + height;
    while (!samePoint(position, target))
    {
        const std::int64_t twiceError = 2 * error;
        Gipoint delta{0, 0};
        if (twiceError >= height)
        {
            error += height;
            delta.x = stepX;
        }
        if (twiceError <= width)
        {
            error += width;
            delta.y = stepY;
        }
        if (!sendCalcompDrumStep(delta, sink))
        {
            return false;
        }
        position.x += delta.x;
        position.y += delta.y;
    }
    return true;
}
