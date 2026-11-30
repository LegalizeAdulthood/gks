#include <gks/hp1350a.h>

#include <gks/character_terminal.h>
#include <gks/plotter_capture.h>

#include <utility>

namespace
{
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
    std::unique_ptr<TerminalByteSink> sink = openTerminalByteStream(connection);
    return sink ? std::make_unique<Hp1350a>(std::move(sink)) : nullptr;
}
