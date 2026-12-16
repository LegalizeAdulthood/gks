#pragma once

#include <gks/x11_dial_devices.h>
#include <gks/x11_input_errors.h>

#include <array>

#ifdef GKS_HAVE_XINPUT1
#include <gks/x11_dial_legacy.h>
#endif
#ifdef GKS_HAVE_XINPUT2
#include <gks/x11_dial_raw.h>
#endif

namespace gks
{
class X11Dials
{
public:
    explicit X11Dials(Display *connection) : display(connection)
#ifdef GKS_HAVE_XINPUT1
        , legacy(connection)
#endif
    {
    }

    ~X11Dials() { activate(false); }

    void configure(XInputVersion negotiated, std::vector<int> ids)
    {
        version = negotiated;
        configured = std::move(ids);
#ifdef GKS_HAVE_XINPUT2
        if (usesModernPointer())
        {
            unsigned char bits[XIMaskLen(XI_HierarchyChanged)]{};
            XISetMask(bits, XI_HierarchyChanged);
            XISetMask(bits, XI_DeviceChanged);
            XIEventMask mask{XIAllDevices, static_cast<int>(sizeof(bits)), bits};
            X11InputErrors errors(display);
            XISelectEvents(display, DefaultRootWindow(display), &mask, 1);
            if (!errors.checked())
            {
                return;
            }
        }
#endif
        refresh();
    }

    bool usesModernPointer() const
    {
        return version.protocol == XInputProtocol::Modern && !configured.empty();
    }

    bool bindsSource(int source) const
    {
        return std::any_of(bindings.begin(), bindings.end(), [source](const DialBinding &binding) {
            return binding.source == source;
        });
    }

    void activate(bool enabled)
    {
        if (enabled == active)
        {
            return;
        }
        active = enabled;
#ifdef GKS_HAVE_XINPUT2
        if (version.protocol == XInputProtocol::Modern)
        {
            selectModern(enabled ? sources() : std::vector<int>{});
        }
#endif
#ifdef GKS_HAVE_XINPUT1
        if (version.protocol == XInputProtocol::Legacy)
        {
            if (enabled && !bindings.empty())
            {
                legacy.select(DefaultRootWindow(display), sources());
            }
            else
            {
                legacy.reset();
            }
        }
#endif
    }

#ifdef GKS_HAVE_XINPUT2
    void drainRawEvents(int opcode)
    {
        XEvent event{};
        const auto matches = [](Display *, XEvent *candidate, XPointer data) -> Bool {
            const int expected = *reinterpret_cast<const int *>(data);
            return candidate->type == GenericEvent && candidate->xcookie.extension == expected
                && candidate->xcookie.evtype == XI_RawMotion;
        };
        while (XCheckIfEvent(display, &event, matches, reinterpret_cast<XPointer>(&opcode)))
        {
            const X11InputCookie packet(display, event.xcookie);
        }
    }

    DialReport readRaw(const XIRawEvent &event) const
    {
        return active ? x11RawDialReport(event, version.minor, bindings) : DialReport{};
    }

    void hierarchyChanged(const XIHierarchyEvent &event)
    {
        bool affected = false;
        for (int index = 0; index < event.num_info; ++index)
        {
            const XIHierarchyInfo &device = event.info[index];
            if (device.flags == 0)
            {
                continue;
            }
            if ((device.flags & (XISlaveRemoved | XIDeviceDisabled)) != 0)
            {
                // An ID can be reassigned before the next input read.
                affected |= retireXInputDialSource(configured, device.deviceid);
            }
            else
            {
                affected |= hasConfiguredSource(device.deviceid);
            }
        }
        if (affected)
        {
            refresh();
        }
    }

    void deviceChanged(const XIDeviceChangedEvent &event)
    {
        if (event.reason == XIDeviceChange && hasConfiguredSource(event.deviceid))
        {
            refresh();
        }
    }
#endif

#ifdef GKS_HAVE_XINPUT1
    bool isLegacyMotion(int type) const { return active && legacy.isMotionType(type); }
    DialReport readLegacy(const XEvent &event) const { return legacy.read(event, bindings); }
#endif

private:
    bool hasConfiguredSource(int source) const
    {
        return source > 0 && std::any_of(configured.begin(), configured.end(), [source](int id) {
            return id == source || id == -source;
        });
    }

    std::vector<int> sources() const
    {
        std::vector<int> ids;
        for (const DialBinding &binding : bindings)
        {
            if (ids.empty() || ids.back() != binding.source)
            {
                ids.push_back(binding.source);
            }
        }
        return ids;
    }

    void refresh()
    {
        const std::vector<DialDevice> devices = listXInputDialDevices(display, version.protocol);
        const std::optional<DialBindings> mapped = mapXInputDials(configured, devices);
        bindings = mapped.value_or(DialBindings{});
#ifdef GKS_HAVE_XINPUT2
        if (active && version.protocol == XInputProtocol::Modern)
        {
            selectModern(sources());
        }
#endif
    }

#ifdef GKS_HAVE_XINPUT2
    void selectModern(const std::vector<int> &desired)
    {
        if (desired == selected)
        {
            return;
        }
        const Window root = DefaultRootWindow(display);
        std::array<int, dialRowCount> removed{};
        std::size_t removedCount = 0;
        for (int source : selected)
        {
            if (std::find(desired.begin(), desired.end(), source) == desired.end())
            {
                removed[removedCount++] = source;
            }
        }
        X11InputErrors errors(display);
        selectX11RawDials(display, root, removed.data(), removedCount, false);
        selectX11RawDials(display, root, desired.data(), desired.size(), true);
        errors.checked();
        selected = desired;
    }
#endif

    Display *display;
    XInputVersion version;
    std::vector<int> configured;
    DialBindings bindings;
    bool active = false;
#ifdef GKS_HAVE_XINPUT1
    X11LegacyDialSelection legacy;
#endif
#ifdef GKS_HAVE_XINPUT2
    std::vector<int> selected;
#endif
};
}
