#pragma once

#include <gks/xinput_dial_motion.h>

#include <utility>

namespace gks
{
inline DialReport decodeXInputLegacyDials(const DialBindings &bindings, int source,
    int firstAxis, int count, const int *values)
{
    if (!values || firstAxis < 0 || firstAxis > 255 || count < 1 || count > 6)
    {
        return {};
    }
    DialReport report;
    for (const DialBinding &binding : bindings)
    {
        const int axis = binding.axis.number - firstAxis;
        if (binding.source == source && axis >= 0 && axis < count)
        {
            const DialMotion motion = dialAxisMotion(binding, values[axis]);
            if (motion.kind == DialMotionKind::NormalizedPosition || motion.value != 0)
            {
                report.push_back(motion);
            }
        }
    }
    return report;
}

template <typename Open>
auto openLegacyDialDevices(const std::vector<int> &sources, Open open)
    -> std::optional<std::vector<decltype(open(0))>>
{
    std::vector<decltype(open(0))> devices;
    for (int source : sources)
    {
        auto device = open(source);
        if (!device)
        {
            return std::nullopt;
        }
        devices.push_back(std::move(device));
    }
    return devices;
}
}
