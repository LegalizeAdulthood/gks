#include <gks/calcomp_drum.h>
#include <gks/polyline.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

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
