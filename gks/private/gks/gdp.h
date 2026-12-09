#pragma once

#include <gks/gdp_extensions.h>

#include <array>
#include <optional>
#include <vector>

namespace gks
{
struct GdpStroke
{
    Gint type;
    Gint color;
    Gfloat width;
};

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
    std::vector<std::array<Gpoint, 4>> cubics;
    double innerRadiusRatio = 0;
    Gint boundaryColor = 0;
    Gint intensityCode = 0;
};


struct AxisAlignedGdp
{
    double radiusX;
    double radiusY;
    double start;
    double sweep;
};

std::optional<AxisAlignedGdp> axisAlignedGdp(const GdpPath &path);

std::optional<GdpPath> interpolatingGdp(Gint identifier, Gint count, const Gpoint *points);
std::optional<GdpPath> ellipseGdp(const Gpoint *points);
std::optional<GdpPath> circleGdp(const Gpoint *points);
std::optional<GdpPath> ringGdp(const Gpoint *points);
std::array<std::vector<Gpoint>, 2> ringContours(const GdpPath &path, double scale);
std::array<std::vector<Gpoint>, 2> ringFillPolygons(const GdpPath &path, double scale);
std::optional<GdpPath> circularGdp(Gint identifier, const Gpoint *points);
bool finiteGdp(const GdpPath &path);
bool gdpBoundsWithin(const GdpPath &path, const Glimit &bounds);
std::vector<Gpoint> flattenGdp(const GdpPath &path, double scale);
}
