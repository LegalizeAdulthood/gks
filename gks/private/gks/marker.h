#pragma once

#include <gks/polyline.h>

namespace gks
{
inline constexpr Gfloat nominalMarkerRadius = 3.0f;
inline constexpr Gfloat maxMarkerRadius = 192.0f;

struct MarkerPixelClip
{
    double left;
    double right;
    double top;
    double bottom;

    bool intersects(double x, double y, double radius) const;
};

// Return inclusive pixel bounds with the origin at the top left.
MarkerPixelClip markerPixelClip(const Gtran &transform, const Glimit *clip,
    Gfloat scale, int width, int height);

void forEachMarkerStroke(const Gpoint &center, Gint type, Gfloat radius,
    const PolylineVisitor &visit, const Gpoint &up = {0, 1});
}
