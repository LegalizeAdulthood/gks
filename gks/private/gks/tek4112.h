#pragma once

#include <gks/character_terminal.h>

#include <array>

namespace gks
{
inline constexpr Gint tek4112Width = 640;
inline constexpr Gint tek4112Height = 480;
inline constexpr Gint tek4112InstalledPlanes = 3;
inline constexpr Gint tek4112DialogPlanes = tek4112InstalledPlanes > 1 ? 1 : 0;
inline constexpr Gint tek4112GraphicsPlanes = tek4112InstalledPlanes - tek4112DialogPlanes;
inline constexpr std::array<Gcobundl, 1 << tek4112GraphicsPlanes> tek4112Colors{{
    {0, 0, 0}, {1, 1, 1}, {0.37f, 0.37f, 0.37f}, {0.71f, 0.71f, 0.71f}
}};

Gcobundl realizeTek4112Color(const Gcobundl &color);
std::unique_ptr<Workstation> openTek4112WithSink(std::unique_ptr<TerminalByteSink> sink);
}
