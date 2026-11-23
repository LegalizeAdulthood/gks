#pragma once

#include <gks/gks.h>

#include <functional>
#include <vector>

namespace gks
{
using PolylineVisitor = std::function<void(const std::vector<Gpoint> &points)>;

void forEachClippedPolyline(const std::vector<Gpoint> &points, const Glimit &clip,
    const PolylineVisitor &visit);
}
