#pragma once

#include <gks/display_escapes.h>
#include <gks/marker.h>
#include <gks/workstation.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace gks
{
inline bool isAxisAlignedRectangle(const std::vector<Gpoint> &points)
{
    if (points.size() != 4 && (points.size() != 5 || points.front().x != points.back().x
        || points.front().y != points.back().y))
    {
        return false;
    }

    const Gpoint &a = points[0];
    const Gpoint &b = points[1];
    const Gpoint &c = points[2];
    const Gpoint &d = points[3];
    return a.x != c.x && a.y != c.y
        && ((a.x == b.x && b.y == c.y && c.x == d.x && d.y == a.y)
            || (a.y == b.y && b.x == c.x && c.y == d.y && d.x == a.x));
}

struct CellPixelRect
{
    int left;
    int top;
    int right;
    int bottom;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

inline bool validRasterCopy(const Gpixelcopy &copy, Gipoint raster)
{
    const Gint width = copy.dimensions.x;
    const Gint height = copy.dimensions.y;
    const auto fits = [&](Gipoint upperLeft) {
        return upperLeft.x >= 0 && upperLeft.x < raster.x && upperLeft.y < raster.y
            && width <= raster.x - upperLeft.x && upperLeft.y >= height - 1;
    };
    return width > 0 && height > 0 && fits(copy.source) && fits(copy.destination)
        && (std::abs(copy.source.x - copy.destination.x) >= width
            || std::abs(copy.source.y - copy.destination.y) >= height);
}

// Keeps terminal output queued separately from the last successful write.
class TerminalRasterShadow
{
public:
    TerminalRasterShadow(Gint width, Gint height)
        : width(width), height(height),
          queued(static_cast<std::size_t>(width) * height, unknown), transmitted(queued)
    {
    }

    // Bounds are half-open and use upward device coordinates.
    void fill(Gint left, Gint bottom, Gint right, Gint top, Gint color,
        Gint colorGroupWidth = 1)
    {
        left = std::max(0, left);
        right = std::min(width, right);
        bottom = std::max(0, bottom);
        top = std::min(height, top);
        if (left >= right || bottom >= top)
        {
            return;
        }
        for (Gint y = bottom; y < top; ++y)
        {
            Gint *row = queued.data() + offset(0, y);
            if (colorGroupWidth > 1)
            {
                // Writing a pixel can change the shared foreground of its group.
                const Gint groupLeft = left - left % colorGroupWidth;
                const Gint groupRight = std::min(width,
                    ((right - 1) / colorGroupWidth + 1) * colorGroupWidth);
                const auto affected = [color](Gint index) { return index != color; };
                std::replace_if(row + groupLeft, row + left, affected, unknown);
                std::replace_if(row + right, row + groupRight, affected, unknown);
            }
            std::fill(row + left, row + right, color);
        }
        allUnknown = false;
        changed = true;
    }

    template<typename WritePixel>
    void transform(Gint left, Gint bottom, Gint right, Gint top, const WritePixel &writePixel)
    {
        left = std::max(0, left);
        bottom = std::max(0, bottom);
        right = std::min(width, right);
        top = std::min(height, top);
        if (left >= right || bottom >= top)
        {
            return;
        }
        for (Gint y = bottom; y < top; ++y)
        {
            Gint *first = queued.data() + offset(left, y);
            std::transform(first, first + right - left, first, writePixel);
        }
        changed = true;
        allUnknown = false;
    }

    // The caller validates bounds and non-overlap.
    void copyRectangle(const Gpixelcopy &copy)
    {
        if (allUnknown)
        {
            return;
        }
        for (Gint row = 0; row < copy.dimensions.y; ++row)
        {
            std::copy_n(queued.data() + offset(copy.source.x, copy.source.y - row),
                copy.dimensions.x,
                queued.data() + offset(copy.destination.x, copy.destination.y - row));
        }
        changed = true;
    }

    void scroll(Gipoint delta)
    {
        if (allUnknown || (delta.x == 0 && delta.y == 0))
        {
            return;
        }
        const Gint sourceX = std::max(0, -delta.x);
        const Gint targetX = std::max(0, delta.x);
        const Gint sourceY = std::max(0, -delta.y);
        const Gint targetY = std::max(0, delta.y);
        const Gint columns = width - sourceX - targetX;
        const Gint rows = height - sourceY - targetY;
        if (columns <= 0 || rows <= 0)
        {
            invalidate();
            return;
        }

        std::vector<Gint> shifted(queued.size(), unknown);
        for (Gint row = 0; row < rows; ++row)
        {
            std::copy_n(queued.data() + offset(sourceX, sourceY + row), columns,
                shifted.data() + offset(targetX, targetY + row));
        }
        queued.swap(shifted);
        changed = true;
    }

    void clear(Gint color = 0)
    {
        std::fill(queued.begin(), queued.end(), color);
        allUnknown = false;
        changed = true;
    }

    // Bounds are half-open and use upward device coordinates.
    void forget(Gint left, Gint bottom, Gint right, Gint top)
    {
        if (!allUnknown)
        {
            fill(left, bottom, right, top, unknown);
        }
    }

    // Native shapes with unverified raster coverage cannot establish pixel indices.
    void invalidate()
    {
        if (!allUnknown)
        {
            std::fill(queued.begin(), queued.end(), unknown);
            allUnknown = true;
            changed = true;
        }
    }

    void outputCompleted(bool written)
    {
        if (!written)
        {
            invalidate();
        }
        if (changed)
        {
            transmitted = queued;
            changed = false;
        }
    }

    bool read(Gipoint upperLeft, Gipoint dimensions, Gint *colors,
        std::size_t stride) const
    {
        return readFrom(transmitted, upperLeft, dimensions, colors, stride);
    }

    bool readQueued(Gipoint upperLeft, Gipoint dimensions, Gint *colors, std::size_t stride) const
    {
        return readFrom(queued, upperLeft, dimensions, colors, stride);
    }

private:
    bool readFrom(const std::vector<Gint> &pixels, Gipoint upperLeft, Gipoint dimensions,
        Gint *colors, std::size_t stride) const
    {
        if (upperLeft.x < 0 || dimensions.x <= 0 || dimensions.y <= 0
            || dimensions.x > width - upperLeft.x || upperLeft.y >= height
            || upperLeft.y < dimensions.y - 1)
        {
            return false;
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            const Gint *first = pixels.data() + offset(upperLeft.x, upperLeft.y - row);
            if (std::find(first, first + dimensions.x, unknown) != first + dimensions.x)
            {
                return false;
            }
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            std::copy_n(pixels.data() + offset(upperLeft.x, upperLeft.y - row),
                dimensions.x, colors + row * stride);
        }
        return true;
    }

    std::size_t offset(Gint x, Gint y) const
    {
        return static_cast<std::size_t>(y) * width + x;
    }

    static constexpr Gint unknown = -1;
    Gint width;
    Gint height;
    std::vector<Gint> queued;
    std::vector<Gint> transmitted;
    bool allUnknown = true;
    bool changed = false;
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

template<typename Visit>
void forEachRasterCell(const CellArray &array, const Gtran &transform, Gipoint raster,
    const Visit &visit)
{
    const Gfloat scale = workstationScale(transform);
    if (!(scale > 0) || !std::isfinite(scale))
    {
        return;
    }
    const Glimit *clip = array.clip ? &*array.clip : nullptr;
    const MarkerPixelClip bounds = markerPixelClip(transform, clip, scale, raster.x, raster.y);
    if (bounds.left > bounds.right || bounds.top > bounds.bottom)
    {
        return;
    }
    for (Guint row = 0; row < array.dimensions.y_dim; ++row)
    {
        for (Guint column = 0; column < array.dimensions.x_dim; ++column)
        {
            const std::optional<CellPixelRect> cell = mapCellToPixels(
                array.cellRectangle(column, row), transform, scale, raster.y - 1, bounds);
            if (cell)
            {
                visit(*cell, array.colorAt(column, row));
            }
        }
    }
}
}
