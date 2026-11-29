#include <gks/tek4663.h>
#include <gks/plotter_capture.h>

#include <array>
#include <cmath>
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

struct Media
{
    std::string_view name;
    Gpoint drafting;
    Gpoint graphing;
};

constexpr std::array<Media, 6> media{{
    {"C", {533.4f, 393.7f}, {520.7f, 406.4f}},
    {"B", {400.3f, 260.1f}, {381.0f, 254.0f}},
    {"A", {266.7f, 196.6f}, {254.0f, 177.8f}},
    {"A2", {574.0f, 400.0f}, {564.0f, 400.0f}},
    {"A3", {400.0f, 277.0f}, {390.0f, 277.0f}},
    {"A4", {277.0f, 190.0f}, {277.0f, 185.0f}}
}};

std::optional<Gipoint> parsePage(std::string_view &path)
{
    const Media *selected = &media.front();
    if (consumePrefix(path, "paper="))
    {
        const std::size_t end = path.find(':');
        const auto match = std::find_if(media.begin(), media.end(),
            [&](const Media &entry) { return entry.name == path.substr(0, end); });
        if (end == std::string_view::npos || match == media.end())
        {
            return std::nullopt;
        }
        selected = &*match;
        path.remove_prefix(end + 1);
    }
    const bool graphing = consumePrefix(path, "margins=graphing:");
    const bool vertical = consumePrefix(path, "vertical:");
    if (vertical && (selected->name == "C" || selected->name == "A2"))
    {
        // Table 1-6 leaves these platen-clipped dimensions unspecified.
        return std::nullopt;
    }
    const Gpoint bounds = graphing ? selected->graphing : selected->drafting;
    const Gint shortAxis = static_cast<Gint>(std::lround(4096 * bounds.y / bounds.x));
    return vertical ? Gipoint{shortAxis, 4096} : Gipoint{4096, shortAxis};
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
    if (!parseAddress(path, address))
    {
        return nullptr;
    }
    const std::optional<Gipoint> raster = parsePage(path);
    if (!raster || !isPlotterCapturePath(path))
    {
        return nullptr;
    }
    return openCharacterTerminal(openTerminalByteStream(path.data()),
        std::make_unique<Tek4663Protocol>(address), raster);
}
