#pragma once

#include <gks/aed_tablet.h>
#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gipoint aed1024StandardRaster{1024, 767};
inline constexpr Gint aed1024AlternateHeight = 768;

std::unique_ptr<Workstation> openAed1024(const Gconn *connection);
std::unique_ptr<Workstation> openAed1024Preserving(const Gconn *connection);
std::unique_ptr<Workstation> openAed1024WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint height = aed1024StandardRaster.y, bool legacyDfp = false,
    std::optional<aed::TabletMapping> tablet = std::nullopt, aed::TabletMode mode = {});
}
