#pragma once

#include <gks/polyline.h>
#include <gks/request_input.h>
#include <gks/marker.h>
#include <gks/workstation.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gks
{
class AffinePattern
{
public:
    AffinePattern(Gpoint origin, Gpoint width, Gpoint height)
        : origin(origin), width(width), height(height),
          area(static_cast<double>(width.x) * height.y - static_cast<double>(width.y) * height.x)
    {
    }

    bool valid() const { return std::isfinite(area) && area != 0; }

    Gint colorAt(const IndexedPattern &tile, Gpoint point) const
    {
        const double x = static_cast<double>(point.x) - origin.x;
        const double y = static_cast<double>(point.y) - origin.y;
        const double u = (x * height.y - y * height.x) / area;
        // Tile rows increase down the device from the pattern reference point.
        const double v = (x * width.y - y * width.x) / area;
        const std::size_t column = cell(u, tile.dimensions.x_dim);
        const std::size_t row = cell(v, tile.dimensions.y_dim);
        return tile.colors[row * tile.dimensions.x_dim + column];
    }

private:
    static Guint cell(double position, Guint count)
    {
        const double fraction = position - std::floor(position);
        return std::min(count - 1, static_cast<Guint>(fraction * count));
    }

    Gpoint origin;
    Gpoint width;
    Gpoint height;
    double area;
};

inline bool needsAffinePattern(const FillArea &area)
{
    return area.interior == GPATTERN
        && (area.patternWidth.y != 0 || area.patternHeight.x != 0
            || area.patternWidth.x < 0 || area.patternHeight.y < 0);
}

template<typename Paint>
bool drawAffinePattern(const FillArea &area, const IndexedPattern &tile, const Gtran &transform,
    Gfloat scale, int bottomRow, const MarkerPixelClip &bounds, const Paint &paint)
{
    const AffinePattern sampling(mapWorkstationPoint(area.patternReference, transform, scale),
        {area.patternWidth.x * scale, area.patternWidth.y * scale},
        {area.patternHeight.x * scale, area.patternHeight.y * scale});
    if (!sampling.valid())
    {
        return false;
    }

    forEachFillSpan(area.points, transform, area.clip ? &*area.clip : nullptr,
        [&](const std::vector<Gpoint> &span) {
            const Gpoint first = mapWorkstationPoint(span.front(), transform, scale);
            const Gpoint last = mapWorkstationPoint(span.back(), transform, scale);
            const double left = std::max(bounds.left, std::ceil(static_cast<double>(first.x)));
            const double right = std::min(bounds.right + 1, std::ceil(static_cast<double>(last.x)));
            const double row = bottomRow - std::round(first.y);
            if (!(left < right && row >= bounds.top && row <= bounds.bottom))
            {
                return;
            }
            const int end = static_cast<int>(right);
            const int y = static_cast<int>(row);
            int start = static_cast<int>(left);
            while (start < end)
            {
                const auto colorAt = [&](int x) {
                    return sampling.colorAt(tile, {static_cast<Gfloat>(x), first.y});
                };
                const Gint color = colorAt(start);
                int next = start + 1;
                while (next < end && colorAt(next) == color)
                {
                    ++next;
                }
                paint(start, y, next - start, color);
                start = next;
            }
        });
    return true;
}

template<typename Get>
IndexedPattern indexedRasterTile(Gint style, const Get &get)
{
    Gptbundl description{};
    get(style, 0, description);
    IndexedPattern tile{description.dimensions, {}};
    tile.colors.resize(static_cast<std::size_t>(tile.dimensions.x_dim) * tile.dimensions.y_dim);
    description.colors = tile.colors.data();
    get(style, static_cast<Gint>(tile.colors.size()), description);
    return tile;
}

template<typename Paint>
void drawEchoRectangle(const EchoRectangle &echo, const IndexedPattern *tile,
    const Glimit &clip, int bottomRow, const Paint &paint)
{
    const Grect &rect = echo.rectangle;
    const int left = static_cast<int>(std::ceil(std::clamp(rect.ul.x, clip.xmin, clip.xmax)));
    const int right = static_cast<int>(std::ceil(std::clamp(rect.lr.x, clip.xmin, clip.xmax)));
    const int top = bottomRow - static_cast<int>(std::floor(std::clamp(rect.ul.y, clip.ymin, clip.ymax)));
    const int bottom = bottomRow - static_cast<int>(std::floor(std::clamp(rect.lr.y, clip.ymin, clip.ymax)));
    if (left >= right || top >= bottom)
    {
        return;
    }
    if (!tile)
    {
        for (int y = top; y < bottom; ++y)
        {
            paint(left, y, right - left, echo.fill.color);
        }
        return;
    }
    const int columns = static_cast<int>(tile->dimensions.x_dim);
    const int rows = static_cast<int>(tile->dimensions.y_dim);
    const int startX = static_cast<int>(std::fmod(std::floor(rect.ul.x), columns));
    const int startY = static_cast<int>(std::fmod(bottomRow - std::floor(rect.ul.y), rows));
    const auto phase = [](int value, int period) {
        const int index = value % period;
        return static_cast<std::size_t>(index < 0 ? index + period : index);
    };
    for (int y = top; y < bottom; ++y)
    {
        const std::size_t row = phase(y - startY, rows);
        for (int x = left; x < right; ++x)
        {
            const std::size_t column = phase(x - startX, columns);
            const Gint value = tile->colors[row * tile->dimensions.x_dim + column];
            paint(x, y, 1, echo.pattern ? value : (value ? echo.fill.color : 0));
        }
    }
}

struct RasterPattern
{
    int width;
    int height;
    int xOrigin;
    int yOrigin;
};

inline RasterPattern realizeRasterPattern(const FillArea &area, const Gtran &transform,
    Gfloat scale, int bottomRow, int nativeWidth, int nativeHeight)
{
    static constexpr int maxTileDimension = 1024;
    const auto tileDimension = [](Gfloat vector, Gfloat factor, int nativeSize) -> int
    {
        const double pixels = static_cast<double>(vector) * factor;
        if (!(pixels > 0) || pixels > maxTileDimension)
        {
            return nativeSize;
        }
        return std::max(1, static_cast<int>(std::lround(pixels)));
    };
    const auto phase = [](double origin, int period) -> int
    {
        return std::isfinite(origin)
            ? static_cast<int>(std::fmod(std::round(origin), period)) : 0;
    };

    const int width = tileDimension(area.patternWidth.x, scale, nativeWidth);
    const int height = tileDimension(area.patternHeight.y, scale, nativeHeight);
    const Gpoint origin = mapWorkstationPoint(area.patternReference, transform, scale);
    return {width, height, phase(origin.x, width),
        phase(static_cast<double>(bottomRow) - origin.y, height)};
}

inline RasterPattern realizeRasterPattern(const FillArea &area, const Gtran &transform,
    Gfloat scale, int bottomRow, int nativeSize)
{
    return realizeRasterPattern(area, transform, scale, bottomRow, nativeSize, nativeSize);
}

inline RasterPattern realizeIndexedPattern(const FillArea &area, const Gtran &transform,
    Gfloat scale, int bottomRow)
{
    const Gidim &size = area.indexedPattern->dimensions;
    return realizeRasterPattern(area, transform, scale, bottomRow,
        static_cast<int>(std::min(size.x_dim, 1024u)),
        static_cast<int>(std::min(size.y_dim, 1024u)));
}

inline Gint indexedPatternColor(const IndexedPattern &pattern, const RasterPattern &geometry,
    int x, int y)
{
    const std::size_t column = static_cast<std::uint64_t>(x) * pattern.dimensions.x_dim / geometry.width;
    const std::size_t row = static_cast<std::uint64_t>(y) * pattern.dimensions.y_dim / geometry.height;
    return pattern.colors[row * pattern.dimensions.x_dim + column];
}
}
