#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gpoint tek4663PageMeters{0.5334f, 0.3937f};
inline constexpr Gipoint tek4663Raster{4096, 3023};

std::unique_ptr<Workstation> openTek4663(const Gconn *connection);
} // namespace gks
