#pragma once

#include <gks/workstation.h>

#include <array>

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

inline constexpr std::array<Gcobundl, 256> aed512Palette{{
    {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
    {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
}};

Gcobundl realizeAed512Color(const Gcobundl &color);
std::unique_ptr<Workstation> openAed512(const Gconn *connection);
std::unique_ptr<Workstation> openAed512WithSink(std::unique_ptr<TerminalByteSink> sink,
    Gint height = aed512NtscHeight, std::optional<aed::TabletMapping> tablet = std::nullopt);
}
