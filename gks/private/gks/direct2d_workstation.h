#pragma once

#include <gks/win32_window.h>
#include <gks/workstation.h>

#include <d2d1.h>
#include <array>
#include <cstdint>

namespace gks
{
inline constexpr Gint direct2dWidth = 640;
inline constexpr Gint direct2dHeight = 480;
inline constexpr Gint direct2dMaxLineWidth = 1024;
inline constexpr Gint direct2dColorCount = 256;
inline constexpr std::array<Gcobundl, 8> direct2dColors{{
    {0, 0, 0}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0},
    {0, 0, 1}, {0, 1, 1}, {1, 0, 1}, {1, 1, 0}
}};

std::unique_ptr<Workstation> openDirect2d(const Gconn *connection);

using Direct2dTargetGate = HRESULT (*)(HWND window, D2D1_RENDER_TARGET_TYPE type, void *context);
std::unique_ptr<Workstation> openDirect2dWithGateForTest(const Gconn *connection,
    Direct2dTargetGate gate, void *context);
bool drawDirect2dNative(Workstation &workstation, const Gdirect2ddrawing &drawing);
Gwin32window direct2dWindow(const Workstation &workstation);
bool setDirect2dRedraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration);
void setDirect2dDisplayScale(Workstation &workstation, double scale);
void notifyDirect2dRegeneration(const Workstation &workstation);
bool direct2dNeedsRecovery(const Workstation &workstation);
void loseDirect2dTargetForTest(Workstation &workstation);
std::optional<std::uint32_t> direct2dPixelForTest(const Workstation &workstation, Gint x, Gint y);
}
