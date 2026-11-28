#include <gks/hpgl.h>

#include <utility>

namespace
{
class HpglProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("IN;PU;PA;"); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("PU;SP0;"); }
    void resynchronize(std::string &output) override { open(output); }
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openHpgl(const Gconn *connection)
{
    return openHpglWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHpglWithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<HpglProtocol>());
}
