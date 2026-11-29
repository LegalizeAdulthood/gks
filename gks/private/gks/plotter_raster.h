#pragma once

#include <gks/terminal_stroke.h>

namespace gks
{
inline bool strokePlotterPolyline(const std::vector<Gpoint> &points, const Gtran &transform,
    Gint lineType, Gfloat width, const Glimit *clip, Gipoint grid, Gint nib, Gint maxWidth,
    const PolylineVisitor &draw)
{
    return strokeTerminalPolyline(points, transform, lineType, width * nib, clip,
        grid, maxWidth * nib, [&](const CellPixelRect &span) {
            const Gint row = grid.y - 1 - span.top;
            if (row % nib == 0)
            {
                const Gfloat y = static_cast<Gfloat>(row);
                draw({{static_cast<Gfloat>(span.left), y}, {static_cast<Gfloat>(span.right - 1), y}});
            }
        }, static_cast<Gfloat>(nib));
}

inline void forEachPlotterFillSpan(const FillArea &area, const Gtran &transform,
    Gint nib, const PolylineVisitor &draw)
{
    const Gfloat scale = workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        return;
    }
    Glimit clip = transform.w;
    if (area.clip)
    {
        clip = {std::max(clip.xmin, area.clip->xmin), std::min(clip.xmax, area.clip->xmax),
            std::max(clip.ymin, area.clip->ymin), std::min(clip.ymax, area.clip->ymax)};
    }
    forEachFillSpan(area.points, transform, &clip, [&](const std::vector<Gpoint> &span) {
        forEachClippedPolyline(span, clip, [&](const std::vector<Gpoint> &clipped) {
            draw({mapWorkstationPoint(clipped.front(), transform, scale),
                mapWorkstationPoint(clipped.back(), transform, scale)});
        });
    }, nib);
}
}
