#pragma once

#include <gks/character_terminal.h>

namespace gks
{
std::unique_ptr<Workstation> openHpgl(const Gconn *connection);
std::unique_ptr<Workstation> openHpglWithSink(std::unique_ptr<TerminalByteSink> sink);
} // namespace gks
