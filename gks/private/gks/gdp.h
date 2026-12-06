#pragma once

#include <gks/gks.h>

#include <optional>
#include <vector>

namespace gks
{
struct GdpPath
{
    Gint identifier;
    Gpoint center;
    Gpoint axisX;
    Gpoint axisY;
    Gpoint start;
    Gpoint through;
    Gpoint end;
    double throughAngle;
    double sweep;
};

std::optional<GdpPath> ellipseGdp(const Gpoint *points);
std::optional<GdpPath> circleGdp(const Gpoint *points);
std::optional<GdpPath> circularGdp(Gint identifier, const Gpoint *points);
bool finiteGdp(const GdpPath &path);
std::vector<Gpoint> flattenGdp(const GdpPath &path, double scale);
}
