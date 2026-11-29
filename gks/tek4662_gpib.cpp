#include <gks/tek4662_gpib.h>

#include <charconv>
#include <cmath>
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
    case 'T': return GpibCommand{26, 1};
    case 'G': return GpibCommand{24, 1};
    case 'C': return GpibCommand{27, 1};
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
        if (talking && !controller->unaddress())
        {
            return {0, true};
        }
        talking = false;
        const bool addressed = controller->listen(address, secondary);
        const bool written = addressed && (data.empty() || controller->write(data, true));
        const bool released = controller->unaddress();
        expectingInput = written && released && (command == "C" || command == "G");
        return written && released ? gks::TerminalWriteResult{end + 1, false}
            : gks::TerminalWriteResult{0, true};
    }

    bool supportsRead() const override { return true; }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return read(bytes, capacity, true);
    }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return read(bytes, capacity, false);
    }

private:
    gks::TerminalReadResult read(char *bytes, std::size_t capacity, bool wait)
    {
        using gks::TerminalReadStatus;
        if (!expectingInput)
        {
            return {TerminalReadStatus::Timeout, 0};
        }
        if (!talking)
        {
            if ((controller->servicePending(address) && !controller->serialPoll(address))
                || !controller->talk(address))
            {
                return {TerminalReadStatus::Failed, 0};
            }
            talking = true;
        }
        return controller->read(bytes, capacity, wait);
    }

    const std::unique_ptr<gks::Tek4662GpibController> controller;
    const Guint address;
    const bool msa;
    bool expectingInput = false;
    bool talking = false;
};
} // namespace

namespace
{
std::optional<Gfloat> parseGpibNumber(std::string_view field)
{
    const std::size_t start = field.find_first_not_of(' ');
    if (start == std::string_view::npos)
    {
        return std::nullopt;
    }
    field.remove_prefix(start);
    field.remove_suffix(field.size() - field.find_last_not_of(' ') - 1);
    if (field.front() == '+')
    {
        field.remove_prefix(1);
    }
    if (field.empty())
    {
        return std::nullopt;
    }
    Gfloat value = 0;
    const char *last = field.data() + field.size();
    const std::from_chars_result parsed = std::from_chars(field.data(), last, value);
    if (parsed.ec != std::errc{} || parsed.ptr != last || !std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}
} // namespace

gks::Tek4662GpibPoint gks::takeTek4662GpibPoint(std::string &bytes)
{
    const std::size_t end = bytes.find("\r\n");
    if (end == std::string::npos)
    {
        return {{}, bytes.size() > 96, false, false};
    }
    const std::string record = bytes.substr(0, end);
    bytes.erase(0, end + 2);
    const std::string_view fields(record);
    const std::size_t first = fields.find(',');
    if (first == std::string_view::npos)
    {
        return {{}, true, false, parseGpibNumber(fields).has_value()};
    }
    const std::size_t second = fields.find(',', first + 1);
    if (second == std::string_view::npos)
    {
        return {{}, true, false, false};
    }
    const std::optional<Gfloat> x = parseGpibNumber(fields.substr(0, first));
    const std::optional<Gfloat> y = parseGpibNumber(fields.substr(first + 1, second - first - 1));
    const std::optional<Gfloat> pen = parseGpibNumber(fields.substr(second + 1));
    if (!x || !y || !pen || (*pen != 0 && *pen != 1))
    {
        return {{}, true, false, false};
    }
    return {{*x * 20, *y * 20}, true, true, false};
}

std::unique_ptr<gks::TerminalByteSink> gks::openTek4662GpibStream(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa)
{
    if (!controller || address > 30)
    {
        return nullptr;
    }
    return std::make_unique<Tek4662GpibStream>(std::move(controller), address, msa);
}
