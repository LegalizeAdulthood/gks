#pragma once

#include <gks/character_terminal.h>

#include <array>

namespace gks
{
inline constexpr std::array<Gcobundl, 8> calcomp81Colors{{
    {1, 1, 1}, {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
    {1, 1, 0}, {0, 1, 1}, {1, 0, 1}
}};

Gcobundl realizeCalcomp81Ink(const Gcobundl &color);

inline constexpr Gint calcomp81NibUnits = 3;
inline constexpr Gint calcomp81MaxWidth = 8;

enum class Calcomp81Media { SheetA4, SheetA3, RollA4, RollA3, RollViewport };

constexpr Gipoint calcomp81Grid(Calcomp81Media media)
{
    return {media == Calcomp81Media::SheetA4 || media == Calcomp81Media::RollA4 ? 1901 : 3381,
        2801};
}

std::unique_ptr<Workstation> openCalcomp81(const Gconn *connection);
std::unique_ptr<Workstation> openCalcomp81WithSink(std::unique_ptr<TerminalByteSink> sink,
    Calcomp81Media media = Calcomp81Media::SheetA4, bool framed = false, bool fonts = false);
}
