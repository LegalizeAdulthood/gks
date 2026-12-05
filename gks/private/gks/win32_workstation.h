#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint win32Width = 640;
inline constexpr Gint win32Height = 480;
inline constexpr Gint win32MaxLineWidth = 1024;

FillFacilities win32FillFacilities();
Gint win32PredefinedPatterns();
void win32PredefinedPattern(Gint index, Gint buffSize, Gptbundl &value);
Gtxfac win32TextFacilities();
std::unique_ptr<Workstation> openWin32(const Gconn *connection);
Gwin32window win32Window(const Workstation &workstation);
bool drawWin32Native(Workstation &workstation, const Gwin32drawing &drawing);
bool setWin32Redraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration);
void notifyWin32Regeneration(const Workstation &workstation);
void setWin32DisplayScale(Workstation &workstation, double scale);
unsigned win32PenSelectionsForTest(void *window);
unsigned win32DcChangesForTest(void *window);
unsigned win32BrushSelectionsForTest(void *window);
}
