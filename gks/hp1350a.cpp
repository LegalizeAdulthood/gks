#include <gks/hp1350a.h>

#include <gks/character_terminal.h>
#include <gks/plotter_capture.h>

#include <utility>

namespace
{
constexpr std::string_view startup = "\x03\x14:EM:EN:EX:SN:SX:UM:";

class Hp1350a : public gks::Workstation
{
public:
    explicit Hp1350a(std::unique_ptr<gks::TerminalByteSink> sink) : sink(std::move(sink)) {}

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
};
}

std::unique_ptr<gks::Workstation> gks::openHp1350a(const Gconn *connection)
{
    if (!connection || !isPlotterCapturePath(connection))
    {
        return nullptr;
    }
    return openHp1350aWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openHp1350aWithSink(
    std::unique_ptr<TerminalByteSink> sink)
{
    if (!sink || !writeTerminalBytes(*sink, startup))
    {
        return nullptr;
    }
    return std::make_unique<Hp1350a>(std::move(sink));
}
