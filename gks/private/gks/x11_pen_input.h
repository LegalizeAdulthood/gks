#pragma once

#include <gks/request_input.h>

#include <X11/extensions/XInput2.h>

#include <cmath>

namespace gks
{
struct X11PressureAxis
{
    int device;
    int number;
    double min;
    double max;
};

inline std::optional<X11PressureAxis> x11PressureAxis(const XIDeviceInfo *devices, int count,
    Atom pressure, int requestedDevice)
{
    std::optional<X11PressureAxis> result;
    if (pressure == None)
    {
        return result;
    }
    for (int index = 0; index < count; ++index)
    {
        const XIDeviceInfo &device = devices[index];
        if (!device.enabled || device.use != XISlavePointer
            || (requestedDevice != 0 && device.deviceid != requestedDevice))
        {
            continue;
        }
        for (int entry = 0; entry < device.num_classes; ++entry)
        {
            const XIAnyClassInfo *const metadata = device.classes[entry];
            if (metadata->type != XIValuatorClass)
            {
                continue;
            }
            const XIValuatorClassInfo &axis = *reinterpret_cast<const XIValuatorClassInfo *>(metadata);
            if (axis.sourceid == device.deviceid && axis.label == pressure && axis.number >= 0
                && axis.mode == XIModeAbsolute && std::isfinite(axis.min)
                && std::isfinite(axis.max) && axis.max > axis.min)
            {
                if (result)
                {
                    // Only choose a device automatically when the match is unique.
                    return std::nullopt;
                }
                result = X11PressureAxis{device.deviceid, axis.number, axis.min, axis.max};
            }
        }
    }
    return result;
}

inline bool x11AcceptPointer(const XIDeviceEvent &event, const X11PressureAxis &axis)
{
    return event.sourceid != axis.device || (event.flags & XIPointerEmulated) == 0;
}

inline std::optional<Gfloat> x11PointerPressure(const XIDeviceEvent &event,
    const X11PressureAxis &axis)
{
    const XIValuatorState &values = event.valuators;
    if (event.sourceid != axis.device || axis.number / 8 >= values.mask_len
        || !values.mask || !values.values || !XIMaskIsSet(values.mask, axis.number))
    {
        return std::nullopt;
    }
    int offset = 0;
    for (int index = 0; index < axis.number; ++index)
    {
        offset += XIMaskIsSet(values.mask, index) != 0;
    }
    const double value = values.values[offset];
    if (!std::isfinite(value))
    {
        return std::nullopt;
    }
    return static_cast<Gfloat>(std::clamp((value - axis.min) / (axis.max - axis.min), 0.0, 1.0));
}
}
