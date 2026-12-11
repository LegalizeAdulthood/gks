#pragma once

#include <gks/workstation.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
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

struct MotionPath
{
    Gpoint first;
    Gpoint last;
    Glimit footprint;
    Gint pen = 0;
    double nonDrawingTravel = 0;
};

inline double motionDistance(const Gpoint &first, const Gpoint &last)
{
    return std::hypot(static_cast<double>(last.x) - first.x,
        static_cast<double>(last.y) - first.y);
}

enum class MotionMarker { Unknown, Strokes, Dot, Glyph };

class SegmentMotionDevice
{
public:
    virtual ~SegmentMotionDevice() = default;
    virtual bool motionAvailable() const { return true; }
    virtual std::optional<Gint> motionPen(Gint color) const = 0;
    virtual std::optional<Gpoint> motionAddress(const Gpoint &point) const = 0;
    virtual Gfloat motionPadding() const = 0;
    virtual MotionMarker motionMarker(Gint type) const = 0;
    virtual std::array<Gpoint, 2> motionDot(const Gpoint &point) const { return {point, point}; }
    virtual double repositionDistance(const Gpoint &from, const Gpoint &to) const
    {
        return motionDistance(from, to);
    }
};

bool queueTerminalSegmentMotion(Workstation &workstation, SegmentMotionDraw draw);
void flushTerminalSegmentMotion(Workstation &workstation);



struct MotionCost
{
    double distance;
    unsigned penChanges;

    bool improves(const MotionCost &other) const
    {
        return distance <= other.distance && penChanges <= other.penChanges
            && (distance < other.distance || penChanges < other.penChanges);
    }
};

inline MotionCost motionCost(const MotionPath &previous, const MotionPath &first,
    const MotionPath &second, const MotionPath &next, const SegmentMotionDevice *device)
{
    const auto reposition = [device](const Gpoint &from, const Gpoint &to)
    {
        return device ? device->repositionDistance(from, to) : motionDistance(from, to);
    };
    return {
        reposition(previous.last, first.first) + reposition(first.last, second.first)
            + reposition(second.last, next.first) + (first.nonDrawingTravel + second.nonDrawingTravel),
        static_cast<unsigned>(previous.pen != first.pen) + (first.pen != second.pen)
            + (second.pen != next.pen)
    };
}

inline std::vector<std::size_t> shorterMotionOrder(const std::vector<MotionPath> &paths,
    const SegmentMotionDevice *device = nullptr)
{
    std::vector<std::size_t> order(paths.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    // Keep both anchors, including their original incoming and outgoing
    // moves, and limit the search even for very large segments.
    constexpr std::size_t passLimit = 4;
    bool changed = true;
    for (std::size_t pass = 0; pass < passLimit && changed; ++pass)
    {
        changed = false;
        for (std::size_t index = 1; index + 2 < order.size(); ++index)
        {
            const MotionPath &previous = paths[order[index - 1]];
            const MotionPath &first = paths[order[index]];
            const MotionPath &second = paths[order[index + 1]];
            const MotionPath &next = paths[order[index + 2]];
            if (!motionFootprintsAreDisjoint(first.footprint, second.footprint))
            {
                continue;
            }

            const MotionCost current = motionCost(previous, first, second, next, device);
            if (motionCost(previous, second, first, next, device).improves(current))
            {
                std::swap(order[index], order[index + 1]);
                changed = true;
            }
        }
    }
    return order;
}
}
