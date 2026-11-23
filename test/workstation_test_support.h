#pragma once

#include <gks/workstation.h>

// State tests supply a backend so unrelated operations do not write to files.
inline Gint openStubWorkstation(Gint wsId, const Gconn *connection, Gwstype type)
{
    gks::setWorkstationFactoryForTest([]([[maybe_unused]] const Gconn *connectionId)
    {
        return std::make_unique<gks::Workstation>();
    });
    const Gint status = gopenws(wsId, connection, type);
    gks::setWorkstationFactoryForTest({});
    return status;
}
