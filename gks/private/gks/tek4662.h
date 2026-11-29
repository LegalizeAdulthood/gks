#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gipoint tek4662Raster{4096, 2731};

struct Tek4662Setup
{
    char address = 'A';
};

std::unique_ptr<Workstation> openTek4662(const Gconn *connection);
std::unique_ptr<Workstation> openTek4662WithSink(std::unique_ptr<TerminalByteSink> sink,
    Tek4662Setup setup = {});
} // namespace gks
