#pragma once

#include <gks/file_escapes.h>

#include <optional>
#include <vector>

namespace gks
{
std::optional<Glimit> epsPolygonBounds(const std::vector<Gpoint> &path, const Glimit &clip);
std::optional<Glimit> epsStrokeBounds(const std::vector<Gpoint> &path, Gint lineType,
    Gfloat width, const Glimit &clip, Gfilelinecap cap = GFILE_CAP_FLAT);
std::optional<Glimit> epsOutlineBounds(const std::vector<Gpoint> &path, const Glimit &clip);
std::optional<Glimit> epsMarkerBounds(Gpoint center, Gint type, Gfloat radius,
    double radians, const Glimit &clip);
}
