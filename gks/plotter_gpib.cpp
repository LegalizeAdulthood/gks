#include <gks/hp1350a.h>
#include <gks/hpgl.h>
#include <gks/plotter_gpib.h>

#include <utility>

namespace
{
class GpibOutputStream : public gks::TerminalByteSink
{
public:
    GpibOutputStream(std::unique_ptr<gks::GpibListener> controller, Guint address)
        : controller(std::move(controller)), address(address) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        failed = failed || !gks::writeGpibRecord(*controller, address, std::nullopt, bytes);
        return {failed ? 0 : bytes.size(), failed};
    }

private:
    std::unique_ptr<gks::GpibListener> controller;
    Guint address;
    bool failed = false;
};

std::unique_ptr<gks::TerminalByteSink> openOutput(std::unique_ptr<gks::GpibListener> controller,
    Guint address)
{
    return controller && address <= 30
        ? std::make_unique<GpibOutputStream>(std::move(controller), address) : nullptr;
}
}

bool gks::writeGpibRecord(GpibListener &controller, Guint address,
    std::optional<Guint> secondary, std::string_view bytes)
{
    const bool addressed = controller.listen(address, secondary);
    const bool written = addressed && (bytes.empty() || controller.write(bytes, true));
    const bool released = controller.unaddress();
    return written && released;
}

std::unique_ptr<gks::Workstation> gks::openHpglWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, HpglPaper paper)
{
    return openHpglWithSink(openOutput(std::move(controller), address), paper);
}

std::unique_ptr<gks::Workstation> gks::openHp1350aWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, const Hp1351aOptions &options)
{
    return openHp1350aWithSink(openOutput(std::move(controller), address), options);
}

std::unique_ptr<gks::Workstation> gks::openHp1351aWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, const Hp1351aOptions &options)
{
    return openHp1351aWithSink(openOutput(std::move(controller), address), options);
}

std::optional<gks::Tek4663GpibTransfer> gks::tek4663GpibTransfer(Guint address,
    Tek4663GpibChannel channel)
{
    if (address > 30)
    {
        return std::nullopt;
    }
    switch (channel)
    {
    case Tek4663GpibChannel::Text: return Tek4663GpibTransfer{std::nullopt, true};
    case Tek4663GpibChannel::Draw: return Tek4663GpibTransfer{20, true};
    case Tek4663GpibChannel::Move: return Tek4663GpibTransfer{21, true};
    case Tek4663GpibChannel::Command: return Tek4663GpibTransfer{32, true};
    }
    return std::nullopt;
}
