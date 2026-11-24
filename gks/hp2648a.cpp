#include <gks/character_terminal.h>
#include <gks/hp2648a.h>

#include <cmath>

namespace
{
class Hp2648aProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        output.append("\x1b*dC");
    }

    void resynchronize(std::string &output) override
    {
        open(output);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        // Select clear or set drawing with a solid pen.
        output.append(colorIndex == 0 ? "\x1b*m1a1B" : "\x1b*m2a1B");

        // ASCII absolute plotting. Lift the pen for the first position.
        output.append("\x1b*pfa");
        appendPosition(devicePoints.front(), output);
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.push_back(' ');
            appendPosition(devicePoints[i], output);
        }
        output.push_back('Z');
    }

    void clear(std::string &output) override
    {
        output.append("\x1b*dA");
    }

    void close(std::string &output) override
    {
        output.append("\x1b*dD");
    }

private:
    static void appendPosition(const Gpoint &point, std::string &output)
    {
        output.append(std::to_string(std::lround(point.x)));
        output.push_back(',');
        output.append(std::to_string(std::lround(point.y)));
    }
};
}

std::unique_ptr<gks::Workstation> gks::openHp2648a(const Gconn *connection)
{
    return openCharacterTerminal(openTerminalByteStream(connection),
        std::make_unique<Hp2648aProtocol>());
}
