#include <gks/mx80.h>

#include <utility>

namespace
{
class Mx80Workstation : public gks::Workstation
{
public:
    explicit Mx80Workstation(std::unique_ptr<gks::TerminalByteSink> sink)
        : sink(std::move(sink))
    {
    }

    std::optional<Gipoint> rasterSize() const override { return gks::mx80DrawingRaster; }

    bool close() override
    {
        sink.reset();
        return true;
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
};
}

std::optional<gks::Mx80Connection> gks::parseMx80Connection(std::string_view connection)
{
    Mx80Density density = Mx80Density::Normal;
    constexpr std::string_view prefix = "density=";
    if (connection.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = connection.find(':');
        if (separator == std::string_view::npos)
        {
            return std::nullopt;
        }
        const std::string_view mode = connection.substr(prefix.size(), separator - prefix.size());
        if (mode == "double")
        {
            density = Mx80Density::Double;
        }
        else if (mode != "normal")
        {
            return std::nullopt;
        }
        connection.remove_prefix(separator + 1);
    }
    if (connection.empty())
    {
        return std::nullopt;
    }
    return Mx80Connection{density, connection};
}

std::unique_ptr<gks::Workstation> gks::openMx80(const Gconn *connection)
{
    const std::optional<Mx80Connection> printer = parseMx80Connection(connection ? connection : "");
    if (!printer)
    {
        return {};
    }
    const std::string transport(printer->transport);
    std::unique_ptr<TerminalByteSink> sink = openTerminalByteStream(transport.c_str());
    return sink ? std::make_unique<Mx80Workstation>(std::move(sink)) : nullptr;
}
