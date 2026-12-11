#pragma once

#include <gks/workstation.h>

#include <array>

struct GLFWwindow;

namespace gks
{
inline constexpr Gint openGlWidth = 640;
inline constexpr Gint openGlHeight = 480;

inline constexpr Gint openGlColorCount = 256;
inline constexpr std::array<Gcobundl, 8> openGlColors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
}};

std::unique_ptr<Workstation> openGl(const Gconn *connection);
GLFWwindow *openGlWindow(const Workstation &workstation);
std::optional<std::array<unsigned char, 4>> openGlPixel(const Workstation &workstation,
    Gipoint position);
}
