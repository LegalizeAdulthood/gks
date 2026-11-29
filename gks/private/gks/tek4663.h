#pragma once

#include <gks/character_terminal.h>

namespace gks
{
std::unique_ptr<Workstation> openTek4663(const Gconn *connection);
} // namespace gks
