#include <gks/calcomp81.h>

#include <utility>

namespace
{
class Calcomp81Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("L0,5 H F0 0/0K "); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("H F0 "); }
    void resynchronize(std::string &output) override { open(output); }
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openCalcomp81(const Gconn *connection)
{
    return openCalcomp81WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81WithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp81Protocol>());
}
