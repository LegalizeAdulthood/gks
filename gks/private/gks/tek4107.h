#pragma once

#include <gks/workstation.h>

#include <array>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4107Width = 640;
inline constexpr Gint tek4107Height = 480;
inline constexpr Gint tek4107ColorCount = 16;

// Initial GKS palette from Starlink's GK1TID.
inline constexpr std::array<Gcobundl, tek4107ColorCount> tek4107Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1},
    {0, 0, 0}, {0.20f, 0.20f, 0.20f}, {0.33f, 0.33f, 0.33f},
    {0.47f, 0.47f, 0.47f}, {0.60f, 0.60f, 0.60f},
    {0.73f, 0.73f, 0.73f}, {0.87f, 0.87f, 0.87f}, {1, 1, 1}
}};

std::unique_ptr<Workstation> openTek4107(const Gconn *connection);
std::unique_ptr<Workstation> openTek4107WithSink(std::unique_ptr<TerminalByteSink> sink);
}
