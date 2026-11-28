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

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}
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

std::unique_ptr<gks::Workstation> gks::openHp2393a(const Gconn *connection)
{
    return openHp2393aWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHp2393aWithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2393aProtocol>());
}
