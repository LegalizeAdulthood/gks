#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;
inline constexpr Gint vt125Width = 768;
inline constexpr Gint vt125Height = 240;

Gint vt125Intensity(const Gcobundl &color);
Gcobundl realizeVT125Color(const Gcobundl &color);
std::unique_ptr<Workstation> openVT125(const Gconn *connection);
std::unique_ptr<Workstation> openVT125WithSink(std::unique_ptr<TerminalByteSink> sink);
}
