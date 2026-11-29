#include <gks/wmf_writer.h>

#include <algorithm>
#include <limits>

namespace
{
constexpr std::uint64_t maxBytes = std::uint64_t{std::numeric_limits<std::uint32_t>::max()} * 2;
constexpr unsigned headerBytes = 18;
constexpr unsigned endRecordBytes = 6;
constexpr unsigned recordPrefixBytes = 6;
}

std::string gks::wmfPlaceableHeader()
{
    const std::uint16_t fields[]{0xcdd7, 0x9ac6, 0, 0, 0, wmfExtent, wmfExtent, wmfUnitsPerInch, 0, 0};
    std::uint16_t checksum = 0;
    std::string bytes;
    for (std::uint16_t value : fields)
    {
        appendWmfWord(bytes, value);
        checksum ^= value;
    }
    appendWmfWord(bytes, checksum);
    return bytes;
}

void gks::appendWmfWord(std::string &bytes, std::uint16_t value)
{
    bytes += static_cast<char>(value & 255);
    bytes += static_cast<char>(value >> 8);
}

void gks::appendWmfDword(std::string &bytes, std::uint32_t value)
{
    appendWmfWord(bytes, static_cast<std::uint16_t>(value));
    appendWmfWord(bytes, static_cast<std::uint16_t>(value >> 16));
}

bool gks::WmfWriter::fitsRecord(std::uint64_t frameBytes, std::uint64_t parameterBytes)
{
    constexpr std::uint64_t budget = maxBytes - headerBytes - endRecordBytes - recordPrefixBytes;
    return frameBytes <= budget && parameterBytes <= budget - frameBytes
        && parameterBytes % 2 <= budget - frameBytes - parameterBytes;
}

bool gks::WmfWriter::append(std::uint16_t function, std::string_view parameters)
{
    if (failed || function == 0 || !fitsRecord(records.size(), parameters.size()))
    {
        failed = true;
        return false;
    }

    const unsigned padding = static_cast<unsigned>(parameters.size() % 2);
    const std::uint32_t count = static_cast<std::uint32_t>((recordPrefixBytes + parameters.size() + padding) / 2);
    appendWmfDword(records, count);
    appendWmfWord(records, function);
    records.append(parameters);
    if (padding)
    {
        records += '\0';
    }
    largest = std::max(largest, count);
    return true;
}

bool gks::WmfWriter::words(std::uint16_t function, std::initializer_list<std::uint16_t> parameters)
{
    std::string bytes;
    for (std::uint16_t value : parameters)
    {
        appendWmfWord(bytes, value);
    }
    return append(function, bytes);
}

std::optional<std::string> gks::WmfWriter::finish(std::uint16_t objects) const
{
    if (failed)
    {
        return std::nullopt;
    }

    std::string bytes;
    appendWmfWord(bytes, 1);
    appendWmfWord(bytes, headerBytes / 2);
    appendWmfWord(bytes, 0x0300);
    appendWmfDword(bytes, static_cast<std::uint32_t>((headerBytes + records.size() + endRecordBytes) / 2));
    appendWmfWord(bytes, objects);
    appendWmfDword(bytes, largest);
    appendWmfWord(bytes, 0);
    bytes += records;
    appendWmfDword(bytes, endRecordBytes / 2);
    appendWmfWord(bytes, 0);
    return bytes;
}
