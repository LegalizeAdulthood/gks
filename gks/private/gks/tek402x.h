#pragma once

#include <gks/workstation.h>

#include <array>

namespace gks
{
constexpr Gint tek402xCellWidth = 8;
constexpr Gint tek402xCellHeight = 14;
constexpr Gint tek402xColumns = 80;
constexpr Gint tek402xWidth = tek402xColumns * tek402xCellWidth;
constexpr Gint tek4025DefaultRows = 16;
constexpr Gint tek4025Height = tek4025DefaultRows * tek402xCellHeight;
constexpr Gint tek4027DefaultRows = 33;
constexpr Gint tek4027Height = tek4027DefaultRows * tek402xCellHeight;
constexpr std::array<Gcobundl, 8> tek4027Colors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}}};

class TerminalByteSink;
std::unique_ptr<Workstation> openTek4025(const Gconn *connection);
std::unique_ptr<Workstation> openTek4027(const Gconn *connection);
std::unique_ptr<Workstation> openTek4025WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint rows = tek4025DefaultRows);
std::unique_ptr<Workstation> openTek4027WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint rows = tek4027DefaultRows);
}
