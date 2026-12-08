#include <gks/polyline.h>

#include <gks/hp239x.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
bool clipAxis(double origin, double delta, Gfloat min, Gfloat max,
    double &enter, double &leave)
{
    if (delta == 0.0)
    {
        return origin >= min && origin <= max;
    }

    const double lower = (min - origin) / delta;
    const double upper = (max - origin) / delta;
    enter = std::max(enter, std::min(lower, upper));
    leave = std::min(leave, std::max(lower, upper));
    return enter <= leave;
}

bool clipSegment(const Gpoint &first, const Gpoint &last, const Glimit &clip,
    Gpoint &clippedFirst, Gpoint &clippedLast, double &leave)
{
    const double dx = static_cast<double>(last.x) - first.x;
    const double dy = static_cast<double>(last.y) - first.y;
    double enter = 0.0;
    leave = 1.0;
    if (!clipAxis(first.x, dx, clip.xmin, clip.xmax, enter, leave)
        || !clipAxis(first.y, dy, clip.ymin, clip.ymax, enter, leave))
    {
        return false;
    }

    clippedFirst = enter == 0.0 ? first : Gpoint{
        static_cast<Gfloat>(first.x + enter * dx),
        static_cast<Gfloat>(first.y + enter * dy)};
    clippedLast = leave == 1.0 ? last : Gpoint{
        static_cast<Gfloat>(first.x + leave * dx),
        static_cast<Gfloat>(first.y + leave * dy)};
    return true;
}

std::vector<Gpoint> clipContourEdge(const std::vector<Gpoint> &points,
    Gfloat Gpoint::*axis, Gfloat edge, bool keepGreater)
{
    if (points.empty())
    {
        return {};
    }

    const auto inside = [=](const Gpoint &point)
    {
        return keepGreater ? point.*axis >= edge : point.*axis <= edge;
    };
    std::vector<Gpoint> result;
    result.reserve(points.size());
    Gpoint previous = points.back();
    bool previousInside = inside(previous);
    for (const Gpoint &point : points)
    {
        const bool pointInside = inside(point);
        if (previousInside != pointInside)
        {
            const double fraction = (edge - static_cast<double>(previous.*axis))
                / (static_cast<double>(point.*axis) - previous.*axis);
            Gpoint intersection{
                static_cast<Gfloat>(previous.x + fraction * (static_cast<double>(point.x) - previous.x)),
                static_cast<Gfloat>(previous.y + fraction * (static_cast<double>(point.y) - previous.y))
            };
            intersection.*axis = edge;
            result.push_back(intersection);
        }
        if (pointInside)
        {
            result.push_back(point);
        }
        previous = point;
        previousInside = pointInside;
    }
    return result;
}

class PolygonScan
{
public:
    explicit PolygonScan(const std::vector<Gpoint> &contour) : contour(contour)
    {
        crossings.reserve(contour.size());
    }

    const std::vector<Gfloat> &intersections(Gfloat y)
    {
        crossings.clear();
        for (std::size_t i = 0, j = contour.size() - 1; i < contour.size(); j = i++)
        {
            const Gpoint &a = contour[j];
            const Gpoint &b = contour[i];
            if ((a.y > y) != (b.y > y))
            {
                crossings.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
            }
        }
        std::sort(crossings.begin(), crossings.end());
        return crossings;
    }

private:
    const std::vector<Gpoint> &contour;
    std::vector<Gfloat> crossings;
};

} // namespace

void gks::forEachClippedPolyline(const std::vector<Gpoint> &points, const Glimit &clip,
    const PolylineVisitor &visit)
{
    std::vector<Gpoint> run;
    for (size_t i = 1; i < points.size(); ++i)
    {
        const Gpoint &first = points[i - 1];
        const Gpoint &last = points[i];
        Gpoint clippedFirst;
        Gpoint clippedLast;
        double leave;
        if (clipSegment(first, last, clip, clippedFirst, clippedLast, leave))
        {
            if (run.empty())
            {
                run.push_back(clippedFirst);
            }
            run.push_back(clippedLast);
            if (leave == 1.0)
            {
                continue;
            }
        }
        if (!run.empty())
        {
            visit(run);
            run.clear();
        }
    }
    if (!run.empty())
    {
        visit(run);
    }
}

std::initializer_list<Gint> gks::lineDashPattern(Gint lineType)
{
    // GR nominal widths and the Tektronix long-dash extension, in device coordinates.
    static constexpr std::initializer_list<Gint> dashed{8, 5};
    static constexpr std::initializer_list<Gint> longDash{16, 8};
    static constexpr std::initializer_list<Gint> dotted{1, 2};
    static constexpr std::initializer_list<Gint> dashDot{8, 4, 1, 4};
    // Device-space approximations of the HP 262x line samples for wide strokes.
    static constexpr std::initializer_list<Gint> hpShortDash{4, 5};
    static constexpr std::initializer_list<Gint> hpThreeDots{1, 2, 1, 2, 1, 6};
    static constexpr std::initializer_list<Gint> hpDashTwoDots{8, 3, 1, 3, 1, 3};
    switch (lineType)
    {
    case GLN_HP239X_PRESET_2: return longDash;
    case GLN_HP239X_PRESET_3: return hpShortDash;
    case GLN_HP239X_PRESET_6: return hpThreeDots;
    case GLN_HP239X_PRESET_7: return hpDashTwoDots;
    case GLN_DASHED: return dashed;
    case GLN_LONG_DASHED: return longDash;
    case GLN_DOTTED: return dotted;
    case GLN_DASHDOT: return dashDot;
    default: return {};
    }
}

void gks::forEachDashedPolyline(const std::vector<Gpoint> &points, Gint lineType,
    const PolylineVisitor &visit, Gfloat dashScale, double dashOffset)
{
    const std::initializer_list<Gint> pattern = lineDashPattern(lineType);
    forEachDashedPolyline(points, pattern.begin(), pattern.size(), visit, dashScale, dashOffset);
}

void gks::forEachDashedPolyline(const std::vector<Gpoint> &points, const Gint *pattern,
    std::size_t count, const PolylineVisitor &visit, Gfloat dashScale, double dashOffset)
{
    if (count == 0)
    {
        visit(points);
        return;
    }

    if (!(dashScale > 0) || !std::isfinite(dashScale))
    {
        return;
    }
    std::vector<Gpoint> run;
    std::size_t phase = 0;
    double remaining = static_cast<double>(pattern[phase]) * dashScale;
    if (dashOffset > 0)
    {
        double cycle = 0;
        for (std::size_t index = 0; index < count; ++index)
        {
            cycle += static_cast<double>(pattern[index]) * dashScale;
        }
        double skip = std::fmod(dashOffset, cycle);
        while (skip >= remaining)
        {
            skip -= remaining;
            phase = (phase + 1) % count;
            remaining = static_cast<double>(pattern[phase]) * dashScale;
        }
        remaining -= skip;
    }
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        const Gpoint &start = points[i - 1];
        const Gpoint &end = points[i];
        const double dx = static_cast<double>(end.x) - start.x;
        const double dy = static_cast<double>(end.y) - start.y;
        const double length = std::hypot(dx, dy);
        const auto at = [&](double distance) -> Gpoint
        {
            return distance == length ? end : Gpoint{
                static_cast<Gfloat>(start.x + dx * (distance / length)),
                static_cast<Gfloat>(start.y + dy * (distance / length))
            };
        };
        for (double offset = 0; offset < length;)
        {
            const double step = std::min(length - offset, remaining);
            const double next = std::min(length, offset + step);
            if (phase % 2 == 0)
            {
                if (run.empty())
                {
                    run.push_back(at(offset));
                }
                run.push_back(at(next));
            }
            offset = next;
            remaining -= step;
            if (remaining == 0)
            {
                if (!run.empty())
                {
                    visit(run);
                    run.clear();
                }
                phase = (phase + 1) % count;
                remaining = static_cast<double>(pattern[phase]) * dashScale;
            }
        }
    }
    if (!run.empty())
    {
        visit(run);
    }
}

std::vector<Gpoint> gks::clipFillContour(const std::vector<Gpoint> &points, const Glimit &clip)
{
    if (clip.xmin >= clip.xmax || clip.ymin >= clip.ymax)
    {
        return {};
    }

    // Edges connecting clipped runs lie on the clipping boundary. Overlapping
    // portions cancel when the renderer uses an even-odd fill rule.
    std::vector<Gpoint> result = clipContourEdge(points, &Gpoint::x, clip.xmin, true);
    result = clipContourEdge(result, &Gpoint::x, clip.xmax, false);
    result = clipContourEdge(result, &Gpoint::y, clip.ymin, true);
    return clipContourEdge(result, &Gpoint::y, clip.ymax, false);
}

Gfloat gks::workstationScale(const Gtran &transform)
{
    const Glimit &window = transform.w;
    const Glimit &viewport = transform.v;
    return std::min(
        (viewport.xmax - viewport.xmin) / (window.xmax - window.xmin),
        (viewport.ymax - viewport.ymin) / (window.ymax - window.ymin));
}

Gpoint gks::mapWorkstationPoint(const Gpoint &point, const Gtran &transform, Gfloat scale)
{
    return {
        transform.v.xmin + (point.x - transform.w.xmin) * scale,
        transform.v.ymin + (point.y - transform.w.ymin) * scale
    };
}

void gks::forEachDevicePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
    const PolylineVisitor &visit)
{
    const Glimit &window = transform.w;
    const Gfloat scale = workstationScale(transform);

    forEachClippedPolyline(points, window,
        [&](const std::vector<Gpoint> &path)
        {
            std::vector<Gpoint> devicePoints;
            devicePoints.reserve(path.size());
            for (const Gpoint &point : path)
            {
                devicePoints.push_back(mapWorkstationPoint(point, transform, scale));
            }
            visit(devicePoints);
        });
}

void gks::forEachFillSpan(const std::vector<Gpoint> &contour, const Gtran &transform,
    const Glimit *clip, const gks::PolylineVisitor &visit, Gint rowSpacing)
{
    if (contour.size() < 3 || rowSpacing < 1)
    {
        return;
    }

    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat originY = transform.v.ymin;
    const Glimit &window = transform.w;
    const auto [low, high] = std::minmax_element(contour.begin(), contour.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.y < b.y; });
    const Gfloat bottom = std::max(low->y, clip ? std::max(window.ymin, clip->ymin) : window.ymin);
    const Gfloat top = std::min(high->y, clip ? std::min(window.ymax, clip->ymax) : window.ymax);
    if (!(scale > 0 && bottom <= top))
    {
        return;
    }

    const int first = static_cast<int>(std::ceil(originY + (bottom - window.ymin) * scale));
    const int last = static_cast<int>(std::floor(originY + (top - window.ymin) * scale));
    PolygonScan scan(contour);
    // Scan at device-row spacing, with one intersection per shared vertex.
    for (int row = first; row <= last; row += rowSpacing)
    {
        const Gfloat y = window.ymin + (row - originY) / scale;
        const std::vector<Gfloat> &crossings = scan.intersections(y);
        for (std::size_t i = 1; i < crossings.size(); i += 2)
        {
            visit({{crossings[i - 1], y}, {crossings[i], y}});
        }
    }
}

namespace
{
void scanHatch(const std::vector<Gpoint> &contour, const Glimit &bounds,
    const Gpoint &normal, Gfloat anchor, Gfloat spacing, const gks::PolylineVisitor &visit)
{
    const auto project = [&](const Gpoint &point) -> Gpoint
    {
        return {normal.y * point.x - normal.x * point.y,
            normal.x * point.x + normal.y * point.y};
    };
    const auto restore = [&](Gfloat x, Gfloat y) -> Gpoint
    {
        return {normal.y * x + normal.x * y, -normal.x * x + normal.y * y};
    };
    std::vector<Gpoint> projected;
    projected.reserve(contour.size());
    std::transform(contour.begin(), contour.end(), std::back_inserter(projected), project);
    const auto [low, high] = std::minmax_element(projected.begin(), projected.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.y < b.y; });
    const Gfloat lowerX = normal.x < 0 ? bounds.xmax : bounds.xmin;
    const Gfloat lowerY = normal.y < 0 ? bounds.ymax : bounds.ymin;
    const Gfloat upperX = normal.x < 0 ? bounds.xmin : bounds.xmax;
    const Gfloat upperY = normal.y < 0 ? bounds.ymin : bounds.ymax;
    const Gfloat bottom = std::max(low->y, project({lowerX, lowerY}).y);
    const Gfloat top = std::min(high->y, project({upperX, upperY}).y);
    if (!(bottom <= top) || !std::isfinite(anchor))
    {
        return;
    }
    // Keep the original phase even when the polygon is mostly off screen.
    const double offset = std::fmod(static_cast<double>(bottom) - anchor, spacing);
    const double first = bottom + (offset > 0 ? spacing - offset : -offset);
    PolygonScan scan(projected);
    for (double row = first; row <= top; row += spacing)
    {
        const Gfloat y = static_cast<Gfloat>(row);
        const std::vector<Gfloat> &crossings = scan.intersections(y);
        for (std::size_t i = 1; i < crossings.size(); i += 2)
        {
            visit({restore(crossings[i - 1], y), restore(crossings[i], y)});
        }
    }
}
} // namespace

void gks::forEachGliHatchSpan(const std::vector<Gpoint> &contour, const Glimit &window,
    const Glimit *clip, Gint styleIndex, const PolylineVisitor &visit)
{
    if (contour.size() < 3)
    {
        return;
    }

    Glimit bounds = window;
    if (clip)
    {
        bounds = {std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
            std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)};
        if (bounds.xmin > bounds.xmax || bounds.ymin > bounds.ymax)
        {
            return;
        }
    }

    const auto [left, right] = std::minmax_element(contour.begin(), contour.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.x < b.x; });
    const auto [bottom, top] = std::minmax_element(contour.begin(), contour.end(),
        [](const Gpoint &a, const Gpoint &b) { return a.y < b.y; });
    const Gint index = styleIndex >= -12 && styleIndex <= -1 ? -styleIndex : 1;
    const Gint family = (index - 1) % 6 + 1;
    const Gfloat spacing = index > 6 ? 0.02f : 0.01f;
    if (family == 1 || family == 5)
    {
        scanHatch(contour, bounds, {1, 0}, left->x, spacing, visit);
    }
    if (family == 2 || family == 5)
    {
        scanHatch(contour, bounds, {0, 1}, bottom->y, spacing, visit);
    }

    constexpr Gfloat diagonal = 0.7071067811865475f;
    const Gfloat span = std::max(right->x - left->x, top->y - bottom->y);
    if (family == 3 || family == 6)
    {
        scanHatch(contour, bounds, {-diagonal, diagonal},
            (bottom->y - span - left->x) * diagonal, spacing, visit);
    }
    if (family == 4 || family == 6)
    {
        scanHatch(contour, bounds, {diagonal, diagonal},
            (bottom->y - span + right->x) * diagonal, spacing, visit);
    }
}
