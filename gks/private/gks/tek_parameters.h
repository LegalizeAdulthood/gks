#pragma once

#include <string>
#include <string_view>

namespace gks
{
inline void appendTekInteger(int value, std::string &output)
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
            output.push_back(static_cast<char>(0x40 | ((magnitude >> shift) & 0x3f)));
        }
    }
    output.push_back(static_cast<char>((value < 0 ? 0x20 : 0x30) | (magnitude & 0x0f)));
}

inline void appendTekString(std::string_view value, std::string &output)
{
    appendTekInteger(static_cast<int>(value.size()), output);
    output.append(value);
}
}
