#pragma once

#include <gks/xinput_dial_mapping.h>

namespace gks
{
inline int rawDialSource(int minor, int device, int source)
{
    if (minor < 1)
    {
        return device;
    }
    return device == source ? source : 0;
}

inline DialMotion dialAxisMotion(const DialBinding &binding, double value)
{
    const DialAxis &axis = binding.axis;
    if (axis.mode == DialAxisMode::AbsolutePosition)
    {
        const double fraction =
            (std::clamp(value, axis.minimum, axis.maximum) - axis.minimum)
            / (axis.maximum - axis.minimum);
        return {binding.valuator, binding.reversed ? 1 - fraction : fraction,
            DialMotionKind::NormalizedPosition};
    }
    return {binding.valuator, binding.reversed ? -value : value};
}

inline DialReport decodeXInputRawDials(const DialBindings &bindings, int source,
    const unsigned char *mask, std::size_t maskBytes, const double *values)
{
    if (source == 0 || !mask || !values)
    {
        return {};
    }

    DialReport report;
    for (std::size_t axis = 0; axis / 8 < maskBytes; ++axis)
    {
        if ((mask[axis / 8] & (1u << (axis % 8))) == 0)
        {
            continue;
        }
        const double value = *values++;
        const auto binding = std::find_if(bindings.begin(), bindings.end(),
            [source, axis](const DialBinding &entry) {
                return entry.source == source && static_cast<std::size_t>(entry.axis.number) == axis;
            });
        if (binding != bindings.end())
        {
            if (!std::isfinite(value))
            {
                return {};
            }
            const DialMotion motion = dialAxisMotion(*binding, value);
            if (motion.kind == DialMotionKind::NormalizedPosition || motion.value != 0)
            {
                report.push_back(motion);
            }
        }
    }
    return report;
}
}
