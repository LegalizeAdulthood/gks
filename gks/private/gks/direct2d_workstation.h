#pragma once

#include <gks/win32_window.h>
#include <gks/workstation.h>

#include <d2d1.h>
#include <cstdint>

namespace gks
{
inline constexpr Gint direct2dWidth = 640;
inline constexpr Gint direct2dHeight = 480;

std::unique_ptr<Workstation> openDirect2d(const Gconn *connection);

using Direct2dTargetGate = HRESULT (*)(HWND window, D2D1_RENDER_TARGET_TYPE type, void *context);
std::unique_ptr<Workstation> openDirect2dWithGateForTest(const Gconn *connection,
    Direct2dTargetGate gate, void *context);
std::optional<std::uint32_t> direct2dPixelForTest(const Workstation &workstation, Gint x, Gint y);
}
