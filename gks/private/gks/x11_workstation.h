#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint x11Width = 640;
inline constexpr Gint x11Height = 480;
inline constexpr Gint x11MaxLineWidth = 1024;

FillFacilities x11FillFacilities();
Gint x11PredefinedPatterns();
void x11PredefinedPattern(Gint index, Gint buffSize, Gptbundl &value);
Gtxfac x11TextFacilities();
std::unique_ptr<Workstation> openX11(const Gconn *connection);
std::unique_ptr<Workstation> openX11Dials(const Gconn *connection);
Gx11handles x11Handles(const Workstation &workstation);
bool drawX11Native(Workstation &workstation, const Gx11drawing &drawing);
bool setX11Redraw(Workstation &workstation, Gint wsId, const Gdisplayredraw &registration);
void notifyX11Regeneration(const Workstation &workstation);
void setX11DisplayScale(Workstation &workstation, double scale);
unsigned x11GcChangesForTest(const Workstation &workstation);
}
