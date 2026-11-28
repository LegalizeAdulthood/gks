#include <gks/character_terminal.h>
#include <gks/hp2623a.h>
#include <gks/hp_graphics.h>

namespace
{
class Hp2623aProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append(gks::hp::showGraphics); }
    void clear(std::string &output) override { output.append(gks::hp::clearGraphics); }
    void close(std::string &output) override { output.append(gks::hp::hideGraphics); }

    void resynchronize(std::string &output) override { open(output); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}
};
}

std::unique_ptr<gks::Workstation> gks::openHp2623a(const Gconn *connection)
{
    return openHp2623aWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2623aProtocol>(),
        Gipoint{hp2623aWidth, hp2623aHeight});
}
