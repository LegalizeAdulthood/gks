#include <gks/character_terminal.h>
#include <gks/polyline.h>

#include <cstdio>
#include <utility>

namespace
{
class StreamByteSink : public gks::TerminalByteSink
{
public:
    explicit StreamByteSink(const Gconn *connection)
        : stream(std::fopen(connection, "wb"), std::fclose)
    {
        // Counts must describe bytes accepted by the stream, not buffered data.
        if (stream && std::setvbuf(stream.get(), nullptr, _IONBF, 0) != 0)
        {
            stream.reset();
        }
    }

    bool isOpen() const
    {
        return stream != nullptr;
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        std::clearerr(stream.get());
        const std::size_t written = std::fwrite(bytes.data(), 1, bytes.size(), stream.get());
        return {written, std::ferror(stream.get()) != 0};
    }

private:
    std::unique_ptr<std::FILE, decltype(&std::fclose)> stream;
};

bool writeAll(gks::TerminalByteSink &sink, std::string_view remaining)
{
    while (!remaining.empty())
    {
        const gks::TerminalWriteResult result = sink.writeSome(remaining);
        if (result.failed || result.count == 0 || result.count > remaining.size())
        {
            return false;
        }
        remaining.remove_prefix(result.count);
    }
    return true;
}

bool containsMarker(const Glimit &limit, const Gpoint &center, Gfloat radius)
{
    return center.x - radius >= limit.xmin && center.x + radius <= limit.xmax
        && center.y - radius >= limit.ymin && center.y + radius <= limit.ymax;
}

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
        gks::forEachDevicePolyline(points, transform,
            [&](const std::vector<Gpoint> &devicePoints)
            {
                prepareOutput();
                protocol->polyline(devicePoints, lineType, colorIndex, pending);
                hasDrawing = true;
            });
    }

    bool drawMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint colorIndex, Gfloat deviceRadius) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat radius = deviceRadius / scale;
        if (size != 1.0f || !containsMarker(transform.w, center, radius)
            || (clip && !containsMarker(*clip, center, radius)))
        {
            return false;
        }

        prepareOutput();
        if (!protocol->drawMarker(gks::mapWorkstationPoint(center, transform,
                scale), type, colorIndex, pending))
        {
            return false;
        }
        hasDrawing = true;
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        prepareOutput();
        protocol->setColor(index, color, pending);
    }

    bool clear(Gclrflag flag) override
    {
        if (flag == GCONDITIONALLY && !hasDrawing)
        {
            return true;
        }
        prepareOutput();
        protocol->clear(pending);
        if (!update())
        {
            return false;
        }
        hasDrawing = false;
        return true;
    }

    bool update() override
    {
        prepareOutput();
        const bool written = writeAll(*sink, pending);
        pending.clear();
        if (!written)
        {
            // A prefix may already be visible. Discard the batch and resync
            // before encoding more commands.
            needsRecovery = true;
            hasDrawing = true;
        }
        return written;
    }

    bool close() override
    {
        prepareOutput();
        protocol->close(pending);
        return update();
    }

private:
    void prepareOutput()
    {
        if (needsRecovery)
        {
            protocol->resynchronize(pending);
            needsRecovery = false;
        }
    }

    std::unique_ptr<gks::TerminalByteSink> sink;
    std::unique_ptr<gks::TerminalProtocol> protocol;
    std::string pending;
    bool hasDrawing = false;
    bool needsRecovery = false;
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
