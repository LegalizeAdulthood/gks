#include <gks/marker.h>

#include <cmath>

namespace
{
void stroke(const Gpoint &center, Gfloat dx, Gfloat dy, const gks::PolylineVisitor &visit)
{
    visit({{center.x - dx, center.y - dy}, {center.x + dx, center.y + dy}});
}
} // namespace

void gks::forEachMarkerStroke(const Gpoint &center, Gint type, Gfloat radius,
    const PolylineVisitor &visit)
{
    constexpr Gfloat diagonal = 0.70710678f;
    constexpr Gfloat starSlope = 0.8660254f;
    switch (type)
    {
    case GMK_DOT:
        stroke(center, radius, 0.0f, visit);
        break;
    case GMK_PLUS:
        stroke(center, radius, 0.0f, visit);
        stroke(center, 0.0f, radius, visit);
        break;
    case GMK_CIRCLE:
    {
        constexpr int sides = 24;
        constexpr Gfloat fullTurn = 6.2831853f;
        std::vector<Gpoint> outline;
        outline.reserve(sides + 1);
        for (int i = 0; i < sides; ++i)
        {
            const Gfloat angle = fullTurn * i / sides;
            outline.push_back({center.x + radius * std::cos(angle),
                center.y + radius * std::sin(angle)});
        }
        outline.push_back(outline.front());
        visit(outline);
        break;
    }
    case GMK_DIAGONAL_CROSS:
        stroke(center, radius * diagonal, radius * diagonal, visit);
        stroke(center, radius * diagonal, -radius * diagonal, visit);
        break;
    default:
        stroke(center, radius, 0.0f, visit);
        stroke(center, radius * 0.5f, radius * starSlope, visit);
        stroke(center, radius * 0.5f, -radius * starSlope, visit);
        break;
    }
}
