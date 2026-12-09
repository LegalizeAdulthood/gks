#pragma once

#include <gks/hp2623a.h>

#include <array>

namespace gks
{
std::unique_ptr<Workstation> openHp2627a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2627aPreserving(const Gconn *connection);
std::unique_ptr<Workstation> openHp2627aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {}, bool useTablet = false);

namespace hp2627a
{
inline constexpr std::array<Gcobundl, 8> colors{{
    {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
    {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
}};

Gint realizePen(const Gcobundl &color);
Gcobundl realizeColor(const Gcobundl &color);

enum class Report { Identity = 1, Display = 5, Capabilities = 6, Shading = 11 };

bool checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format = {});
}
}
