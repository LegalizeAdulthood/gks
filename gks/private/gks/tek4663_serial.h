#pragma once

#include <gks/character_terminal.h>

namespace gks
{
std::unique_ptr<Workstation> openTek4663WithSink(std::unique_ptr<TerminalByteSink> sink,
    std::string_view options);
} // namespace gks
