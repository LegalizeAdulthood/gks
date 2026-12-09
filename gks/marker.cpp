#include <gks/marker.h>

#include <gks/hp135x_markers.h>
#include <gks/tek.h>

#include <algorithm>
#include <array>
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
// Vector approximations of the firmware dot patterns for scaled and clipped marks.
void rasterPreset(const Gpoint &center, Gfloat radius, const Gpoint &direction,
    const std::array<unsigned char, 7> &rows, const gks::PolylineVisitor &visit)
{
    const Gfloat length = std::hypot(direction.x, direction.y);
    const Gpoint up = length > 0 && std::isfinite(length)
        ? Gpoint{direction.x / length, direction.y / length} : Gpoint{0, 1};
    const auto point = [&](Gfloat x, Gfloat y) -> Gpoint
    {
        return {center.x + radius * (x * up.y + y * up.x) / 3,
            center.y + radius * (-x * up.x + y * up.y) / 3};
    };
    for (int row = 0; row < 7; ++row)
    {
        int column = 0;
        while (column < 7)
        {
            const int start = column++;
            if ((rows[row] & (1 << start)) == 0)
            {
                continue;
            }
            while (column < 7 && (rows[row] & (1 << column)) != 0)
            {
                ++column;
            }
            const Gfloat left = std::max(-3.0f, start - 3.25f);
            const Gfloat right = std::min(3.0f, column - 3.75f);
            const Gfloat y = static_cast<Gfloat>(3 - row);
            visit({point(left, y), point(right, y)});
        }
    }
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
    case GMK_TEK_SMALL_PLUS:
        orientedStroke(center, radius, up, {{-0.67f, 0}, {0.67f, 0}}, visit);
        orientedStroke(center, radius, up, {{0, -0.67f}, {0, 0.67f}}, visit);
        break;
    case GMK_TEK_SQUARE:
    case GMK_TEK_SQUARE_DOT:
        orientedStroke(center, radius, up, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}}, visit);
        if (type == GMK_TEK_SQUARE_DOT)
        {
            orientedStroke(center, radius, up, {{-0.09f, 0}, {0.09f, 0}}, visit);
        }
        break;
    case GMK_TEK_DOTTED_DIAMOND:
        rasterPreset(center, radius, up, {8, 20, 34, 65, 34, 20, 8}, visit);
        break;
    case GMK_TEK_HATCHED_DIAMOND:
        rasterPreset(center, radius, up, {8, 20, 42, 85, 42, 20, 8}, visit);
        break;
    case GMK_TEK_INVERSE_PLUS:
        rasterPreset(center, radius, up, {127, 119, 119, 65, 119, 119, 127}, visit);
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
