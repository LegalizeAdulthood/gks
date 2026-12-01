#pragma once

#include <gks/workstation.h>

namespace gks
{
std::unique_ptr<Workstation> openCgmBinaryInput(const Gconn *connection);
std::unique_ptr<Workstation> openCgmClearTextInput(const Gconn *connection);
}
