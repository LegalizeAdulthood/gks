#pragma once

#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openMetafileInput(const Gconn *connection);
std::unique_ptr<Workstation> openMetafileOutput(const Gconn *connection);
}
