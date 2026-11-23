#pragma once

#include <gks/polyline.h>

namespace gks
{
inline constexpr Gfloat nominalMarkerRadius = 3.0f;
inline constexpr Gfloat maxMarkerRadius = 192.0f;

void forEachMarkerStroke(const Gpoint &center, Gint type, Gfloat radius,
    const PolylineVisitor &visit);
}
