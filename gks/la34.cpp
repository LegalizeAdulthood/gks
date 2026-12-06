#include <gks/la34.h>

#include <utility>

namespace
{
class La34Workstation : public gks::Workstation
{
public:
    explicit La34Workstation(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink))
    {
    }

    std::optional<Gipoint> rasterSize() const override { return gks::la34DrawingRaster; }

    bool close() override
    {
        sink.reset();
        return true;
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
};
}

std::unique_ptr<gks::Workstation> gks::openLa34(const Gconn *connection)
{
    std::unique_ptr<TerminalByteSink> sink = openTerminalByteStream(connection);
    return sink ? std::make_unique<La34Workstation>(std::move(sink)) : nullptr;
}
