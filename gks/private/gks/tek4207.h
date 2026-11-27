#pragma once

#include <gks/workstation.h>

#include <array>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint tek4207Width = 640;
inline constexpr Gint tek4207Height = 480;
inline constexpr Gint tek4224Width = 1024;
inline constexpr Gint tek4224Height = 768;
inline constexpr Gint tek4225Width = 1280;
inline constexpr Gint tek4225Height = 1024;
inline constexpr Gint tek4224ColorCount = 256;
inline constexpr Gint tek4224MaxLineWidth = 1023;
inline constexpr Gint tek4225MaxLineWidth = 100;
extern const std::array<Gcobundl, tek4224ColorCount> tek4224Colors;
extern const std::array<Gcobundl, tek4224ColorCount> tek4225Colors;
extern const std::array<Gcobundl, 16> tek4235Colors;
inline constexpr Gint tek4237ColorCount = 4096;
inline constexpr Gint tek4237PredefinedColors = 257;
extern const std::array<Gcobundl, tek4237ColorCount> tek4237Colors;
std::unique_ptr<Workstation> openTek4237(const Gconn *connection);
std::unique_ptr<Workstation> openTek4237WithSink(std::unique_ptr<TerminalByteSink> sink);

std::unique_ptr<Workstation> openTek4235(const Gconn *connection);
std::unique_ptr<Workstation> openTek4235WithSink(std::unique_ptr<TerminalByteSink> sink);
std::unique_ptr<Workstation> openTek4235EightPlane(const Gconn *connection);
std::unique_ptr<Workstation> openTek4225(const Gconn *connection);
std::unique_ptr<Workstation> openTek4225WithSink(std::unique_ptr<TerminalByteSink> sink);
std::unique_ptr<Workstation> openTek4224(const Gconn *connection);
std::unique_ptr<Workstation> openTek4224WithSink(std::unique_ptr<TerminalByteSink> sink);
std::unique_ptr<Workstation> openTek4207(const Gconn *connection);
std::unique_ptr<Workstation> openTek4207WithSink(std::unique_ptr<TerminalByteSink> sink);
}
