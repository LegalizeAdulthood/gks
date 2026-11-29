#pragma once

#include <gks/character_terminal.h>

#include <array>

namespace gks
{
inline constexpr Gpoint tek4663PageMeters{0.5334f, 0.3937f};
inline constexpr Gipoint tek4663Raster{4096, 3023};
inline constexpr std::array<Gcobundl, 3> tek4663Inks{{{1, 1, 1}, {0, 0, 0}, {1, 0, 0}}};

std::unique_ptr<Workstation> openTek4663(const Gconn *connection);
} // namespace gks
