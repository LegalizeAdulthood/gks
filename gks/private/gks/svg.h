#pragma once

#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openSvg(const Gconn *connection);
}
