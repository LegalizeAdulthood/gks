#pragma once

#include <terminal_capture.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace terminal_test
{
inline TerminalBytes expandHpVectors(std::string_view bytes)
{
    constexpr std::string_view packedStart = "\x1b*pia";
    TerminalBytes expanded;
    std::size_t cursor = 0;
    for (std::size_t start = bytes.find(packedStart); start != std::string_view::npos;
        start = bytes.find(packedStart, cursor))
    {
        expanded.bytes.append(bytes.substr(cursor, start - cursor));
        const std::size_t first = start + packedStart.size();
        const std::size_t end = bytes.find('Z', first);
        if (end == std::string_view::npos)
        {
            ADD_FAILURE() << "Unterminated packed HP plot";
            return {std::string(bytes)};
        }

        expanded.bytes.append("\x1b*pfa");
        Gipoint point{};
        bool relative = false;
        bool firstPoint = true;
        for (std::size_t i = first; i < end;)
        {
            if (bytes[i] == 'i' || bytes[i] == 'j')
            {
                relative = bytes[i++] == 'j';
                continue;
            }
            const std::size_t length = relative ? 2 : 4;
            const std::string_view address = bytes.substr(i, length);
            if (length > end - i || !std::all_of(address.begin(), address.end(),
                    [](char byte) { return byte >= ' ' && byte <= '?'; }))
            {
                ADD_FAILURE() << "Invalid packed HP plot address";
                return {std::string(bytes)};
            }
            if (relative)
            {
                const int dx = address[0] - ' ';
                const int dy = address[1] - ' ';
                point.x += dx >= 16 ? dx - 32 : dx;
                point.y += dy >= 16 ? dy - 32 : dy;
            }
            else
            {
                point.x = (address[0] - ' ') * 32 + (address[1] - ' ');
                point.y = (address[2] - ' ') * 32 + (address[3] - ' ');
            }
            if (!firstPoint)
            {
                expanded.bytes.push_back(' ');
            }
            expanded.bytes.append(std::to_string(point.x)).push_back(',');
            expanded.bytes.append(std::to_string(point.y));
            firstPoint = false;
            i += length;
        }
        expanded.bytes.push_back('Z');
        cursor = end + 1;
    }
    expanded.bytes.append(bytes.substr(cursor));
    return expanded;
}

class TestHpVectorCapture : public TestTerminalCapture
{
protected:
    explicit TestHpVectorCapture(Gwstype type, bool preserve = false, std::string_view prefix = {})
        : TestTerminalCapture(type, preserve, prefix) {}

    TerminalBytes readOutput() const
    {
        return expandHpVectors(TestTerminalCapture::readOutput().bytes);
    }
};
} // namespace terminal_test
