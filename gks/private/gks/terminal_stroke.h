#pragma once

#include <gks/raster_cell.h>

namespace gks
{
template<typename DrawSpan>
void strokeTerminalSegment(const Gpoint &start, const Gpoint &end, Gfloat radius,
    const Glimit &bounds, Gipoint dimensions, const DrawSpan &drawSpan)
{
    const Gfloat dx = end.x - start.x;
    const Gfloat dy = end.y - start.y;
    const Gfloat length = std::hypot(dx, dy);
    if (length == 0)
    {
        return;
    }
    const Gfloat nx = -dy * radius / length;
    const Gfloat ny = dx * radius / length;
    const std::vector<Gpoint> contour{{start.x + nx, start.y + ny}, {end.x + nx, end.y + ny},
        {end.x - nx, end.y - ny}, {start.x - nx, start.y - ny}};
    const Gtran identity{bounds, bounds};
    gks::forEachFillSpan(contour, identity, &bounds, [&](const std::vector<Gpoint> &span) {
        const Gint left = static_cast<Gint>(std::ceil(std::max(span.front().x, bounds.xmin)));
        const Gint right = static_cast<Gint>(std::floor(std::min(span.back().x, bounds.xmax)));
        const Gint y = std::lround(span.front().y);
        if (left <= right)
        {
            drawSpan(gks::CellPixelRect{left, dimensions.y - 1 - y,
                right + 1, dimensions.y - y});
        }
    });
}

template<typename DrawSpan>
bool strokeTerminalPolyline(const std::vector<Gpoint> &points, const Gtran &transform,
    Gint lineType, Gfloat width, const Glimit *clip, Gipoint dimensions, Gint maxWidth,
    const DrawSpan &drawSpan, Gfloat dashScale = 1)
{
    const Gfloat scale = gks::workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale) || !std::isfinite(width))
    {
        return false;
    }
    Glimit window = transform.w;
    if (clip)
    {
        window = {std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
            std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)};
    }
    const Gpoint lower = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
    const Gpoint upper = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
    const Glimit bounds{std::max(0.0f, lower.x), std::min(dimensions.x - 1.0f, upper.x),
        std::max(0.0f, lower.y), std::min(dimensions.y - 1.0f, upper.y)};
    if (bounds.xmin >= bounds.xmax || bounds.ymin >= bounds.ymax)
    {
        return true;
    }

    const Gfloat radius = std::round(std::min(width,
        static_cast<Gfloat>(maxWidth))) / 2;
    gks::forEachDevicePolyline(points, transform, [&](const std::vector<Gpoint> &devicePoints) {
        gks::forEachDashedPolyline(devicePoints, lineType, [&](const std::vector<Gpoint> &run) {
            for (std::size_t i = 1; i < run.size(); ++i)
            {
                strokeTerminalSegment(run[i - 1], run[i], radius, bounds, dimensions, drawSpan);
            }
        }, dashScale);
    });
    return true;
}
}
