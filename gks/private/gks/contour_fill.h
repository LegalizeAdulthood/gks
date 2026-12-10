#pragma once

#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/polyline.h>

namespace gks
{
GError tessellateContours(const std::vector<std::vector<Gpoint>> &contours,
    bool evenOdd, const PolylineVisitor &triangle);
}
