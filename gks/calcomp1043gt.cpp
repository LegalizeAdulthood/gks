#include <gks/calcomp1043gt.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
bool parseSheet(std::string_view &address, gks::Calcomp1043gtSheet &sheet)
{
    constexpr std::string_view prefix = "sheet=";
    if (address.substr(0, prefix.size()) != prefix)
    {
        return true;
    }
    address.remove_prefix(prefix.size());
    for (Gint *value : {&sheet.origin.x, &sheet.origin.y, &sheet.span.x,
        &sheet.span.y, &sheet.stepsPerInch})
    {
        const std::size_t comma = address.find(',');
        if (comma == std::string_view::npos)
        {
            return false;
        }
        const char *end = address.data() + comma;
        const std::from_chars_result parsed = std::from_chars(address.data(), end, *value);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
        {
            return false;
        }
        address.remove_prefix(comma + 1);
    }
    const std::size_t colon = address.find(':');
    const std::string_view orientation = address.substr(0, colon);
    if (colon == std::string_view::npos
        || (orientation != "landscape" && orientation != "portrait"))
    {
        return false;
    }
    sheet.landscape = orientation == "landscape";
    address.remove_prefix(colon + 1);
    return true;
}

class Calcomp1043gtProtocol : public gks::TerminalProtocol
{
public:
    void open([[maybe_unused]] std::string &output) override {}
    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}
    void clear([[maybe_unused]] std::string &output) override {}
    void close([[maybe_unused]] std::string &output) override {}
    void resynchronize([[maybe_unused]] std::string &output) override {}
};
} // namespace

bool gks::CalcompPciRecords::append(std::string_view command, std::string &output)
{
    // Bound the host's output to 119 bytes including the OrCAD framing.
    // This is a host limit, independent of the plotter's buffer capacity.
    constexpr std::size_t capacity = 117;
    if (command.size() > capacity || std::any_of(command.begin(), command.end(),
            [](unsigned char value) { return value >= 64; }))
    {
        return false;
    }
    if (payload.size() + command.size() > capacity)
    {
        flush(output);
    }
    for (unsigned char value : command)
    {
        payload.push_back(static_cast<char>(0x20 + value));
    }
    return true;
}

void gks::CalcompPciRecords::flush(std::string &output)
{
    if (!payload.empty())
    {
        output.push_back('\x02');
        output.append(payload);
        output.push_back('\x03');
        payload.clear();
    }
}

Gpoint gks::Calcomp1043gtSheet::meters() const
{
    const Gipoint size = raster();
    const Gfloat metersPerStep = 0.0254f / stepsPerInch;
    return {(size.x - 1) * metersPerStep, (size.y - 1) * metersPerStep};
}

Gipoint gks::Calcomp1043gtSheet::pciPoint(Gpoint point) const
{
    const Gint x = static_cast<Gint>(std::lround(point.x));
    const Gint y = static_cast<Gint>(std::lround(point.y));
    return landscape ? Gipoint{origin.x + (span.x - y), origin.y + x}
        : Gipoint{origin.x + x, origin.y + y};
}

bool gks::Calcomp1043gtSheet::valid() const
{
    // Keep all raster indices exactly representable in GKS floating coordinates.
    constexpr Gint maxSpan = (1 << std::numeric_limits<Gfloat>::digits) - 1;
    constexpr Gint maxPosition = std::numeric_limits<Gint>::max();
    return stepsPerInch > 0 && span.x > 0 && span.y > 0
        && span.x <= maxSpan && span.y <= maxSpan
        && origin.x <= maxPosition - span.x && origin.y <= maxPosition - span.y;
}

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gt(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    Calcomp1043gtSheet sheet = calcomp1043gtDefaultSheet;
    if (!parseSheet(address, sheet) || !sheet.valid())
    {
        return nullptr;
    }
    return openCalcomp1043gtWithSink(openTerminalByteStream(address.data()), sheet);
}

std::unique_ptr<gks::Workstation> gks::openCalcomp1043gtWithSink(
    std::unique_ptr<TerminalByteSink> sink, Calcomp1043gtSheet sheet)
{
    if (!sheet.valid())
    {
        return nullptr;
    }
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp1043gtProtocol>(),
        sheet.raster());
}
