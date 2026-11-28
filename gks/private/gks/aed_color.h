#pragma once

#include <gks/gks.h>

#include <array>

namespace gks
{
inline constexpr std::array<Gcobundl, 256> aedPalette{{
    {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0},
    {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}
}};

Gcobundl realizeAedColor(const Gcobundl &color);
}
