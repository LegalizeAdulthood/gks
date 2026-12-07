#pragma once

#include <gks/character_terminal.h>

namespace gks
{
// The 25-inch DVST displays a 4096-by-3120 rectangle of the 12-bit address space.
// Tekniques, Volume 8, Number 1, 4100 Series display specifications.
inline constexpr Gint tek4116Width = 4096;
inline constexpr Gint tek4116Height = 3120;

std::unique_ptr<Workstation> openTek4116WithSink(std::unique_ptr<TerminalByteSink> sink,
    TerminalOpenMode mode = TerminalOpenMode::Standard);
}
