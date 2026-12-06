#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gipoint pngDefaultRaster{1024, 768};

std::unique_ptr<Workstation> openPng(const Gconn *connection);
}
