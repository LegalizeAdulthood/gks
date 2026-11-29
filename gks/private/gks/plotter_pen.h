#pragma once

#include <gks/gks.h>

#include <array>
#include <charconv>
#include <optional>
#include <string_view>

namespace gks
{
inline std::optional<Gcobundl> consumePlotterInk(std::string_view &address, char separator)
{
    if (address.size() <= 6 || address[6] != separator)
    {
        return std::nullopt;
    }
    unsigned rgb = 0;
    const char *end = address.data() + 6;
    const std::from_chars_result parsed = std::from_chars(address.data(), end, rgb, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
    {
        return std::nullopt;
    }
    address.remove_prefix(7);
    return Gcobundl{((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f,
        (rgb & 255) / 255.0f};
}

template<std::size_t Size>
Gint nearestPlotterInk(const Gcobundl &color, const std::array<Gcobundl, Size> &inks,
    std::size_t count = Size)
{
    Gint best = 1;
    Gfloat smallest = 4;
    for (Gint slot = 1; slot < static_cast<Gint>(count); ++slot)
    {
        const Gcobundl ink = inks[slot];
        const Gfloat red = ink.red - color.red;
        const Gfloat green = ink.green - color.green;
        const Gfloat blue = ink.blue - color.blue;
        const Gfloat distance = red * red + green * green + blue * blue;
        if (distance < smallest)
        {
            best = slot;
            smallest = distance;
        }
    }
    return best;
}
}
