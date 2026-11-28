#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gipoint aed767StandardRaster{768, 575};

std::unique_ptr<Workstation> openAed767(const Gconn *connection);
std::unique_ptr<Workstation> openAed767WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gipoint raster = aed767StandardRaster, bool legacyDfp = false);
}
