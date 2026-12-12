#pragma once

#include <example.h>

#include <array>
#include <cmath>

namespace example
{
inline void disk(Gpoint center, Gfloat radius, Gint color)
{
    std::array<Gpoint, 32> boundary{};
    for (std::size_t index = 0; index < boundary.size(); ++index)
    {
        const Gfloat angle = 6.28318530718f * static_cast<Gfloat>(index) / boundary.size();
        boundary[index] = {center.x + radius * std::cos(angle),
            center.y + radius * std::sin(angle)};
    }
    check(gsetfillcolorind(color));
    check(gfillarea(static_cast<Gint>(boundary.size()), boundary.data()));
}
}
