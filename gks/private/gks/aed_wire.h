#pragma once

#include <gks/gks.h>

#include <string>

namespace gks::aed
{
inline void appendByte(std::string &output, unsigned int value)
{
    output.push_back(static_cast<char>(value & 0xff));
}

inline void appendWord(std::string &output, unsigned int value)
{
    appendByte(output, value >> 8);
    appendByte(output, value);
}

inline void appendPoint(std::string &output, Gipoint position)
{
    const unsigned int x = static_cast<unsigned int>(position.x);
    const unsigned int y = static_cast<unsigned int>(position.y);
    appendByte(output, ((x >> 8) & 0xf) << 4 | ((y >> 8) & 0xf));
    appendByte(output, x);
    appendByte(output, y);
}
}
