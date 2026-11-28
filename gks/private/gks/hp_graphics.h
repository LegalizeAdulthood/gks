#pragma once

#include <string_view>

namespace gks::hp
{
inline constexpr std::string_view showGraphics = "\x1b*dC";
inline constexpr std::string_view hideGraphics = "\x1b*dD";
inline constexpr std::string_view clearGraphics = "\x1b*dA";
}
