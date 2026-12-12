#pragma once

#include <example.h>

namespace example
{
// Ship coordinates cover a broadside view from stern at left to bow at right.
inline void ship(Gpoint origin, Gfloat scale, Gint hull, Gint cabin, Gint details)
{
    const auto point = [&](Gfloat x, Gfloat y) -> Gpoint
    {
        return {origin.x + x * scale, origin.y + y * scale};
    };

    shape({point(6, 19), point(86, 20), point(95, 25), point(90, 11),
        point(84, 6), point(17, 6), point(9, 12)}, hull);
    shape({point(26, 19), point(29, 29), point(63, 29), point(74, 20)}, cabin);
    shape({point(38, 28), point(38, 37), point(59, 37), point(63, 29)}, cabin);
    shape({point(47, 37), point(47, 46), point(53, 46), point(53, 37)}, cabin);

    for (const Gfloat x : {35.0f, 43.0f, 51.0f, 59.0f})
    {
        shape({point(x, 22), point(x + 4, 22), point(x + 4, 26), point(x, 26)}, details);
    }
    line({point(12, 13), point(84, 13), point(90, 18)}, details);
    line({point(49, 40), point(51, 40), point(51, 44)}, details);
    line({point(76, 20), point(76, 38), point(87, 23)}, cabin);
}
}
