#pragma once

#include <gks/workstation.h>

namespace gks
{
constexpr Gint tek402xCellWidth = 8;
constexpr Gint tek402xCellHeight = 14;
constexpr Gint tek402xColumns = 80;
constexpr Gint tek402xWidth = tek402xColumns * tek402xCellWidth;
constexpr Gint tek4025DefaultRows = 16;
constexpr Gint tek4025Height = tek4025DefaultRows * tek402xCellHeight;

std::unique_ptr<Workstation> openTek4025(const Gconn *connection);
}
