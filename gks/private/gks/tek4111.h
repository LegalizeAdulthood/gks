#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gint tek4111Width = 1024;
inline constexpr Gint tek4111Height = 768;
inline constexpr Gint tek4111ColorCount = 16;

Gcobundl realizeTek4111Color(const Gcobundl &color);
std::unique_ptr<Workstation> openTek4111WithSink(std::unique_ptr<TerminalByteSink> sink);
}
