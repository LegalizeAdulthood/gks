#pragma once

#include <gks/dial_input.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace gks
{
enum class DialAxisMode { RelativeMotion, AbsolutePosition, Unsupported };

struct DialAxis
{
    int number;
    DialAxisMode mode = DialAxisMode::RelativeMotion;
    double minimum = 0;
    double maximum = 0;

    bool operator==(const DialAxis &other) const
    {
        return number == other.number && mode == other.mode
            && minimum == other.minimum && maximum == other.maximum;
    }
};

inline void PrintTo(const DialAxis &axis, std::ostream *output)
{
    *output << "axis " << axis.number << " (" << static_cast<int>(axis.mode)
        << ", " << axis.minimum << " to " << axis.maximum << ')';
}

struct DialDevice
{
    int id;
    bool available;
    std::vector<DialAxis> axes;
};

struct DialBinding
{
    int source;
    DialAxis axis;
    Gint valuator;
    bool reversed;
};

using DialBindings = std::vector<DialBinding>;

inline bool validDialAxis(const DialAxis &axis)
{
    return axis.number >= 0
        && (axis.mode == DialAxisMode::RelativeMotion
            || (axis.mode == DialAxisMode::AbsolutePosition && std::isfinite(axis.minimum)
                && std::isfinite(axis.maximum) && axis.minimum < axis.maximum
                && std::isfinite(axis.maximum - axis.minimum)));
}

inline bool retireXInputDialSource(std::vector<int> &sources, int retired)
{
    if (retired <= 0)
    {
        return false;
    }
    bool found = false;
    for (int &source : sources)
    {
        if (source == retired || source == -retired)
        {
            source = 0;
            found = true;
        }
    }
    return found;
}

// A negative ID reverses its dials. Zero leaves a row available for keyboard input.
inline std::optional<DialBindings> mapXInputDials(const std::vector<int> &sources,
    const std::vector<DialDevice> &devices)
{
    const bool singleBox = sources.size() == 1;
    if (!singleBox && sources.size() != dialRowCount)
    {
        return std::nullopt;
    }

    DialBindings bindings;
    for (std::size_t row = 0; row < sources.size(); ++row)
    {
        const int source = sources[row];
        if (!singleBox && source == 0)
        {
            continue;
        }
        if (source == 0 || source == std::numeric_limits<int>::min())
        {
            return std::nullopt;
        }

        const int id = std::abs(source);
        const auto device = std::find_if(devices.begin(), devices.end(),
            [id](const DialDevice &candidate) { return candidate.id == id; });
        const Gint expected = singleBox ? dialCount : dialsPerRow;
        if (device == devices.end() || !device->available || device->axes.size() != static_cast<std::size_t>(expected)
            || std::any_of(bindings.begin(), bindings.end(),
                [id](const DialBinding &binding) { return binding.source == id; }))
        {
            return std::nullopt;
        }

        std::vector<DialAxis> axes = device->axes;
        std::sort(axes.begin(), axes.end(), [](const DialAxis &left, const DialAxis &right) {
            return left.number < right.number;
        });
        if (!std::all_of(axes.begin(), axes.end(), validDialAxis)
            || std::adjacent_find(axes.begin(), axes.end(),
                [](const DialAxis &left, const DialAxis &right) {
                    return left.number == right.number;
                }) != axes.end())
        {
            return std::nullopt;
        }
        Gint valuator = static_cast<Gint>(row) * dialsPerRow + 1;
        for (const DialAxis &axis : axes)
        {
            bindings.push_back({id, axis, valuator++, source < 0});
        }
    }
    return bindings;
}
}
