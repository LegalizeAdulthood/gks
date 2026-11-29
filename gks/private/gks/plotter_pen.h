#pragma once

#include <gks/gks.h>

#include <array>

namespace gks
{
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
