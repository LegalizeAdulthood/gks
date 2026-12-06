#pragma once

#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openTekColorForModel(const Gconn *connection, Gwstype type);
}
