#pragma once

#include <gks/character_terminal.h>

namespace gks
{
inline constexpr Gint tek4661StepsPerInch = 200;
inline constexpr Gint tek4661NibSteps = 2;
inline constexpr Gint tek4661MaxLineWidth = 8;
inline constexpr Gipoint tek4661Raster{15 * tek4661StepsPerInch + 1, 10 * tek4661StepsPerInch + 1};
inline constexpr Gfloat tek4661MetersPerStep = 0.0254f / tek4661StepsPerInch;

inline constexpr Gcobundl tek4661Inks[]{{1, 1, 1}, {0, 0, 0}};

struct Tek4661Setup
{
    Gint addressGroup = 3;
    bool halfX = false;
    bool halfY = false;
    Gcobundl ink = tek4661Inks[1];
    bool relative = false;
};

std::unique_ptr<Workstation> openTek4661(const Gconn *connection);
std::unique_ptr<Workstation> openTek4661WithSink(std::unique_ptr<TerminalByteSink> sink,
    Tek4661Setup setup = {});
std::unique_ptr<Workstation> openTek4661WithAdapter(std::unique_ptr<TerminalByteSink> adapter,
    Tek4661Setup setup = {});
} // namespace gks
