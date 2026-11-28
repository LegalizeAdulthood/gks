#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint hp2393aWidth = 512;
inline constexpr Gint hp2393aHeight = 390;

std::unique_ptr<Workstation> openHp2393a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2393aWithSink(std::unique_ptr<TerminalByteSink> sink);
}
