#pragma once

#include <gks/character_terminal.h>

namespace gks
{
enum class HpglPaper { A, A4, B, A3 };

constexpr Gipoint hpglRaster(HpglPaper paper)
{
    switch (paper)
    {
    case HpglPaper::A4: return {11041, 7722};
    case HpglPaper::B: return {16641, 10366};
    case HpglPaper::A3: return {16159, 11041};
    default: return {10366, 7963};
    }
}

std::unique_ptr<Workstation> openHpgl(const Gconn *connection);
std::unique_ptr<Workstation> openHpglWithSink(std::unique_ptr<TerminalByteSink> sink,
    HpglPaper paper = HpglPaper::A);
} // namespace gks
