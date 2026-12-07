#include <gks/calcomp_drum.h>
#include <gks/plotter_capture.h>
#include <gks/plotter_sheet.h>
#include <gks/polyline.h>

#include <algorithm>
#include <array>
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

gks::CalcompDrumAmsterdamAdapter::CalcompDrumAmsterdamAdapter(CalcompDrumDigitalIo &io,
    CalcompDrumTiming timing) : io(io), timing(timing)
{
}

bool gks::CalcompDrumAmsterdamAdapter::send(CalcompDrumCommand command)
{
    // The Amsterdam card's bits 0 through 5 drive carriage right, carriage
    // left, drum up, drum down, pen up, and pen down through its adapter.
    constexpr std::array<unsigned char, 10> signals{
        0x06, 0x02, 0x0a, 0x04, 0x08, 0x05, 0x01, 0x09, 0x10, 0x20};
    const std::size_t index = static_cast<std::size_t>(command);
    if (failed || index >= signals.size())
    {
        return false;
    }
    const bool pen = command == CalcompDrumCommand::PenUp || command == CalcompDrumCommand::PenDown;
    if (io.setOutputs(signals[index]) && io.wait(timing.pulse)
        && io.setOutputs(0) && io.wait(timing.stepPeriod - timing.pulse)
        && (!pen || io.wait(timing.penSettling)))
    {
        return true;
    }

    // A relative move may already have taken effect, so preserve no position
    // assumptions after an error and require the caller to establish origin.
    failed = true;
    io.setOutputs(0);
    return false;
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

class CalcompDrumProtocol : public gks::TerminalProtocol
{
public:
    explicit CalcompDrumProtocol(gks::CalcompDrumModel model) : model(model) {}

    void open(std::string &output) override
    {
        DrumCommandBuffer buffer(output);
        path.raisePen(buffer);
    }

    void polyline(const std::vector<Gpoint> &points, [[maybe_unused]] Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        if (color != 1 || !canWrite())
        {
            return;
        }
        const Glimit bounds{0, static_cast<Gfloat>(model.travel.x),
            0, static_cast<Gfloat>(model.travel.y)};
        DrumCommandBuffer buffer(output);
        const std::size_t previous = output.size();
        path.draw(points, bounds, buffer);
        if (output.size() != previous)
        {
            job.mark();
        }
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
    const gks::CalcompDrumModel model;
    gks::CalcompDrumPath path;
    gks::CalcompDrumPath transmittedPath;
    gks::PlotterSheet job;
};
}

std::unique_ptr<gks::Workstation> gks::openCalcompDrum(const Gconn *connection,
    CalcompDrumModel model)
{
    if (!connection || !isPlotterCapturePath(connection))
    {
        return nullptr;
    }
    return openCalcompDrumWithSink(openTerminalByteStream(connection), model);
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
