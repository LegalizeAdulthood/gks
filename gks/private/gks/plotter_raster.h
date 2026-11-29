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

template<typename Line, typename Dot, typename ResolveInk>
void plotIndexedCells(const CellArray &array, const Gtran &transform, Gipoint grid,
    Gint nib, const Line &line, const Dot &dot, const ResolveInk &resolveInk)
{
    std::optional<CellPixelRect> run;
    Gint runColor = 0;
    const auto flush = [&] {
        if (!run || runColor == 0)
        {
            return;
        }
        const Gint first = run->top + std::min(nib / 2, run->height() / 2);
        for (Gint row = first; row < run->bottom; row += nib)
        {
            const Gfloat y = static_cast<Gfloat>(grid.y - 1 - row);
            const Gpoint left{static_cast<Gfloat>(run->left), y};
            if (run->width() == 1)
            {
                dot(left, runColor);
            }
            else
            {
                line({left, {static_cast<Gfloat>(run->right - 1), y}}, runColor);
            }
        }
    };
    forEachRasterCell(array, transform, grid, [&](CellPixelRect cell, Gint index) {
        const Gint color = resolveInk(index);
        if (run && color == runColor && cell.top == run->top && cell.bottom == run->bottom
            && (cell.left == run->right || cell.right == run->left))
        {
            run->left = std::min(cell.left, run->left);
            run->right = std::max(cell.right, run->right);
            return;
        }
        flush();
        run = cell;
        runColor = color;
    });
    flush();
}

template<typename Line, typename Dot>
void plotIndexedCells(const CellArray &array, const Gtran &transform, Gipoint grid,
    Gint nib, const Line &line, const Dot &dot)
{
    plotIndexedCells(array, transform, grid, nib, line, dot, [](Gint color) { return color; });
}
}
