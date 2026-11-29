#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint postScriptMargin = 18;
inline constexpr Gint letterWidth = 612;
inline constexpr Gint letterHeight = 792;
inline constexpr Gfloat metersPerPostScriptPoint = 0.0254f / 72;

inline constexpr Gipoint postScriptRaster(bool landscape)
{
    return { (landscape ? letterHeight : letterWidth) - 2 * postScriptMargin + 1,
        (landscape ? letterWidth : letterHeight) - 2 * postScriptMargin + 1 };
}

std::unique_ptr<Workstation> openPostScript(const Gconn *connection);
}
