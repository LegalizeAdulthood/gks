#pragma once

#include <gks/workstation.h>

namespace gks
{
namespace aed
{
struct TabletMapping
{
    unsigned int xOrigin;
    unsigned int yOrigin;
    unsigned int xScale;
    unsigned int yScale;
};
}

class TerminalByteSink;

inline constexpr Gint aed512Width = 512;
inline constexpr Gint aed512MaxLineWidth = 16;
inline constexpr Gint aed512NtscHeight = 483;
inline constexpr Gint aed512CcirHeight = 512;

std::unique_ptr<Workstation> openAed512(const Gconn *connection);
std::unique_ptr<Workstation> openAed512WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint height = aed512NtscHeight, std::optional<aed::TabletMapping> tablet = std::nullopt);
}
