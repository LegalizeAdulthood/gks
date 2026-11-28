#pragma once

#include <charconv>
#include <string_view>

namespace gks::hp
{
inline constexpr std::string_view showGraphics = "\x1b*dC";
inline constexpr std::string_view hideGraphics = "\x1b*dD";
inline constexpr std::string_view clearGraphics = "\x1b*dA";

inline bool readDecimal(std::string_view &report, int &value)
{
    const std::size_t comma = report.find(',');
    std::string_view field = report.substr(0, comma);
    if (!field.empty() && field.front() == '+')
    {
        field.remove_prefix(1);
    }
    if (field.empty())
    {
        return false;
    }
    const char *end = field.data() + field.size();
    const std::from_chars_result parsed = std::from_chars(field.data(), end, value);
    report.remove_prefix(comma == std::string_view::npos ? report.size() : comma + 1);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}
}
