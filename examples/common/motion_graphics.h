#pragma once

#include <example.h>

#include <algorithm>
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

inline void arrow(Gpoint start, Gpoint end, Gint color)
{
    const Gfloat dx = end.x - start.x;
    const Gfloat dy = end.y - start.y;
    const Gfloat length = std::hypot(dx, dy);
    if (length < 0.002f)
    {
        return;
    }

    const Gfloat head = std::min(0.027f, length * 0.44f);
    const Gfloat x = dx / length;
    const Gfloat y = dy / length;
    const Gpoint base{end.x - head * x, end.y - head * y};
    const Gfloat width = 0.44f * head;
    line({start, base}, color);
    shape({end, {base.x - width * y, base.y + width * x},
        {base.x + width * y, base.y - width * x}}, color);
}
}
