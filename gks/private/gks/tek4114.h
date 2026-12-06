#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gint tek4114Width = 4096;
// The host programmer's manual guarantees visibility through Y = 3127.
inline constexpr Gint tek4114Height = 3128;

std::unique_ptr<Workstation> openTek4114WithSink(std::unique_ptr<TerminalByteSink> sink);
}
