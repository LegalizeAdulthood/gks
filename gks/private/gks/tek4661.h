#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gint tek4661StepsPerInch = 200;
inline constexpr Gipoint tek4661Raster{15 * tek4661StepsPerInch + 1, 10 * tek4661StepsPerInch + 1};
inline constexpr Gfloat tek4661MetersPerStep = 0.0254f / tek4661StepsPerInch;

std::unique_ptr<Workstation> openTek4661(const Gconn *connection);
std::unique_ptr<Workstation> openTek4661WithSink(std::unique_ptr<TerminalByteSink> sink);
} // namespace gks
