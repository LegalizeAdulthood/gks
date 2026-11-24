#pragma once

#include <gks/marker.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace gks
{
struct CellPixelRect
{
    int left;
    int top;
    int right;
    int bottom;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

// Use half-open pixel bounds so a sample on a shared edge belongs to one cell.
inline std::optional<CellPixelRect> mapCellToPixels(const Grect &cell,
    const Gtran &transform, Gfloat scale, int bottomRow, const MarkerPixelClip &bounds)
{
    const Gpoint first = mapWorkstationPoint(cell.ul, transform, scale);
    const Gpoint last = mapWorkstationPoint(cell.lr, transform, scale);
    if (!std::isfinite(first.x) || !std::isfinite(first.y)
        || !std::isfinite(last.x) || !std::isfinite(last.y))
    {
        return std::nullopt;
    }

    const auto [minX, maxX] = std::minmax(first.x, last.x);
    const auto [minY, maxY] = std::minmax(first.y, last.y);
    const double left = std::max(bounds.left, std::ceil(static_cast<double>(minX)));
    const double right = std::min(bounds.right + 1, std::ceil(static_cast<double>(maxX)));
    const double top = std::max(bounds.top, std::ceil(static_cast<double>(bottomRow) - maxY));
    const double bottom = std::min(bounds.bottom + 1,
        std::ceil(static_cast<double>(bottomRow) - minY));
    if (!(left < right && top < bottom))
    {
        return std::nullopt;
    }

    return CellPixelRect{static_cast<int>(left), static_cast<int>(top),
        static_cast<int>(right), static_cast<int>(bottom)};
}
}
