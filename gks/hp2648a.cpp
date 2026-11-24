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

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output) override
    {
        const char pattern = linePattern(lineType);
        output.append(colorIndex == 0 ? "\x1b*m1a" : "\x1b*m2a");
        output.push_back(pattern);
        output.push_back('B');

        // ASCII absolute plotting. Lift the pen for the first position.
        output.append("\x1b*pfa");
        appendPosition(devicePoints.front(), output);
        for (std::size_t i = 1; i < devicePoints.size(); ++i)
        {
            output.push_back(' ');
            appendPosition(devicePoints[i], output);
        }
        output.push_back('Z');
        if (pattern != '1')
        {
            output.append("\x1b*m1B");
        }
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
    static char linePattern(Gint lineType)
    {
        // The 2647A pattern chart labels the presets listed in the 2648A guide.
        switch (lineType)
        {
        case GLN_DASHED: return '4';
        case GLN_DOTTED: return '7';
        case GLN_DASHDOT: return '8';
        default: return '1';
        }
    }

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
