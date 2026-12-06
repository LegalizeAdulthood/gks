#pragma once

#include <gks/character_terminal.h>

#include <array>

namespace gks
{
inline constexpr Gint tek4113Width = 640;
inline constexpr Gint tek4113Height = 480;
inline constexpr Gint tek4113InstalledPlanes = 3;
inline constexpr Gint tek4113Option21InstalledPlanes = 4;
inline constexpr Gint tek4113DialogPlanes = 1;

inline constexpr std::array<Gcobundl, 1 << (tek4113InstalledPlanes - tek4113DialogPlanes)> tek4113Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}
}};

inline constexpr std::array<Gcobundl, 1 << (tek4113Option21InstalledPlanes - tek4113DialogPlanes)>
    tek4113Option21Colors{{
        tek4113Colors[0], tek4113Colors[1], tek4113Colors[2], tek4113Colors[3],
        {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
    }};

Gcobundl realizeTek4113Color(const Gcobundl &color);
std::unique_ptr<Workstation> openTek4113WithSink(std::unique_ptr<TerminalByteSink> sink, Gwstype type);
}
