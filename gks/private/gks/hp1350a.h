#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gipoint hp1350aRaster{1023, 1024};

std::unique_ptr<Workstation> openHp1350a(const Gconn *connection);
}
