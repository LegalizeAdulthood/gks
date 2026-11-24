#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint hp2648aWidth = 720;
inline constexpr Gint hp2648aHeight = 360;

std::unique_ptr<Workstation> openHp2648a(const Gconn *connection);
}
