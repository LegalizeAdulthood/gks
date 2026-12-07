#pragma once

#include <gks/gks.h>

#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace gks
{
inline void appendTekInteger(int value, std::string &output, bool escapeDel = false)
{
    const unsigned int magnitude = value < 0 ? 0u - static_cast<unsigned int>(value)
        : static_cast<unsigned int>(value);
    int shift = 4;
    while ((magnitude >> shift) > 0x3f)
    {
        shift += 6;
    }
    if (magnitude >= 16)
    {
        for (; shift >= 4; shift -= 6)
        {
            const char byte = static_cast<char>(0x40 | ((magnitude >> shift) & 0x3f));
            if (escapeDel && byte == '\x7f')
            {
                output.append("\x1b?");
            }
            else
            {
                output.push_back(byte);
            }
        }
    }
    output.push_back(static_cast<char>((value < 0 ? 0x20 : 0x30) | (magnitude & 0x0f)));
}

inline void appendTek4115Coordinate(Gipoint point, std::string &output)
{
    appendTekInteger(point.x, output, true);
    appendTekInteger(point.y, output, true);
}

inline std::optional<unsigned int> takeTekUnsigned(std::string_view &bytes,
    int packedBytes = 3)
{
    unsigned int value = 0;
    for (int group = 0; group < packedBytes && !bytes.empty(); ++group)
    {
        unsigned char byte = bytes.front();
        bytes.remove_prefix(1);
        if (byte == '\x1b' && !bytes.empty() && bytes.front() == '?')
        {
            bytes.remove_prefix(1);
            byte = '\x7f';
        }
        if (byte >= 0x30 && byte <= 0x3f)
        {
            if (value > static_cast<unsigned int>(std::numeric_limits<int>::max()) >> 4)
            {
                break;
            }
            return (value << 4) | (byte & 0x0f);
        }
        if (byte < 0x40 || byte > 0x7f)
        {
            break;
        }
        if (value > std::numeric_limits<unsigned int>::max() >> 6)
        {
            break;
        }
        value = (value << 6) | (byte & 0x3f);
    }
    return std::nullopt;
}

inline void appendTekString(std::string_view value, std::string &output)
{
    appendTekInteger(static_cast<int>(value.size()), output);
    output.append(value);
}
}
