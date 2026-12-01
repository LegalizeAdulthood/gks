#pragma once

#include <gks/gks.h>

#include <cgm/reader.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace gks
{
class CgmCoordinates
{
public:
    bool setExtent(const cgm::VdcRectangle &extent)
    {
        const cgm::IntegerVdcRectangle *corners = std::get_if<cgm::IntegerVdcRectangle>(&extent);
        if (!corners)
        {
            return false;
        }
        const double width = static_cast<double>((*corners)[1].x) - (*corners)[0].x;
        const double height = static_cast<double>((*corners)[1].y) - (*corners)[0].y;
        if (width == 0 || height == 0)
        {
            return false;
        }
        unit = 1 / std::max(std::abs(width), std::abs(height));
        originX = static_cast<double>((*corners)[0].x);
        originY = static_cast<double>((*corners)[0].y);
        xScale = std::copysign(unit, width);
        yScale = std::copysign(unit, height);
        left = (1 - std::abs(width) * unit) * 0.5;
        bottom = (1 - std::abs(height) * unit) * 0.5;
        return true;
    }

    Gpoint map(cgm::Point<std::int64_t> point) const
    {
        return {static_cast<Gfloat>(left + (static_cast<double>(point.x) - originX) * xScale),
            static_cast<Gfloat>(bottom + (static_cast<double>(point.y) - originY) * yScale)};
    }

    Gpoint vector(cgm::Point<std::int64_t> value) const
    {
        return {static_cast<Gfloat>(value.x * xScale), static_cast<Gfloat>(value.y * yScale)};
    }

    std::optional<Glimit> rectangle(const cgm::VdcRectangle &extent) const
    {
        const cgm::IntegerVdcRectangle *corners = std::get_if<cgm::IntegerVdcRectangle>(&extent);
        if (!corners)
        {
            return std::nullopt;
        }
        const Gpoint first = map(corners->front());
        const Gpoint last = map(corners->back());
        return Glimit{std::min(first.x, last.x), std::max(first.x, last.x),
            std::min(first.y, last.y), std::max(first.y, last.y)};
    }

    double scale() const { return unit; }

private:
    double unit = 1.0 / 32767;
    double xScale = unit;
    double yScale = unit;
    double originX = 0;
    double originY = 0;
    double left = 0;
    double bottom = 0;
};
}
