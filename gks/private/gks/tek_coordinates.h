#pragma once

#include <string>

namespace gks
{
inline void appendTekCoordinate(int x, int y, bool enhanced, bool escapeDel, std::string &output)
{
    const int coarseX = enhanced ? x >> 2 : x;
    const int coarseY = enhanced ? y >> 2 : y;
    output.push_back(static_cast<char>(0x20 | (coarseY >> 5)));
    if (enhanced)
    {
        // Extra precedes Low Y and holds the two least significant bits of each axis.
        output.push_back(static_cast<char>(0x60 | ((y & 3) << 2) | (x & 3)));
    }
    const char lowY = static_cast<char>(0x60 | (coarseY & 0x1f));
    if (escapeDel && lowY == '\x7f')
    {
        output.append("\x1b?");
    }
    else
    {
        output.push_back(lowY);
    }
    output.push_back(static_cast<char>(0x20 | (coarseX >> 5)));
    output.push_back(static_cast<char>(0x40 | (coarseX & 0x1f)));
}
} // namespace gks
