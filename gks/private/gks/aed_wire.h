#pragma once

#include <gks/gks.h>

#include <optional>
#include <string>
#include <string_view>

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

inline unsigned int byte(char value)
{
    return static_cast<unsigned char>(value);
}

inline unsigned int word(std::string_view bytes)
{
    return (byte(bytes[0]) << 8) | byte(bytes[1]);
}

inline std::optional<Gipoint> decodePoint(std::string_view bytes)
{
    if (bytes.size() != 3)
    {
        return std::nullopt;
    }
    const unsigned int high = byte(bytes[0]);
    return Gipoint{static_cast<Gint>((high & 0xf0) << 4 | byte(bytes[1])),
        static_cast<Gint>((high & 0x0f) << 8 | byte(bytes[2]))};
}
}
