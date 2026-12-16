#pragma once

#include <gks/xinput_dial_motion.h>

#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>

#include <array>

namespace gks
{
class X11InputCookie
{
public:
    X11InputCookie(Display *connection, XGenericEventCookie &event)
        : display(connection), cookie(XGetEventData(connection, &event) ? &event : nullptr)
    {
    }

    ~X11InputCookie()
    {
        if (cookie)
        {
            XFreeEventData(display, cookie);
        }
    }

    X11InputCookie(const X11InputCookie &) = delete;
    X11InputCookie &operator=(const X11InputCookie &) = delete;

    const void *data() const { return cookie ? cookie->data : nullptr; }

private:
    Display *display;
    XGenericEventCookie *cookie;
};

inline DialReport x11RawDialReport(const XIRawEvent &event, int minor,
    const DialBindings &bindings)
{
    const int source = rawDialSource(minor, event.deviceid, event.sourceid);
    return decodeXInputRawDials(bindings, source, event.valuators.mask,
        static_cast<std::size_t>(std::max(0, event.valuators.mask_len)), event.raw_values);
}

inline bool selectX11RawDials(Display *display, Window root,
    const int *sources, std::size_t count, bool enable)
{
    if (count == 0)
    {
        return true;
    }

    unsigned char bits[XIMaskLen(XI_RawMotion)]{};
    if (enable)
    {
        XISetMask(bits, XI_RawMotion);
    }
    std::array<XIEventMask, dialRowCount> masks{};
    if (count > masks.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < count; ++index)
    {
        masks[index] = {sources[index], static_cast<int>(sizeof(bits)), bits};
    }
    return XISelectEvents(display, root, masks.data(), static_cast<int>(count)) == Success;
}
}
