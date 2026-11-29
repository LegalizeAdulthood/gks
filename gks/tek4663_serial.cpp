#include <gks/tek4663_serial.h>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace
{
constexpr std::size_t fieldSize = 10;
constexpr std::size_t blockSize = fieldSize * 3 + 2;

std::optional<double> decodeNumber(std::string_view field)
{
    const std::size_t start = field.find_first_not_of(' ');
    if (start == std::string_view::npos)
    {
        return std::nullopt;
    }
    field.remove_prefix(start);
    field.remove_suffix(field.size() - field.find_last_not_of(' ') - 1);
    double value = 0;
    const char *end = field.data() + field.size();
    const std::from_chars_result parsed = std::from_chars(field.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}
} // namespace

std::optional<gks::Tek4663Reply> gks::takeTek4663Ascii(std::string &bytes, char signature,
    std::string_view ending)
{
    bytes.erase(std::remove_if(bytes.begin(), bytes.end(),
        [](char byte) { return byte == '\x11' || byte == '\x13'; }), bytes.end());
    if (bytes.size() > 4096)
    {
        bytes.clear();
        return Tek4663Reply{Tek4663ReplyKind::Invalid};
    }
    while (!ending.empty() && std::string_view(bytes).substr(0, ending.size()) == ending)
    {
        bytes.erase(0, ending.size());
    }
    if (bytes.empty() || (!ending.empty() && bytes.size() < ending.size()
            && ending.substr(0, bytes.size()) == bytes))
    {
        return std::nullopt;
    }

    const std::size_t prefix = bytes.front() == signature ? 1 : 0;
    if (bytes.size() <= prefix)
    {
        return std::nullopt;
    }
    const std::string_view wire = std::string_view(bytes).substr(prefix);
    if (wire.front() == 'A' || wire.front() == 'I')
    {
        const Tek4663ReplyKind kind = wire.front() == 'A'
            ? Tek4663ReplyKind::Accepted : Tek4663ReplyKind::Rejected;
        bytes.erase(0, prefix + 1);
        return Tek4663Reply{kind};
    }
    if (wire.size() < blockSize)
    {
        return std::nullopt;
    }

    const std::optional<double> first = decodeNumber(wire.substr(0, fieldSize));
    const std::optional<double> second = decodeNumber(wire.substr(fieldSize + 1, fieldSize));
    const std::optional<double> tag = decodeNumber(wire.substr(2 * fieldSize + 2, fieldSize));
    const bool separators = wire[fieldSize] == ',' && wire[2 * fieldSize + 1] == ',';
    bytes.erase(0, prefix + blockSize);
    if (!first || !second || !tag || !separators || *tag < 0 || *tag > 3 || std::floor(*tag) != *tag)
    {
        return Tek4663Reply{Tek4663ReplyKind::Invalid};
    }
    return Tek4663Reply{Tek4663ReplyKind::Data, *first, *second, static_cast<Gint>(*tag)};
}
