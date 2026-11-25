#pragma once

#include <gks/workstation.h>

#include <array>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4105Width = 480;
inline constexpr Gint tek4105Height = 360;
inline constexpr Gint tek4105ColorCount = 8;
inline constexpr std::array<Gcobundl, tek4105ColorCount> tek4105Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
}};

Gcobundl realizeTek4105Color(const Gcobundl &color);
std::unique_ptr<Workstation> openTek4105(const Gconn *connection);
std::unique_ptr<Workstation> openTek4105WithSink(std::unique_ptr<TerminalByteSink> sink);
}
