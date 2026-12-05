#pragma once

#include <gks/display_escapes.h>

namespace gks
{
class Workstation;

inline thread_local const Workstation *notifyingDisplay = nullptr;

class DisplayRedrawNotifier
{
public:
    void set(Gint station, const Gdisplayredraw &registration)
    {
        wsId = station;
        callback = registration;
    }

    void notify(const Workstation &workstation, Gredrawreason reason) const
    {
        if (!callback.handler || notifyingDisplay)
        {
            return;
        }
        notifyingDisplay = &workstation;
        callback.handler(wsId, reason, callback.context);
        notifyingDisplay = nullptr;
    }

private:
    Gint wsId = 0;
    Gdisplayredraw callback{};
};
}
