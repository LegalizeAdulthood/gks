#include <gks/plotter_capture.h>
#include <gks/tek4661.h>

#include <utility>

namespace
{
class Tek4661Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("REMOTE 34\n"); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4661(const Gconn *connection)
{
    if (!connection || !isPlotterCapturePath(connection))
    {
        return nullptr;
    }
    return openTek4661WithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openTek4661WithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4661Protocol>(), tek4661Raster);
}
