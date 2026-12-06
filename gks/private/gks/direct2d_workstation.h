#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint direct2dWidth = 640;
inline constexpr Gint direct2dHeight = 480;

std::unique_ptr<Workstation> openDirect2d(const Gconn *connection);
}
