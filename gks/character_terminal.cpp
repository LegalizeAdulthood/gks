#include <gks/character_terminal.h>
#include <gks/polyline.h>

#include <algorithm>
#include <fstream>
#include <utility>

namespace
{
class StreamByteSink : public gks::TerminalByteSink
{
public:
    explicit StreamByteSink(const Gconn *connection)
        : stream(connection, std::ios::binary)
    {
    }

    bool isOpen() const
    {
        return stream.is_open();
    }

    bool write(std::string_view bytes) override
    {
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.flush();
        return static_cast<bool>(stream);
    }

private:
    std::ofstream stream;
};

class CharacterTerminal : public gks::Workstation
{
public:
    CharacterTerminal(std::unique_ptr<gks::TerminalByteSink> sink,
        std::unique_ptr<gks::TerminalProtocol> protocol)
        : sink(std::move(sink)), protocol(std::move(protocol))
    {
    }

    bool open()
    {
        protocol->open(pending);
        return update();
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex) override
    {
        const Glimit &window = transform.w;
        const Glimit &viewport = transform.v;
        const Gfloat scale = std::min(
            (viewport.xmax - viewport.xmin) / (window.xmax - window.xmin),
            (viewport.ymax - viewport.ymin) / (window.ymax - window.ymin));
        gks::forEachClippedPolyline(points, window,
            [&](const std::vector<Gpoint> &path)
            {
                drawPath(path, window, viewport, scale, lineType, colorIndex);
            });
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        protocol->clear(pending);
        hasDrawing = false;
        return update();
    }

    bool update() override
    {
        if (pending.empty())
        {
            return true;
        }
        const bool written = sink->write(pending);
        pending.clear();
        return written;
    }

    bool close() override
    {
        protocol->close(pending);
        return update();
    }

private:
    void drawPath(const std::vector<Gpoint> &path, const Glimit &window,
        const Glimit &viewport, Gfloat scale, Gint lineType, Gint colorIndex)
    {
        std::vector<Gpoint> devicePoints;
        devicePoints.reserve(path.size());
        for (const Gpoint &point : path)
        {
            devicePoints.push_back({
                viewport.xmin + (point.x - window.xmin) * scale,
                viewport.ymin + (point.y - window.ymin) * scale
            });
        }
        protocol->polyline(devicePoints, lineType, colorIndex, pending);
        hasDrawing = true;
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::unique_ptr<gks::TerminalProtocol> protocol;
    std::string pending;
    bool hasDrawing = false;
};
} // namespace

std::unique_ptr<gks::TerminalByteSink> gks::openTerminalByteStream(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return nullptr;
    }

    std::unique_ptr<StreamByteSink> sink = std::make_unique<StreamByteSink>(connection);
    if (!sink->isOpen())
    {
        return nullptr;
    }
    return sink;
}

std::unique_ptr<gks::Workstation> gks::openCharacterTerminal(
    std::unique_ptr<TerminalByteSink> sink, std::unique_ptr<TerminalProtocol> protocol)
{
    if (!sink)
    {
        return nullptr;
    }

    std::unique_ptr<CharacterTerminal> workstation =
        std::make_unique<CharacterTerminal>(std::move(sink), std::move(protocol));
    if (!workstation->open())
    {
        return nullptr;
    }
    return workstation;
}
