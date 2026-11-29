#include <gks/tek4662_gpib.h>

#include <utility>

namespace
{
struct GpibCommand
{
    Guint secondary;
    std::size_t codeSize;
};

std::optional<GpibCommand> commandFor(std::string_view command)
{
    switch (command.front())
    {
    case 'M': return GpibCommand{21, 1};
    case 'D': return GpibCommand{20, 1};
    case 'B':
        if (command.substr(0, 2) == "BP")
        {
            return GpibCommand{8, 2};
        }
        break;
    }
    return std::nullopt;
}

class Tek4662GpibStream : public gks::TerminalByteSink
{
public:
    Tek4662GpibStream(std::unique_ptr<gks::Tek4662GpibController> controller,
        Guint address, bool msa) : controller(std::move(controller)), address(address), msa(msa) {}

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        const std::size_t end = bytes.find('\r');
        if (end == 0 || end == std::string_view::npos)
        {
            return {0, true};
        }
        const std::string_view command = bytes.substr(0, end);
        const std::optional<GpibCommand> information = commandFor(command);
        if (!information)
        {
            return {0, true};
        }
        const std::optional<Guint> secondary = msa ? std::optional<Guint>{information->secondary} : std::nullopt;
        const std::string_view data = msa ? command.substr(information->codeSize) : command;
        const bool addressed = controller->listen(address, secondary);
        const bool written = addressed && controller->write(data, true);
        const bool released = controller->unaddress();
        return written && released ? gks::TerminalWriteResult{end + 1, false}
            : gks::TerminalWriteResult{0, true};
    }

private:
    const std::unique_ptr<gks::Tek4662GpibController> controller;
    const Guint address;
    const bool msa;
};
} // namespace

std::unique_ptr<gks::TerminalByteSink> gks::openTek4662GpibStream(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa)
{
    if (!controller || address > 30)
    {
        return nullptr;
    }
    return std::make_unique<Tek4662GpibStream>(std::move(controller), address, msa);
}
