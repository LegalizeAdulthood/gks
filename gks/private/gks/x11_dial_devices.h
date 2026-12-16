#pragma once

#include <gks/xinput_dial_mapping.h>
#include <gks/xinput_version.h>

#include <memory>

#include <X11/Xlib.h>
#ifdef GKS_HAVE_XINPUT1
#include <X11/extensions/XInput.h>
#endif
#ifdef GKS_HAVE_XINPUT2
#include <X11/extensions/XInput2.h>
#endif

namespace gks
{
#ifdef GKS_HAVE_XINPUT2
inline DialDevice describeXInputDials(const XIDeviceInfo &device)
{
    DialDevice result{device.deviceid, device.enabled
        && (device.use == XISlavePointer || device.use == XIFloatingSlave), {}};
    for (int index = 0; index < device.num_classes; ++index)
    {
        const XIAnyClassInfo *description = device.classes[index];
        if (description->type == XIValuatorClass && description->sourceid == device.deviceid)
        {
            const XIValuatorClassInfo &axis = *reinterpret_cast<const XIValuatorClassInfo *>(description);
            const DialAxisMode mode = axis.mode == XIModeRelative ? DialAxisMode::RelativeMotion
                : axis.mode == XIModeAbsolute ? DialAxisMode::AbsolutePosition : DialAxisMode::Unsupported;
            result.axes.push_back({axis.number, mode, axis.min, axis.max});
        }
    }
    return result;
}
#endif

#ifdef GKS_HAVE_XINPUT1
inline DialDevice describeXInputDials(const XDeviceInfo &device)
{
    DialDevice result{static_cast<int>(device.id), device.id <= std::numeric_limits<int>::max()
        && (device.use == IsXExtensionDevice || device.use == IsXExtensionPointer), {}};
    const XAnyClassInfo *description = device.inputclassinfo;
    for (int index = 0; description && index < device.num_classes; ++index)
    {
        if (description->length <= 0)
        {
            result.available = false;
            break;
        }
        if (description->c_class == ValuatorClass)
        {
            const XValuatorInfo &valuators = *reinterpret_cast<const XValuatorInfo *>(description);
            const DialAxisMode mode = valuators.mode == Relative ? DialAxisMode::RelativeMotion
                : valuators.mode == Absolute ? DialAxisMode::AbsolutePosition : DialAxisMode::Unsupported;
            for (int axis = 0; axis < valuators.num_axes; ++axis)
            {
                const XAxisInfo &range = valuators.axes[axis];
                result.axes.push_back({axis, mode, static_cast<double>(range.min_value),
                    static_cast<double>(range.max_value)});
            }
        }
        description = reinterpret_cast<const XAnyClassInfo *>(
            reinterpret_cast<const char *>(description) + description->length);
    }
    return result;
}
#endif

template <typename DeviceList>
std::vector<DialDevice> describeXInputDevices(const DeviceList &devices, int count)
{
    std::vector<DialDevice> result;
    for (int index = 0; devices && index < count; ++index)
    {
        result.push_back(describeXInputDials(devices.get()[index]));
    }
    return result;
}

inline std::vector<DialDevice> listXInputDialDevices(Display *display, XInputProtocol protocol)
{
    int count = 0;
#ifdef GKS_HAVE_XINPUT2
    if (protocol == XInputProtocol::Modern)
    {
        const std::unique_ptr<XIDeviceInfo, decltype(&XIFreeDeviceInfo)> devices(
            XIQueryDevice(display, XIAllDevices, &count), XIFreeDeviceInfo);
        return describeXInputDevices(devices, count);
    }
#endif
#ifdef GKS_HAVE_XINPUT1
    if (protocol == XInputProtocol::Legacy)
    {
        const std::unique_ptr<XDeviceInfo, decltype(&XFreeDeviceList)> devices(
            XListInputDevices(display, &count), XFreeDeviceList);
        return describeXInputDevices(devices, count);
    }
#endif
    static_cast<void>(display);
    static_cast<void>(protocol);
    static_cast<void>(count);
    return {};
}
}
