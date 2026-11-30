#include <gks/hp1350a.h>

#include <gks/character_terminal.h>
#include <gks/plotter_capture.h>
#include <gks/plotter_raster.h>

#include <array>
#include <gks/polyline.h>

#include <cmath>
#include <utility>

namespace
{
constexpr std::string_view startup = "\x03\x14:EM:EN:EX:SN:SX:UM:";

struct DisplayState
{
    std::size_t words = 0;
    std::optional<bool> beam;
    std::optional<Gipoint> position;
};

Gipoint nearestEndpoint(const Gpoint &point)
{
    return {static_cast<Gint>(std::lround(point.x)), static_cast<Gint>(std::lround(point.y))};
}

class Hp1350a : public gks::Workstation
{
public:
    explicit Hp1350a(std::unique_ptr<gks::TerminalByteSink> sink) : sink(std::move(sink)) {}

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat width, const Glimit *clip) override
    {
        if (!isLit(colorIndex) || overflow)
        {
            return;
        }
        if (width >= 1.5f && gks::strokePlotterPolyline(points, transform, lineType, width,
                clip, gks::hp1350aRaster, 1, gks::hp1350aMaxLineWidth,
                [&](const std::vector<Gpoint> &span) { encodePath(span); }))
        {
            return;
        }
        const gks::PolylineVisitor map = [&](const std::vector<Gpoint> &path)
        {
            gks::forEachDevicePolyline(path, transform, [&](const std::vector<Gpoint> &device)
            {
                gks::forEachClippedPolyline(device, displayBounds,
                    [&](const std::vector<Gpoint> &visible)
                    {
                        gks::forEachDashedPolyline(visible, lineType,
                            [&](const std::vector<Gpoint> &run) { encodePath(run); });
                    });
            });
        };
        if (clip)
        {
            gks::forEachClippedPolyline(points, *clip, map);
        }
        else
        {
            map(points);
        }
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        if (index > 0 && index < static_cast<Gint>(lit.size()))
        {
            lit[index] = gks::realizeHp1350aColor(color).red != 0;
        }
    }

    bool update() override
    {
        if (overflow)
        {
            pending.clear();
            queued = committed;
            overflow = false;
            return false;
        }
        if (!gks::writeTerminalBytes(*sink, pending))
        {
            return false;
        }
        committed = queued;
        pending.clear();
        return true;
    }

    bool close() override { return update(); }

private:
    bool isLit(Gint index) const
    {
        return lit[index >= 0 && index < static_cast<Gint>(lit.size()) ? index : 1];
    }

    void selectBeam(bool enabled)
    {
        if (queued.beam != enabled)
        {
            pending += enabled ? "PE1,:" : "PE0,:";
            queued.beam = enabled;
        }
    }

    void appendEndpoint(const Gipoint &point)
    {
        pending += std::to_string(point.x);
        pending += ',';
        pending += std::to_string(point.y);
        pending += ';';
        queued.position = point;
    }

    void moveBeam(const Gipoint &point)
    {
        selectBeam(false);
        pending += "PA";
        appendEndpoint(point);
        pending += ':';
    }

    bool reserveWords(std::size_t count)
    {
        if (overflow || count > memoryWords - queued.words)
        {
            overflow = true;
            return false;
        }
        queued.words += count;
        return true;
    }

    void encodePath(const std::vector<Gpoint> &points)
    {
        const Gipoint start = nearestEndpoint(points.front());
        const bool move = !queued.position || queued.position->x != start.x
            || queued.position->y != start.y;
        if (!reserveWords(points.size() - (move ? 0 : 1)))
        {
            return;
        }
        if (move)
        {
            moveBeam(start);
        }
        selectBeam(true);
        pending += "PA";
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendEndpoint(nearestEndpoint(points[i]));
        }
        pending += ':';
    }

    static constexpr Glimit displayBounds{0, gks::hp1350aRaster.x - 1.0f,
        0, gks::hp1350aRaster.y - 1.0f};
    std::unique_ptr<gks::TerminalByteSink> sink;
    static constexpr std::size_t memoryWords = 2048;
    std::string pending;
    DisplayState committed;
    DisplayState queued;
    std::array<bool, 2> lit{false, true};
    bool overflow = false;
};
}

Gcobundl gks::realizeHp1350aColor(const Gcobundl &color)
{
    const Gfloat level = color.red + color.green + color.blue >= 1.5f ? 1.0f : 0.0f;
    return {level, level, level};
}

std::unique_ptr<gks::Workstation> gks::openHp1350a(const Gconn *connection)
{
    if (!connection || !isPlotterCapturePath(connection))
    {
        return nullptr;
    }
    return openHp1350aWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHp1350aWithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    if (!sink || !writeTerminalBytes(*sink, startup))
    {
        return nullptr;
    }
    return std::make_unique<Hp1350a>(std::move(sink));
}
