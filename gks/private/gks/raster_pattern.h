#pragma once

#include <gks/polyline.h>
#include <gks/workstation.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gks
{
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
