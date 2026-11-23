#include <gks/polyline.h>

#include <algorithm>
#include <cmath>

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
    const Glimit *clip, const gks::PolylineVisitor &visit)
{
    if (contour.size() < 3)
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
    std::vector<Gfloat> crossings;
    crossings.reserve(contour.size());
    // Scan at device-row spacing, with one intersection per shared vertex.
    for (int row = first; row <= last; ++row)
    {
        const Gfloat y = window.ymin + (row - originY) / scale;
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
        for (std::size_t i = 1; i < crossings.size(); i += 2)
        {
            visit({{crossings[i - 1], y}, {crossings[i], y}});
        }
    }
}
