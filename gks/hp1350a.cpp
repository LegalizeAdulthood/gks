#include <gks/hp1350a.h>

#include <gks/character_terminal.h>
#include <gks/plotter_capture.h>
#include <gks/polyline.h>

#include <cmath>
#include <utility>

namespace
{
constexpr std::string_view startup = "\x03\x14:EM:EN:EX:SN:SX:UM:";

class Hp1350a : public gks::Workstation
{
public:
    explicit Hp1350a(std::unique_ptr<gks::TerminalByteSink> sink) : sink(std::move(sink)) {}

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat width, const Glimit *clip) override
    {
        const gks::PolylineVisitor map = [&](const std::vector<Gpoint> &path)
        {
            gks::forEachDevicePolyline(path, transform, [&](const std::vector<Gpoint> &device)
            {
                gks::forEachClippedPolyline(device, displayBounds,
                    [&](const std::vector<Gpoint> &visible) { encodePath(visible); });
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

    bool update() override
    {
        if (overflow)
        {
            pending.clear();
            pendingWords = 0;
            beam = committedBeam;
            overflow = false;
            return false;
        }
        if (!gks::writeTerminalBytes(*sink, pending))
        {
            return false;
        }
        committedWords += pendingWords;
        committedBeam = beam;
        pending.clear();
        pendingWords = 0;
        return true;
    }

    bool close() override { return update(); }

private:
    void selectBeam(bool enabled)
    {
        if (beam != enabled)
        {
            pending += enabled ? "PE1,:" : "PE0,:";
            beam = enabled;
        }
    }

    void appendEndpoint(const Gpoint &point)
    {
        pending += std::to_string(std::lround(point.x));
        pending += ',';
        pending += std::to_string(std::lround(point.y));
        pending += ';';
    }

    bool reserveWords(std::size_t count)
    {
        if (overflow || count > memoryWords - committedWords - pendingWords)
        {
            overflow = true;
            return false;
        }
        pendingWords += count;
        return true;
    }

    void encodePath(const std::vector<Gpoint> &points)
    {
        if (!reserveWords(points.size()))
        {
            return;
        }
        selectBeam(false);
        pending += "PA";
        appendEndpoint(points.front());
        pending += ':';
        selectBeam(true);
        pending += "PA";
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            appendEndpoint(points[i]);
        }
        pending += ':';
    }

    static constexpr Glimit displayBounds{0, gks::hp1350aRaster.x - 1.0f,
        0, gks::hp1350aRaster.y - 1.0f};
    std::unique_ptr<gks::TerminalByteSink> sink;
    static constexpr std::size_t memoryWords = 2048;
    std::string pending;
    std::size_t committedWords = 0;
    std::size_t pendingWords = 0;
    std::optional<bool> committedBeam;
    std::optional<bool> beam;
    bool overflow = false;
};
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
