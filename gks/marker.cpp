#include <gks/marker.h>

#include <gks/hp135x_markers.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace
{
void stroke(const Gpoint &center, Gfloat dx, Gfloat dy, const gks::PolylineVisitor &visit)
{
    visit({{center.x - dx, center.y - dy}, {center.x + dx, center.y + dy}});
}
void orientedStroke(const Gpoint &center, Gfloat radius, const Gpoint &direction,
    std::initializer_list<Gpoint> points, const gks::PolylineVisitor &visit)
{
    const Gfloat length = std::hypot(direction.x, direction.y);
    const Gpoint up = length > 0 && std::isfinite(length)
        ? Gpoint{direction.x / length, direction.y / length} : Gpoint{0, 1};
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (const Gpoint &point : points)
    {
        path.push_back({center.x + radius * (point.x * up.y + point.y * up.x),
            center.y + radius * (-point.x * up.x + point.y * up.y)});
    }
    visit(path);
}
} // namespace

bool gks::MarkerPixelClip::intersects(double x, double y, double radius) const
{
    return left <= right && top <= bottom
        && x + radius >= left && x - radius <= right
        && y + radius >= top && y - radius <= bottom;
}

gks::MarkerPixelClip gks::markerPixelClip(const Gtran &transform, const Glimit *clip,
    Gfloat scale, int width, int height)
{
    const Glimit &window = transform.w;
    const Glimit bounds = clip ? Glimit{
        std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
        std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)}
        : window;
    const Gpoint lower = mapWorkstationPoint({bounds.xmin, bounds.ymin}, transform, scale);
    const Gpoint upper = mapWorkstationPoint({bounds.xmax, bounds.ymax}, transform, scale);
    return {
        std::max(0.0, std::ceil(static_cast<double>(lower.x))),
        std::min<double>(width - 1, std::floor(upper.x)),
        std::max(0.0, height - 1 - std::floor(static_cast<double>(upper.y))),
        std::min<double>(height - 1, height - 1 - std::ceil(lower.y))
    };
}

void gks::forEachMarkerStroke(const Gpoint &center, Gint type, Gfloat radius,
    const PolylineVisitor &visit, const Gpoint &up)
{
    constexpr Gfloat diagonal = 0.70710678f;
    constexpr Gfloat starSlope = 0.8660254f;
    switch (type)
    {
    case GMK_HP135X_HORIZONTAL_TICK:
        orientedStroke(center, radius, up, {{-1, 0}, {1, 0}}, visit);
        break;
    case GMK_HP135X_VERTICAL_TICK:
        orientedStroke(center, radius, up, {{0, -1}, {0, 1}}, visit);
        break;
    case GMK_HP135X_RECTANGLE:
        orientedStroke(center, radius, up,
            {{-1, -0.5f}, {1, -0.5f}, {1, 0.5f}, {-1, 0.5f}, {-1, -0.5f}}, visit);
        break;
    case GMK_HP135X_DIAMOND:
        orientedStroke(center, radius, up, {{-1, 0}, {0, -1}, {1, 0}, {0, 1}, {-1, 0}}, visit);
        break;
    case GMK_HP135X_LEFT_POINTER:
        orientedStroke(center, radius, up, {{-0.2f, 0.7f}, {-1, 0}, {-0.2f, -0.7f}}, visit);
        orientedStroke(center, radius, up, {{-1, 0}, {1, 0}}, visit);
        break;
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
