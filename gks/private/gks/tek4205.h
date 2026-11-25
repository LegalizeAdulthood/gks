#pragma once

#include <gks/workstation.h>

#include <array>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4205Width = 480;
inline constexpr Gint tek4205Height = 360;
inline constexpr Gint tek4205ColorCount = 16;
inline constexpr std::array<Gcobundl, tek4205ColorCount> tek4205Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0},
    {1, 0.5f, 0}, {0.5f, 1, 0}, {0, 1, 0.5f}, {0, 0.5f, 1},
    {0.5f, 0, 1}, {1, 0, 0.5f}, {0.33f, 0.33f, 0.33f}, {0.66f, 0.66f, 0.66f}
}};

Gcobundl realizeTek4205Color(const Gcobundl &color);
std::unique_ptr<Workstation> openTek4205(const Gconn *connection);
std::unique_ptr<Workstation> openTek4205WithSink(std::unique_ptr<TerminalByteSink> sink);
}
