#include <gks/character_terminal.h>
#include <gks/tek4014.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr char graphMode = '\x1d';
constexpr char alphaMode = '\x1f';

void appendAddress(const Gpoint &point, std::string &output)
{
    const int x = static_cast<int>(std::lround(
        std::clamp(point.x, 0.0f, static_cast<Gfloat>(gks::tek4014Width - 1))));
    const int y = static_cast<int>(std::lround(
        std::clamp(point.y, 0.0f, static_cast<Gfloat>(gks::tek4014Height - 1))));

    // Send high Y, low Y, high X, then low X in baseline address mode.
    output.push_back(static_cast<char>(0x20 | (y >> 5)));
    output.push_back(static_cast<char>(0x60 | (y & 0x1f)));
    output.push_back(static_cast<char>(0x20 | (x >> 5)));
    output.push_back(static_cast<char>(0x40 | (x & 0x1f)));
}

class Tek4014Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override
    {
        output.push_back(alphaMode);
    }

    void resynchronize(std::string &output) override
    {
        // Allow for an interrupted escape sequence before selecting alpha mode.
        output.append(2, alphaMode);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint colorIndex, std::string &output) override
    {
        // The first address after GS moves the beam with the beam dark.
        output.push_back(graphMode);
        for (const Gpoint &point : devicePoints)
        {
            appendAddress(point, output);
        }
    }

    void clear(std::string &output) override
    {
        output.append("\x1b\x0c");
    }

    void close(std::string &output) override
    {
        output.push_back(alphaMode);
    }
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4014(const Gconn *connection)
{
    return openTek4014WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4014WithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4014Protocol>());
}
