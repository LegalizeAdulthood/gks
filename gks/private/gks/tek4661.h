#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gipoint tek4661Raster{3001, 2001};

std::unique_ptr<Workstation> openTek4661(const Gconn *connection);
std::unique_ptr<Workstation> openTek4661WithSink(std::unique_ptr<TerminalByteSink> sink);
} // namespace gks
