#include <gks/character_terminal.h>
#include <gks/regis.h>

#include <cmath>

namespace
{
constexpr std::string_view enterRegis = "\x1bP1p";
constexpr std::string_view leaveRegis = "\x1b\\";

void appendPosition(const Gpoint &point, std::string &output)
{
    output += '[';
    output += std::to_string(std::lround(point.x));
    output += ',';
    output += std::to_string(2 * (gks::vt125Height - 1 - std::lround(point.y)));
    output += ']';
}

class RegisProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { clear(output); }
    void clear(std::string &output) override
    {
        output.append(enterRegis);
        output.append("S(E)");
        output.append(leaveRegis);
    }

    void resynchronize(std::string &output) override
    {
        output.append(leaveRegis);
    }

    void close(std::string &output) override { output.append(leaveRegis); }

    void polyline(const std::vector<Gpoint> &points, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint colorIndex, std::string &output,
        [[maybe_unused]] Gfloat widthScale) override
    {
        output.append(enterRegis);
        output += 'P';
        appendPosition(points.front(), output);
        output += 'V';
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            appendPosition(points[index], output);
        }
        output.append(leaveRegis);
    }
};
}

std::unique_ptr<gks::Workstation> gks::openVT125(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<RegisProtocol>());
}
