#pragma once

#include <gks/character_terminal.h>

namespace gks
{
std::unique_ptr<Workstation> openCalcomp81(const Gconn *connection);
std::unique_ptr<Workstation> openCalcomp81WithSink(std::unique_ptr<TerminalByteSink> sink);
}
