#pragma once

#include <gks/character_terminal.h>

namespace gks
{
std::unique_ptr<Workstation> openCalcomp1043gt(const Gconn *connection);
std::unique_ptr<Workstation> openCalcomp1043gtWithSink(std::unique_ptr<TerminalByteSink> sink);
}
