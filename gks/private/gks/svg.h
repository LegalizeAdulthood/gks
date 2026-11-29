#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint svgCanvasSize = 500;
inline constexpr Gipoint svgRaster{svgCanvasSize + 1, svgCanvasSize + 1};

std::unique_ptr<Workstation> openSvg(const Gconn *connection);
}
