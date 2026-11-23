#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint win32Width = 640;
inline constexpr Gint win32Height = 480;

std::unique_ptr<Workstation> openWin32(const Gconn *connection);
}
