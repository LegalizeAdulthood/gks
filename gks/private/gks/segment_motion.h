#pragma once

#include <gks/gks.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace gks
{
inline std::optional<Glimit> motionStrokeFootprint(const std::vector<Gpoint> &points,
    Gfloat padding)
{
    if (points.empty() || !std::isfinite(padding) || padding < 0)
    {
        return std::nullopt;
    }

    const Gpoint &first = points.front();
    Glimit bounds{first.x, first.x, first.y, first.y};
    for (const Gpoint &point : points)
    {
        if (!std::isfinite(point.x) || !std::isfinite(point.y))
        {
            return std::nullopt;
        }
        bounds.xmin = std::min(bounds.xmin, point.x);
        bounds.xmax = std::max(bounds.xmax, point.x);
        bounds.ymin = std::min(bounds.ymin, point.y);
        bounds.ymax = std::max(bounds.ymax, point.y);
    }

    bounds.xmin -= padding;
    bounds.xmax += padding;
    bounds.ymin -= padding;
    bounds.ymax += padding;
    if (!std::isfinite(bounds.xmin) || !std::isfinite(bounds.xmax)
        || !std::isfinite(bounds.ymin) || !std::isfinite(bounds.ymax))
    {
        return std::nullopt;
    }
    return bounds;
}

inline std::optional<Glimit> motionMarkerFootprint(const Gpoint &center,
    Gfloat deviceRadius, Gfloat padding)
{
    if (!std::isfinite(deviceRadius) || deviceRadius < 0 || padding < 0)
    {
        return std::nullopt;
    }
    return motionStrokeFootprint({center}, deviceRadius + padding);
}

inline bool motionFootprintsAreDisjoint(const Glimit &first, const Glimit &second)
{
    return first.xmax < second.xmin || second.xmax < first.xmin
        || first.ymax < second.ymin || second.ymax < first.ymin;
}
}
