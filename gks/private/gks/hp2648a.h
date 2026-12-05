#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint hp2648aWidth = 720;
inline constexpr Gint hp2648aHeight = 360;

std::unique_ptr<Workstation> openHp2648a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2648aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2648aWithSink(std::unique_ptr<TerminalByteSink> sink);
}
