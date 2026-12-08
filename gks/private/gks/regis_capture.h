#pragma once

#include <gks/display_escapes.h>

#include <optional>
#include <string>
#include <vector>

namespace gks
{
class TerminalByteSink;

enum class RegisHardcopyEncoding { Decwriter, Sixel, SixelLevel2 };

std::optional<std::vector<Gint>> readRegisHardcopy(TerminalByteSink &sink,
    const Gpixelread &request, RegisHardcopyEncoding encoding, std::string &queuedInput);
}
