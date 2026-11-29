#include <gks/plotter_capture.h>
#include <gks/tek4662.h>

#include <utility>

namespace
{
bool consumePrefix(std::string_view &value, std::string_view prefix)
{
    if (value.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    value.remove_prefix(prefix.size());
    return true;
}

bool parseSetup(std::string_view &path, gks::Tek4662Setup &setup)
{
    if (consumePrefix(path, "address="))
    {
        if (path.size() < 2 || path[1] != ':')
        {
            return false;
        }
        setup.address = path.front();
        path.remove_prefix(2);
    }
    return setup.address >= 'A' && setup.address <= 'D';
}

class Tek4662Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4662Protocol(gks::Tek4662Setup setup) : setup(setup) {}

    void open(std::string &output) override { control("E", output); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    void control(std::string_view command, std::string &output) const
    {
        output.push_back('\x1b');
        output.push_back(setup.address);
        output.append(command);
    }

    const gks::Tek4662Setup setup;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4662(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    Tek4662Setup setup;
    if (!parseSetup(path, setup) || !isPlotterCapturePath(path))
    {
        return nullptr;
    }
    return openTek4662WithSink(openTerminalByteStream(path.data()), setup);
}

std::unique_ptr<gks::Workstation> gks::openTek4662WithSink(
    std::unique_ptr<TerminalByteSink> sink, Tek4662Setup setup)
{
    if (setup.address < 'A' || setup.address > 'D')
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4662Protocol>(setup),
        tek4662Raster);
}
