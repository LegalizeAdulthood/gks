#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint hp2623aWidth = 512;
inline constexpr Gint hp2623aHeight = 390;

std::unique_ptr<Workstation> openHp2623a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink);
}
