#pragma once

#include <gks/x11_input_errors.h>
#include <gks/xinput_legacy_motion.h>

#include <X11/extensions/XInput.h>

#include <cstring>
#include <memory>

namespace gks
{
class X11LegacyDialSelection
{
public:
    explicit X11LegacyDialSelection(Display *connection) : display(connection) {}
    ~X11LegacyDialSelection() { reset(); }

    X11LegacyDialSelection(const X11LegacyDialSelection &) = delete;
    X11LegacyDialSelection &operator=(const X11LegacyDialSelection &) = delete;

    bool select(Window root, const std::vector<int> &sources)
    {
        reset();
        std::optional<std::vector<Device>> opened = openLegacyDialDevices(sources, [this](int source) {
            XDevice *device = nullptr;
            {
                X11InputErrors errors(display);
                device = XOpenDevice(display, static_cast<XID>(source));
                errors.checked();
            }
            return Device(device, CloseDevice{display});
        });
        if (!opened)
        {
            return false;
        }

        std::vector<XEventClass> classes;
        for (const Device &device : *opened)
        {
            int type = 0;
            XEventClass motion = 0;
            DeviceMotionNotify(device.get(), type, motion);
            if (type == 0)
            {
                types.clear();
                return false;
            }
            types.emplace_back(device->device_id, type);
            classes.push_back(motion);
        }
        selectedWindow = root;
        devices = std::move(*opened);
        bool selected = true;
        if (!classes.empty())
        {
            X11InputErrors errors(display);
            const int result = XSelectExtensionEvent(display, root, classes.data(),
                static_cast<int>(classes.size()));
            selected = errors.checked() && result == Success;
        }
        if (!selected)
        {
            reset();
        }
        return selected;
    }

    void reset()
    {
        if (!devices.empty())
        {
            std::vector<XEventClass> classes;
            for (const Device &device : devices)
            {
                XEventClass clear = 0;
                NoExtensionEvent(device.get(), 0, clear);
                classes.push_back(clear);
            }
            X11InputErrors errors(display);
            XSelectExtensionEvent(display, selectedWindow, classes.data(), static_cast<int>(classes.size()));
            errors.checked();
        }
        if (!types.empty())
        {
            XEvent ignored{};
            const auto matches = [](Display *, XEvent *event, XPointer data) -> Bool {
                const X11LegacyDialSelection *selection = reinterpret_cast<const X11LegacyDialSelection *>(data);
                return selection->isMotionType(event->type);
            };
            while (XCheckIfEvent(display, &ignored, matches, reinterpret_cast<XPointer>(this)))
            {
            }
        }
        devices.clear();
        types.clear();
        selectedWindow = None;
    }

    bool isMotionType(int type) const
    {
        return std::any_of(types.begin(), types.end(),
            [type](const std::pair<XID, int> &entry) { return entry.second == type; });
    }

    DialReport read(const XEvent &event, const DialBindings &bindings) const
    {
        if (!isMotionType(event.type))
        {
            return {};
        }
        XDeviceMotionEvent motion{};
        static_assert(sizeof(motion) <= sizeof(event));
        std::memcpy(&motion, &event, sizeof(motion));
        const auto type = std::find(types.begin(), types.end(), std::make_pair(motion.deviceid, event.type));
        if (type == types.end())
        {
            return {};
        }
        return decodeXInputLegacyDials(bindings, static_cast<int>(motion.deviceid),
            motion.first_axis, motion.axes_count, motion.axis_data);
    }

private:
    struct CloseDevice
    {
        Display *display;

        void operator()(XDevice *device) const
        {
            X11InputErrors errors(display);
            XCloseDevice(display, device);
            errors.checked();
        }
    };
    using Device = std::unique_ptr<XDevice, CloseDevice>;

    Display *display;
    Window selectedWindow = None;
    std::vector<Device> devices;
    std::vector<std::pair<XID, int>> types;
};
}
