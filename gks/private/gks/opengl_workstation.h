#pragma once

#include <gks/workstation.h>

struct GLFWwindow;

namespace gks
{
inline constexpr Gint openGlWidth = 640;
inline constexpr Gint openGlHeight = 480;

std::unique_ptr<Workstation> openGl(const Gconn *connection);
GLFWwindow *openGlWindow(const Workstation &workstation);
}
