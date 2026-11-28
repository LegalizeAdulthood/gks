#include <gks/character_terminal.h>
#include <gks/hp2623a.h>
#include <gks/hp_graphics.h>

namespace
{
class Hp2623aProtocol : public gks::TerminalProtocol
{
public:
    explicit Hp2623aProtocol(gks::hp2393a::StatusFormat format) : statusFormat(format) {}

    void open(std::string &output) override { output.append(gks::hp::showGraphics); }
    void clear(std::string &output) override { output.append(gks::hp::clearGraphics); }
    void close(std::string &output) override { output.append(gks::hp::hideGraphics); }

    void resynchronize(std::string &output) override { open(output); }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType, Gint colorIndex,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        selectDrawing(colorIndex, gks::hp::linePattern(lineType), output);
        gks::hp::appendVector(devicePoints, output);
    }

private:
    void selectDrawing(Gint colorIndex, char pattern, std::string &output) const
    {
        std::string parameters{colorIndex == 0 ? '1' : '2', 'a', pattern, 'b'};
        gks::hp::appendModeCommand(parameters, output);
    }

    const gks::hp2393a::StatusFormat statusFormat;
};
}

bool gks::hp2623a::checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format)
{
    if (!sink.supportsRead())
    {
        return false;
    }
    const std::optional<std::string> reply =
        hp2393a::readStatus(sink, static_cast<int>(report), format, true);
    switch (report)
    {
    case Report::Identity: return reply == "2623A";
    case Report::Display: return reply == "+00000,+00000,+00511,+00389,00002.,00002.";
    case Report::Shading: return reply == "1,8,8";
    }
    return false;
}

std::unique_ptr<gks::Workstation> gks::openHp2623a(const Gconn *connection)
{
    const hp2393a::StatusFormat format = hp2393a::parseStatusFormat(connection);
    return openHp2623aWithSink(openTerminalByteStream(connection), format);
}

std::unique_ptr<gks::Workstation> gks::openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2623aProtocol>(format),
        Gipoint{hp2623aWidth, hp2623aHeight});
}
