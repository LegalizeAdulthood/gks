#pragma once

#include <gks/aed_tablet.h>
#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

inline constexpr Gint aed512Width = 512;
inline constexpr Gint aed512MaxLineWidth = 16;
inline constexpr Gint aed512NtscHeight = 483;
inline constexpr Gint aed512CcirHeight = 512;

void setAedLocatorPromptEchoType(Workstation &workstation, Gint type);
std::unique_ptr<Workstation> openAed512(const Gconn *connection);
std::unique_ptr<Workstation> openAed512Preserving(const Gconn *connection);
std::unique_ptr<Workstation> openAed512WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint height = aed512NtscHeight, std::optional<aed::TabletMapping> tablet = std::nullopt);
}
