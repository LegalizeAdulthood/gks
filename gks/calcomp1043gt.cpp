#include <gks/calcomp1043gt.h>

#include <utility>

namespace
{
class Calcomp1043gtProtocol : public gks::TerminalProtocol
{
public:
    void open([[maybe_unused]] std::string &output) override {}
    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}
    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gt(const Gconn *connection)
{
    return openCalcomp1043gtWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gtWithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp1043gtProtocol>());
}
