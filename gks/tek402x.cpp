#include <gks/character_terminal.h>
#include <gks/tek402x.h>

#include <charconv>
#include <string>

namespace
{
constexpr Gint maximumWorkspaceRows = 33;

class Tek402xProtocol : public gks::TerminalProtocol
{
public:
    explicit Tek402xProtocol(Gint rows) : rows(rows) {}

    void open(std::string &output) override
    {
        output += "!WOR " + std::to_string(rows) + "\r";
        output += "!MON H K\r";
        output += "!GRA 1," + std::to_string(rows) + ",1,80\r";
        output += "!SHR N\r";
    }

    void clear(std::string &output) override { output += "!ERA G\r"; }
    void close(std::string &output) override { output += "!MON H K\r"; }
    void resynchronize(std::string &output) override { output += "\r!MON H K\r!SHR N\r"; }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points, [[maybe_unused]] Gint type,
        [[maybe_unused]] Gint color, [[maybe_unused]] std::string &output,
        [[maybe_unused]] Gfloat width) override {}

private:
    Gint rows;
};

bool readOption(std::string_view &address, std::string_view prefix, Gint &value)
{
    address.remove_prefix(prefix.size());
    const std::size_t end = address.find(':');
    if (end == std::string_view::npos)
    {
        return false;
    }
    const char *const last = address.data() + end;
    const std::from_chars_result parsed = std::from_chars(address.data(), last, value);
    address.remove_prefix(end + 1);
    return parsed.ec == std::errc{} && parsed.ptr == last;
}
}

std::unique_ptr<gks::Workstation> gks::openTek4025(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }

    std::string_view address{connection};
    Gint rows = tek4025DefaultRows;
    // Graphics require installed memory option 23, 24, 25, or 26. These
    // options affect available glyph storage, not the size of a cell.
    if (address.substr(0, 7) == "memory=")
    {
        Gint option = 0;
        if (!readOption(address, "memory=", option) || option < 23 || option > 26)
        {
            return nullptr;
        }
    }
    if (address.substr(0, 5) == "rows=" && (!readOption(address, "rows=", rows) ||
        rows < 2 || rows > maximumWorkspaceRows))
    {
        return nullptr;
    }
    if (address.empty())
    {
        return nullptr;
    }

    return openCharacterTerminal(openTerminalByteStream(address.data()),
        std::make_unique<Tek402xProtocol>(rows), Gipoint{tek402xWidth, rows * tek402xCellHeight});
}
