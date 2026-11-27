#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4207Width = 640;
inline constexpr Gint tek4207Height = 480;
inline constexpr Gint tek4224Width = 1024;
inline constexpr Gint tek4224Height = 768;

std::unique_ptr<Workstation> openTek4224(const Gconn *connection);
std::unique_ptr<Workstation> openTek4207(const Gconn *connection);
std::unique_ptr<Workstation> openTek4207WithSink(std::unique_ptr<TerminalByteSink> sink);
}
