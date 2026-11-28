#pragma once

#include <gks/hp2393a.h>

#include <array>

namespace gks
{
inline constexpr std::array<Gcobundl, 8> hp2397aColors{{
    {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
    {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
}};

Gcobundl realizeHp2397aColor(const Gcobundl &color);
std::unique_ptr<Workstation> openHp2397a(const Gconn *connection);
std::unique_ptr<Workstation> openHp2397aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format = {});
}
