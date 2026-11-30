#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gipoint hp1350aRaster{1023, 1024};
inline constexpr Gipoint hp1351aRaster{1021, 1021};
inline constexpr Gint hp1350aMaxLineWidth = 8;

Gcobundl realizeHp1350aColor(const Gcobundl &color);

std::unique_ptr<Workstation> openHp1350a(const Gconn *connection);
std::unique_ptr<Workstation> openHp1351a(const Gconn *connection);
std::unique_ptr<Workstation> openHp1351aWithSink(std::unique_ptr<TerminalByteSink> sink);
std::unique_ptr<Workstation> openHp1350aWithSink(std::unique_ptr<TerminalByteSink> sink);
}
