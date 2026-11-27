#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;
inline constexpr Gint vt125Width = 768;
inline constexpr Gint vt125Height = 240;
inline constexpr Gint vt240Width = 800;
inline constexpr Gint vt240Height = 240;

std::unique_ptr<Workstation> openVT240(const Gconn *connection);
std::unique_ptr<Workstation> openVT240WithSink(std::unique_ptr<TerminalByteSink> sink);

Gint vt125Intensity(const Gcobundl &color);
Gcobundl realizeVT125Color(const Gcobundl &color);
Gcobundl realizeVT240Color(const Gcobundl &color);
std::unique_ptr<Workstation> openVT125(const Gconn *connection);
std::unique_ptr<Workstation> openVT125WithSink(std::unique_ptr<TerminalByteSink> sink);
}
