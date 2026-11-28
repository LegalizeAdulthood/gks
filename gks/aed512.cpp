#include <gks/aed512.h>
#include <gks/character_terminal.h>

namespace
{
class Aed512Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.push_back('\x1b'); }
    void resynchronize(std::string &output) override { open(output); }
    void close([[maybe_unused]] std::string &output) override {}
    void clear([[maybe_unused]] std::string &output) override {}
    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}
};
}

std::unique_ptr<gks::Workstation> gks::openAed512(const Gconn *connection)
{
    return openAed512WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openAed512WithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Aed512Protocol>(),
        Gipoint{aed512Width, aed512NtscHeight});
}
