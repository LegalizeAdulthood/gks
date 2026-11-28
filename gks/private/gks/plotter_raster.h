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
}
