#pragma once

#include <gks/hp2393a.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint hp2623aWidth = 512;
inline constexpr Gint hp2623aHeight = 390;
inline constexpr Gint hp2623aMaxLineWidth = hp2623aWidth;

std::unique_ptr<Workstation> openHp2623a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2623aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {});

namespace hp2623a
{
enum class Report { Identity = 1, Display = 5, Shading = 11 };

bool checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format = {});
}
}
