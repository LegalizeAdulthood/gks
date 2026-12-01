#pragma once

#include <gks/gks.h>

#include <cgm/reader.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>

namespace gks
{
template<typename Operand>
double cgmNumber(const Operand &operand)
{
    return std::visit([](const auto &value) -> double
    {
        using Value = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Value, cgm::FixedPointReal>)
        {
            return value.whole + std::ldexp(static_cast<double>(value.fraction), -32);
        }
        else
        {
            return static_cast<double>(value);
        }
    }, operand);
}

class CgmCoordinates
{
public:
    bool setExtent(const cgm::VdcRectangle &extent)
    {
        return std::visit([this](const auto &corners)
        {
            return setExtent(toDouble(corners.front()), toDouble(corners.back()));
        }, extent);
    }

    template<typename Coordinate>
    std::optional<Gpoint> mapPoint(const cgm::Point<Coordinate> &value) const
    {
        const cgm::Point<double> point = toDouble(value);
        return checkedPoint(left + (point.x - originX) * xScale, bottom + (point.y - originY) * yScale);
    }

    std::optional<Gpoint> position(const cgm::VdcPoint &value) const
    {
        return std::visit([this](const auto &point) { return mapPoint(point); }, value);
    }

    std::optional<Gpoint> direction(const cgm::VdcPoint &value) const
    {
        return std::visit([this](const auto &point)
        {
            const cgm::Point<double> vector = toDouble(point);
            return checkedPoint(vector.x * xScale, vector.y * yScale);
        }, value);
    }

    std::optional<Glimit> rectangle(const cgm::VdcRectangle &extent) const
    {
        return std::visit([this](const auto &corners) -> std::optional<Glimit>
        {
            const std::optional<Gpoint> first = mapPoint(corners.front());
            const std::optional<Gpoint> last = mapPoint(corners.back());
            if (!first || !last)
            {
                return std::nullopt;
            }
            return Glimit{std::min(first->x, last->x), std::max(first->x, last->x),
                std::min(first->y, last->y), std::max(first->y, last->y)};
        }, extent);
    }

    double scale() const { return unit; }

private:
    static cgm::Point<double> toDouble(cgm::Point<std::int64_t> point)
    {
        return {static_cast<double>(point.x), static_cast<double>(point.y)};
    }

    static cgm::Point<double> toDouble(const cgm::RealVdcPoint &point)
    {
        return {cgmNumber(point.x), cgmNumber(point.y)};
    }

    static std::optional<Gpoint> checkedPoint(double x, double y)
    {
        constexpr Gfloat limit = std::numeric_limits<Gfloat>::max();
        if (!(std::abs(x) <= limit && std::abs(y) <= limit))
        {
            return std::nullopt;
        }
        return Gpoint{static_cast<Gfloat>(x), static_cast<Gfloat>(y)};
    }

    bool setExtent(cgm::Point<double> first, cgm::Point<double> last)
    {
        const double width = last.x - first.x;
        const double height = last.y - first.y;
        const double longest = std::max(std::abs(width), std::abs(height));
        if (width == 0 || height == 0 || !std::isfinite(width) || !std::isfinite(height)
            || !std::isfinite(1.0 / longest))
        {
            return false;
        }
        unit = 1.0 / longest;
        originX = first.x;
        originY = first.y;
        xScale = std::copysign(unit, width);
        yScale = std::copysign(unit, height);
        left = ((longest - std::abs(width)) / longest) * 0.5;
        bottom = ((longest - std::abs(height)) / longest) * 0.5;
        return true;
    }

    double unit = 1.0 / 32767;
    double xScale = unit;
    double yScale = unit;
    double originX = 0;
    double originY = 0;
    double left = 0;
    double bottom = 0;
};
}
