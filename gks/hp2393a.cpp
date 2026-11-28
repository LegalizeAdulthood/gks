#include <gks/character_terminal.h>
#include <gks/hp2393a.h>
#include <gks/hp_graphics.h>

namespace
{
class Hp2393aProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append(gks::hp::showGraphics); }
    void clear(std::string &output) override { output.append(gks::hp::clearGraphics); }
    void resynchronize(std::string &output) override { open(output); }
    void close(std::string &output) override { output.append(gks::hp::hideGraphics); }

    void outputCompleted(bool written) override
    {
        drawingMode.outputCompleted(written);
        linePattern.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        selectVector(colorIndex, gks::hp::linePattern(lineType) - '0', output);
        gks::hp::appendVector(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        constexpr Gint pointPlot = 11;
        selectVector(colorIndex, pointPlot, output);
        output.append("\x1b*pfb");
        gks::hp::appendPosition(deviceCenter, output);
        output.push_back('Z');
        return true;
    }

private:
    void selectDrawingMode(Gint colorIndex, std::string &parameters) const
    {
        const char mode = colorIndex == 0 ? '1' : '2';
        if (drawingMode.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectVector(Gint colorIndex, Gint pattern, std::string &output) const
    {
        std::string parameters;
        selectDrawingMode(colorIndex, parameters);
        if (linePattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('b');
        }
        gks::hp::appendModeCommand(parameters, output);
    }

    mutable gks::TerminalAttribute<char> drawingMode;
    mutable gks::TerminalAttribute<Gint> linePattern;
};
}

void gks::hp2393a::appendStatusRequest(int parameter, StatusFormat format, std::string &output)
{
    output.append("\x1b*s").append(std::to_string(parameter)).push_back('^');
    if (format.dc1)
    {
        output.push_back('\x11');
    }
}

std::optional<std::string> gks::hp2393a::takeStatus(std::string &bytes, StatusFormat format)
{
    const std::size_t end = bytes.find(format.terminator);
    if (end == std::string::npos)
    {
        return std::nullopt;
    }
    std::string reply = bytes.substr(0, end);
    bytes.erase(0, end + format.terminator.size());
    return reply;
}

void gks::hp2393a::releaseStatusEcho(std::string &output)
{
    output.push_back('\r');
}

std::optional<gks::hp2393a::CursorStatus> gks::hp2393a::decodeCursorStatus(
    std::string_view reply, bool withKey)
{
    if (reply.size() != (withKey ? 17 : 13) || reply[6] != ','
        || (withKey && reply[13] != ','))
    {
        return std::nullopt;
    }
    const auto isCoordinate = [](std::string_view field)
    {
        return (field.front() == '+' || field.front() == '-')
            && field.find_first_not_of("0123456789", 1) == std::string_view::npos;
    };
    int x = 0;
    int y = 0;
    int key = 0;
    if (!isCoordinate(reply.substr(0, 6)) || !isCoordinate(reply.substr(7, 6))
        || !hp::readDecimal(reply, x) || !hp::readDecimal(reply, y)
        || (withKey && (!hp::readDecimal(reply, key) || key < 32 || key > 126)))
    {
        return std::nullopt;
    }
    return CursorStatus{{static_cast<Gfloat>(x), static_cast<Gfloat>(y)}, static_cast<Gchar>(key)};
}

namespace
{
std::optional<std::string> readStatus(gks::TerminalByteSink &sink, int parameter,
    gks::hp2393a::StatusFormat format)
{
    std::string bytes;
    gks::hp2393a::appendStatusRequest(parameter, format, bytes);
    if (!gks::writeTerminalBytes(sink, bytes))
    {
        return std::nullopt;
    }
    bytes.clear();
    int idleReads = 0;
    while (idleReads < 20 && bytes.size() < 96)
    {
        char byte;
        const gks::TerminalReadResult read = sink.readSome(&byte, 1);
        if (read.status == gks::TerminalReadStatus::Timeout)
        {
            ++idleReads;
            continue;
        }
        if (read.status != gks::TerminalReadStatus::Data || read.count != 1)
        {
            break;
        }
        bytes.push_back(byte);
        if (std::optional<std::string> reply = gks::hp2393a::takeStatus(bytes, format))
        {
            gks::hp2393a::releaseStatusEcho(bytes);
            return gks::writeTerminalBytes(sink, bytes) ? std::move(reply) : std::nullopt;
        }
        idleReads = 0;
    }
    return std::nullopt;
}

Gipoint readRaster(gks::TerminalByteSink &sink, gks::hp2393a::StatusFormat format)
{
    if (sink.supportsRead())
    {
        const std::optional<std::string> reply = readStatus(sink, 5, format);
        if (reply && (*reply == "+00000,+00000,+00639,+00399,00003.,00003.,"
            || *reply == "+00000,+00000,+00639,+00399,00003.,00003."))
        {
            return {640, 400};
        }
    }
    return {gks::hp2393aWidth, gks::hp2393aHeight};
}
}

std::unique_ptr<gks::Workstation> gks::openHp2393a(const Gconn *connection)
{
    hp2393a::StatusFormat format;
    if (connection)
    {
        std::string_view remaining(connection);
        const auto takePrefix = [&](std::string_view prefix)
        {
            if (remaining.substr(0, prefix.size()) != prefix)
            {
                return false;
            }
            remaining.remove_prefix(prefix.size());
            return true;
        };
        format.dc1 = !takePrefix("nodc1:");
        if (takePrefix("crlf:"))
        {
            format.terminator = "\r\n";
        }
        else if (takePrefix("rs:"))
        {
            format.terminator = "\x1e";
        }
        connection = remaining.data();
    }
    return openHp2393aWithSink(openTerminalByteStream(connection), format);
}

std::unique_ptr<gks::Workstation> gks::openHp2393aWithSink(
    std::unique_ptr<TerminalByteSink> sink, hp2393a::StatusFormat format)
{
    if (!sink)
    {
        return nullptr;
    }
    const Gipoint raster = readRaster(*sink, format);
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2393aProtocol>(), raster);
}
