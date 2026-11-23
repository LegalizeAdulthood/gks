#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint tek4014Width = 1024;
inline constexpr Gint tek4014Height = 780;

std::unique_ptr<Workstation> openTek4014(const Gconn *connection);
}
