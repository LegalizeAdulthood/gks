#pragma once

#include <gks/gks.h>

#include <functional>
#include <initializer_list>
#include <vector>

namespace gks
{
using PolylineVisitor = std::function<void(const std::vector<Gpoint> &points)>;

void forEachClippedPolyline(const std::vector<Gpoint> &points, const Glimit &clip,
    const PolylineVisitor &visit);

std::initializer_list<Gint> lineDashPattern(Gint lineType);

// Split a device polyline into visible runs for the standard GKS line types.
void forEachDashedPolyline(const std::vector<Gpoint> &points, Gint lineType,
    const PolylineVisitor &visit, Gfloat dashScale = 1, double dashOffset = 0);

// Split runs using alternating drawn and skipped lengths, starting with drawn.
void forEachDashedPolyline(const std::vector<Gpoint> &points, const Gint *pattern,
    std::size_t count, const PolylineVisitor &visit, Gfloat dashScale, double dashOffset);

std::vector<Gpoint> clipFillContour(const std::vector<Gpoint> &points, const Glimit &clip);

Gfloat workstationScale(const Gtran &transform);
Gpoint mapWorkstationPoint(const Gpoint &point, const Gtran &transform, Gfloat scale);

// Scan a polygon at device-row spacing. Visitors receive NDC spans.
void forEachFillSpan(const std::vector<Gpoint> &contour, const Gtran &transform,
    const Glimit *clip, const PolylineVisitor &visit, Gint rowSpacing = 1);

// Simulate the GLI hatch families with clipped NDC vectors.
void forEachGliHatchSpan(const std::vector<Gpoint> &contour, const Glimit &window,
    const Glimit *clip, Gint styleIndex, const PolylineVisitor &visit);

// Clip against the workstation window and map each path into its viewport.
void forEachDevicePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
    const PolylineVisitor &visit);
}
