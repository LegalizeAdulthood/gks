#include <gks/plotter_capture.h>
#include <gks/tek4661.h>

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

bool consumeScale(std::string_view &path, char separator, bool &half)
{
    half = consumePrefix(path, "half");
    if ((!half && !consumePrefix(path, "full")) || path.empty() || path.front() != separator)
    {
        return false;
    }
    path.remove_prefix(1);
    return true;
}

bool parseSetup(std::string_view &path, gks::Tek4661Setup &setup)
{
    if (consumePrefix(path, "address="))
    {
        if (path.size() < 2 || path.front() < '0' || path.front() > '9' || path[1] != ':')
        {
            return false;
        }
        setup.addressGroup = path.front() - '0';
        path.remove_prefix(2);
    }
    return !consumePrefix(path, "scale=")
        || (consumeScale(path, ',', setup.halfX) && consumeScale(path, ':', setup.halfY));
}

class Tek4661Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4661Protocol(gks::Tek4661Setup setup) : setup(setup) {}

    void open(std::string &output) override
    {
        output.append("# 4661 ADDRESS ");
        output.push_back(addressDigit());
        output.append(" SCALE ").append(setup.halfX ? "HALF," : "FULL,");
        output.append(setup.halfY ? "HALF\n" : "FULL\n");
        remote(4, output);
        output.push_back('\n');
    }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}

private:
    char addressDigit() const { return static_cast<char>('0' + setup.addressGroup); }

    void remote(Gint function, std::string &output) const
    {
        output.append("REMOTE ");
        output.push_back(addressDigit());
        output.push_back(static_cast<char>('0' + function));
    }

    const gks::Tek4661Setup setup;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4661(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    Tek4661Setup setup;
    if (!parseSetup(path, setup) || !isPlotterCapturePath(path))
    {
        return nullptr;
    }
    return openTek4661WithSink(openTerminalByteStream(path.data()), setup);
}

std::unique_ptr<gks::Workstation> gks::openTek4661WithSink(
    std::unique_ptr<TerminalByteSink> sink, Tek4661Setup setup)
{
    if (setup.addressGroup < 0 || setup.addressGroup > 9)
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Tek4661Protocol>(setup),
        tek4661Raster);
}
