#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace gks::whizzard
{
inline constexpr char graphicsMode = '\x1d';
inline constexpr char terminalMode = '\x1f';

enum class ReplyTerminator { Cr, CrLf, CrEot, CrEtx };
enum class ReplyState { Incomplete, Ready, Invalid };

constexpr char encodeGroup(unsigned value)
{
    const unsigned group = value & 0x3f;
    return static_cast<char>(group == 0x3f ? group : group | 0x40);
}

constexpr bool isGroup(char byte)
{
    return byte == '?' || (byte >= '@' && byte <= '~');
}

constexpr unsigned decodeGroup(char byte)
{
    return static_cast<unsigned char>(byte) & 0x3f;
}

inline void appendGroup(std::string &payload, unsigned value)
{
    payload += encodeGroup(value);
}

inline void appendCoordinate(std::string &payload, unsigned value)
{
    appendGroup(payload, value >> 6);
    appendGroup(payload, value);
}

inline void appendWord(std::string &payload, std::uint16_t value)
{
    appendGroup(payload, value >> 12);
    appendCoordinate(payload, value);
}

inline void appendGraphicsString(std::string &payload, std::string_view text)
{
    payload.append(text);
    payload += graphicsMode;
}

inline void appendCommand(std::string &output, std::string_view payload)
{
    output += graphicsMode;
    output.append(payload);
    output += terminalMode;
}

inline ReplyState takeReply(std::string &pending, ReplyTerminator terminator,
    std::string &payload)
{
    const std::size_t end = pending.find('\r');
    if (end == std::string::npos)
    {
        return ReplyState::Incomplete;
    }
    std::size_t size = end + 1;
    if (terminator != ReplyTerminator::Cr)
    {
        if (pending.size() == size)
        {
            return ReplyState::Incomplete;
        }
        constexpr char tails[]{'\0', '\n', '\x04', '\x03'};
        if (pending[size] != tails[static_cast<unsigned>(terminator)])
        {
            return ReplyState::Invalid;
        }
        ++size;
    }
    payload.assign(pending, 0, end);
    pending.erase(0, size);
    return ReplyState::Ready;
}
}
