#include <gks/postscript_bounds.h>

#include <gks/polyline.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <set>

namespace
{
using Ink = std::optional<Glimit>;

void include(Ink &ink, Gpoint point)
{
    if (!ink)
    {
        ink = Glimit{point.x, point.x, point.y, point.y};
        return;
    }
    ink->xmin = std::min(ink->xmin, point.x);
    ink->xmax = std::max(ink->xmax, point.x);
    ink->ymin = std::min(ink->ymin, point.y);
    ink->ymax = std::max(ink->ymax, point.y);
}

void merge(Ink &ink, const Ink &part)
{
    if (part)
    {
        include(ink, {part->xmin, part->ymin});
        include(ink, {part->xmax, part->ymax});
    }
}

Ink visible(Ink ink)
{
    return ink && ink->xmin < ink->xmax && ink->ymin < ink->ymax ? ink : std::nullopt;
}

Gpoint offset(Gpoint center, Gpoint unit, Gfloat distance)
{
    return {center.x + unit.x * distance, center.y + unit.y * distance};
}

std::optional<Gpoint> direction(Gpoint first, Gpoint last)
{
    const double dx = static_cast<double>(last.x) - first.x;
    const double dy = static_cast<double>(last.y) - first.y;
    const double length = std::hypot(dx, dy);
    if (length == 0)
    {
        return std::nullopt;
    }
    return Gpoint{static_cast<Gfloat>(dx / length), static_cast<Gfloat>(dy / length)};
}

double cross(Gpoint first, Gpoint second)
{
    return static_cast<double>(first.x) * second.y - static_cast<double>(first.y) * second.x;
}

Gpoint rightNormal(Gpoint direction)
{
    return {direction.y, -direction.x};
}

bool contains(const Glimit &clip, Gpoint point)
{
    return point.x >= clip.xmin && point.x <= clip.xmax
        && point.y >= clip.ymin && point.y <= clip.ymax;
}

std::array<Gpoint, 4> corners(const Glimit &clip)
{
    return {{{clip.xmin, clip.ymin}, {clip.xmax, clip.ymin},
        {clip.xmax, clip.ymax}, {clip.xmin, clip.ymax}}};
}

template<typename Include>
void onCircle(Gpoint center, double radius, const Glimit &clip, const Include &candidate)
{
    for (Gpoint axis : {Gpoint{1, 0}, {-1, 0}, {0, 1}, {0, -1}})
    {
        candidate(offset(center, axis, static_cast<Gfloat>(radius)));
    }
    for (Gfloat x : {clip.xmin, clip.xmax})
    {
        const double dx = static_cast<double>(x) - center.x;
        if (std::abs(dx) <= radius)
        {
            const double dy = std::sqrt(std::max(0.0, radius * radius - dx * dx));
            candidate({x, static_cast<Gfloat>(center.y - dy)});
            candidate({x, static_cast<Gfloat>(center.y + dy)});
        }
    }
    for (Gfloat y : {clip.ymin, clip.ymax})
    {
        const double dy = static_cast<double>(y) - center.y;
        if (std::abs(dy) <= radius)
        {
            const double dx = std::sqrt(std::max(0.0, radius * radius - dy * dy));
            candidate({static_cast<Gfloat>(center.x - dx), y});
            candidate({static_cast<Gfloat>(center.x + dx), y});
        }
    }
}

Ink circleInk(Gpoint center, Gfloat inner, Gfloat outer, const Glimit &clip)
{
    Ink ink;
    const auto boundary = [&](Gpoint point)
    {
        if (contains(clip, point))
        {
            include(ink, point);
        }
    };
    onCircle(center, outer, clip, boundary);
    if (inner > 0)
    {
        onCircle(center, inner, clip, boundary);
    }
    for (Gpoint point : corners(clip))
    {
        const double distance = std::hypot(static_cast<double>(point.x) - center.x,
            static_cast<double>(point.y) - center.y);
        if (distance >= inner && distance <= outer)
        {
            include(ink, point);
        }
    }
    return visible(ink);
}

Ink sectorInk(Gpoint center, Gpoint begin, Gpoint end, Gfloat radius, const Glimit &clip)
{
    const auto inSector = [&](Gpoint point)
    {
        const Gpoint relative{point.x - center.x, point.y - center.y};
        return cross(begin, relative) >= 0 && cross(relative, end) >= 0;
    };
    Ink ink;
    onCircle(center, radius, clip, [&](Gpoint point)
    {
        if (contains(clip, point) && inSector(point))
        {
            include(ink, point);
        }
    });
    for (Gpoint point : corners(clip))
    {
        if (inSector(point) && std::hypot(static_cast<double>(point.x) - center.x,
                static_cast<double>(point.y) - center.y) <= radius)
        {
            include(ink, point);
        }
    }
    for (Gpoint edge : {begin, end})
    {
        gks::forEachClippedPolyline({center, offset(center, edge, radius)}, clip,
            [&](const std::vector<Gpoint> &segment)
            {
                for (Gpoint point : segment)
                {
                    include(ink, point);
                }
            });
    }
    return visible(ink);
}

Ink joinInk(Gpoint center, Gpoint incoming, Gpoint outgoing, Gfloat radius,
    const Glimit &clip, const gks::FileStrokeStyle &style)
{
    const double turn = cross(incoming, outgoing);
    if (turn == 0)
    {
        const Gfloat dot = incoming.x * outgoing.x + incoming.y * outgoing.y;
        return dot < 0 && style.join == GFILE_JOIN_ROUND
            ? circleInk(center, 0, radius, clip) : std::nullopt;
    }

    Gpoint begin = rightNormal(incoming);
    Gpoint end = rightNormal(outgoing);
    if (turn < 0)
    {
        std::swap(begin, end);
        begin = {-begin.x, -begin.y};
        end = {-end.x, -end.y};
    }
    if (style.join == GFILE_JOIN_ROUND)
    {
        return sectorInk(center, begin, end, radius, clip);
    }

    const Gpoint edge1 = offset(center, begin, radius);
    const Gpoint edge2 = offset(center, end, radius);
    if (style.join == GFILE_JOIN_MITER)
    {
        const Gpoint bisector{begin.x + end.x, begin.y + end.y};
        const Gfloat span = std::hypot(bisector.x, bisector.y);
        if (span > 0 && 2 / span <= style.miterLimit)
        {
            const Gpoint direction{bisector.x / span, bisector.y / span};
            const Gpoint miter = offset(center, direction, radius * (2 / span));
            return gks::epsPolygonBounds({center, edge1, miter, edge2}, clip);
        }
    }
    return gks::epsPolygonBounds({center, edge1, edge2}, clip);
}

Ink capInk(Gpoint center, Gpoint outward, Gfloat radius, const Glimit &clip, Gfilelinecap cap)
{
    const Gpoint side = rightNormal(outward);
    if (cap == GFILE_CAP_ROUND)
    {
        return sectorInk(center, side, {-side.x, -side.y}, radius, clip);
    }
    const Gpoint edge = offset(center, outward, radius);
    return gks::epsPolygonBounds({
        offset(center, side, radius), offset(edge, side, radius),
        offset(edge, side, -radius), offset(center, side, -radius)
    }, clip);
}

Ink solidStroke(const std::vector<Gpoint> &path, Gfloat radius, const Glimit &clip,
    bool closed = false, const gks::FileStrokeStyle &style = {})
{
    const Gfilelinecap cap = style.cap;
    Ink ink;
    std::optional<Gpoint> previous;
    if (closed)
    {
        for (std::size_t offset = path.size(); offset > 1 && !previous; --offset)
        {
            previous = direction(path[offset - 1], path.front());
        }
    }
    const std::size_t end = path.size() + (closed ? 1 : 0);
    for (std::size_t index = 1; index < end; ++index)
    {
        const Gpoint first = path[index - 1];
        const Gpoint last = index < path.size() ? path[index] : path.front();
        const std::optional<Gpoint> unit = direction(first, last);
        if (!unit)
        {
            continue;
        }
        const Gpoint normal = rightNormal(*unit);
        merge(ink, gks::epsPolygonBounds({
            offset(first, normal, radius), offset(last, normal, radius),
            offset(last, normal, -radius), offset(first, normal, -radius)
        }, clip));
        if (previous)
        {
            merge(ink, joinInk(first, *previous, *unit, radius, clip, style));
        }
        else if (!closed && cap != GFILE_CAP_FLAT)
        {
            merge(ink, capInk(first, {-unit->x, -unit->y}, radius, clip, cap));
        }
        previous = unit;
    }
    if (!closed && cap != GFILE_CAP_FLAT && path.size() > 1)
    {
        if (previous)
        {
            merge(ink, capInk(path.back(), *previous, radius, clip, cap));
        }
        else if (cap == GFILE_CAP_ROUND)
        {
            merge(ink, circleInk(path.front(), 0, radius, clip));
        }
    }
    return ink;
}
} // namespace

std::optional<Glimit> gks::epsPolygonBounds(const std::vector<Gpoint> &path, const Glimit &clip)
{
    const std::vector<Gpoint> clipped = clipFillContour(path, clip);
    if (clipped.size() < 3)
    {
        return std::nullopt;
    }
    const Gpoint origin = clipped.front();
    const auto distinct = std::find_if(std::next(clipped.begin()), clipped.end(),
        [origin](Gpoint point) { return point.x != origin.x || point.y != origin.y; });
    if (distinct == clipped.end())
    {
        return std::nullopt;
    }
    const double dx = static_cast<double>(distinct->x) - origin.x;
    const double dy = static_cast<double>(distinct->y) - origin.y;
    const bool spansArea = std::any_of(std::next(distinct), clipped.end(), [&](Gpoint point)
    {
        return dx * (static_cast<double>(point.y) - origin.y)
            != dy * (static_cast<double>(point.x) - origin.x);
    });
    if (!spansArea)
    {
        return std::nullopt;
    }

    // Exact retraces cancel under the even-odd fill rule.
    std::set<std::array<Gfloat, 4>> boundaries;
    Gpoint first = clipped.back();
    for (Gpoint last : clipped)
    {
        if (first.x != last.x || first.y != last.y)
        {
            const std::array<Gfloat, 2> from{first.x, first.y};
            const std::array<Gfloat, 2> to{last.x, last.y};
            const auto ends = std::minmax(from, to);
            const std::array<Gfloat, 4> edge{
                ends.first[0], ends.first[1], ends.second[0], ends.second[1]};
            if (boundaries.erase(edge) == 0)
            {
                boundaries.insert(edge);
            }
        }
        first = last;
    }
    Ink ink;
    for (const std::array<Gfloat, 4> &edge : boundaries)
    {
        include(ink, {edge[0], edge[1]});
        include(ink, {edge[2], edge[3]});
    }
    return visible(ink);
}

std::optional<Glimit> gks::epsStrokeBounds(const std::vector<Gpoint> &path, Gint lineType,
    Gfloat width, const Glimit &clip, const FileStrokeStyle &style)
{
    Ink ink;
    forEachDashedPolyline(path, lineType, [&](const std::vector<Gpoint> &run)
    {
        merge(ink, solidStroke(run, width / 2, clip, false, style));
    }, width);
    return ink;
}

std::optional<Glimit> gks::epsOutlineBounds(const std::vector<Gpoint> &path, const Glimit &clip)
{
    return solidStroke(path, 0.5f, clip, true);
}

std::optional<Glimit> gks::epsMarkerBounds(Gpoint center, Gint type, Gfloat radius,
    double radians, const Glimit &clip)
{
    if (type == GMK_DOT)
    {
        return circleInk(center, 0, radius, clip);
    }
    if (type == GMK_CIRCLE)
    {
        return circleInk(center, std::max(0.0f, radius - 0.5f), radius + 0.5f, clip);
    }

    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);
    Ink ink;
    const auto axis = [&](Gpoint vector)
    {
        const Gpoint rotated{
            static_cast<Gfloat>(vector.x * cosine - vector.y * sine),
            static_cast<Gfloat>(vector.x * sine + vector.y * cosine)};
        merge(ink, solidStroke({offset(center, rotated, -radius),
            offset(center, rotated, radius)}, 0.5f, clip));
    };
    if (type == GMK_PLUS || type == GMK_STAR)
    {
        axis({1, 0});
        axis({0, 1});
    }
    if (type == GMK_DIAGONAL_CROSS || type == GMK_STAR)
    {
        axis({1, 1});
        axis({1, -1});
    }
    return ink;
}
