#pragma once

#include <gks/polyline.h>
#include <gks/workstation.h>

#include <algorithm>
#include <cmath>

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
    Gfloat scale, int bottomRow, int nativeSize)
{
    static constexpr int maxTileDimension = 1024;
    const auto tileDimension = [nativeSize](Gfloat vector, Gfloat factor) -> int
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

    const int width = tileDimension(area.patternWidth.x, scale);
    const int height = tileDimension(area.patternHeight.y, scale);
    const Gpoint origin = mapWorkstationPoint(area.patternReference, transform, scale);
    return {width, height, phase(origin.x, width),
        phase(static_cast<double>(bottomRow) - origin.y, height)};
}
}
