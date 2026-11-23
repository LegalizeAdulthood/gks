#pragma once

#include <gks/workstation.h>

namespace gks
{
inline constexpr Gint x11Width = 640;
inline constexpr Gint x11Height = 480;

struct X11FillFacilities
{
    Gint interiors;
    const Gflinter *styles;
    Gintlist hatches;
    Gint bundles;
};

X11FillFacilities x11FillFacilities();
Gtxfac x11TextFacilities();
std::unique_ptr<Workstation> openX11(const Gconn *connection);
}
