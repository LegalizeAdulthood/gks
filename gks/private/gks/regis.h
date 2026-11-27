#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;
inline constexpr Gint vt125Width = 768;
inline constexpr Gint vt125Height = 240;

std::unique_ptr<Workstation> openVT125(const Gconn *connection);
}
