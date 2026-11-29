#include <gks/tek4663.h>
#include <gks/plotter_capture.h>

#include <memory>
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

bool parseAddress(std::string_view &path, char &address)
{
    if (!consumePrefix(path, "address="))
    {
        return true;
    }
    if (path.size() < 2 || path[1] != ':' || path.front() < 'A' || path.front() > 'D')
    {
        return false;
    }
    address = path.front();
    path.remove_prefix(2);
    return true;
}

class Tek4663Protocol : public gks::TerminalProtocol
{
public:
    explicit Tek4663Protocol(char address) : address(address) {}

    void open(std::string &output) override
    {
        control("E", output);
        control("CC3\x1a", output);
    }

    void resynchronize(std::string &output) override { open(output); }
    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}
    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}

private:
    void control(std::string_view command, std::string &output) const
    {
        output.push_back('\x1b');
        output.push_back(address);
        output.append(command);
    }

    const char address;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openTek4663(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    char address = 'A';
    if (!parseAddress(path, address) || !isPlotterCapturePath(path))
    {
        return nullptr;
    }
    return openCharacterTerminal(openTerminalByteStream(path.data()),
        std::make_unique<Tek4663Protocol>(address));
}
