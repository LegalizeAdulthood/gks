#include <gks/gdp.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
constexpr double fullTurn = 6.28318530717958647692;

double directedAngle(double x, double y, double startX, double startY, double direction)
{
    const double xDot = startX * x + startY * y;
    const double yDot = startX * y - startY * x;
    double angle = std::atan2(yDot * direction, xDot);
    if (angle < 0)
    {
        angle += fullTurn;
    }
    return angle * direction;
}

gks::GdpPath fullConic(Gint identifier, Gpoint center, Gpoint axisX, Gpoint axisY, Gpoint start)
{
    const Gpoint opposite{center.x - axisX.x, center.y - axisX.y};
    return {identifier, center, axisX, axisY, start, opposite, start, fullTurn / 2, fullTurn};
}

bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

void appendArcSpan(std::vector<Gpoint> &points, const gks::GdpPath &path,
    double start, double end, Gpoint endpoint, double maxStep)
{
    const double angle = end - start;
    const int count = static_cast<int>(std::clamp(std::ceil(std::abs(angle) / maxStep), 1.0, 32768.0));
    for (int index = 1; index < count; ++index)
    {
        const double t = start + angle * index / count;
        const double u = std::cos(t);
        const double v = std::sin(t);
        points.push_back({static_cast<Gfloat>(path.center.x + u * path.axisX.x + v * path.axisY.x),
            static_cast<Gfloat>(path.center.y + u * path.axisX.y + v * path.axisY.y)});
    }
    points.push_back(endpoint);
}
}

std::optional<gks::GdpPath> gks::ellipseGdp(const Gpoint *points)
{
    const Gpoint x{points[1].x - points[0].x, points[1].y - points[0].y};
    const Gpoint y{points[2].x - points[0].x, points[2].y - points[0].y};
    const double lengthProduct = std::hypot(static_cast<double>(x.x), x.y)
        * std::hypot(static_cast<double>(y.x), y.y);
    const double dot = static_cast<double>(x.x) * y.x + static_cast<double>(x.y) * y.y;
    if (!(lengthProduct > 0) || std::abs(dot) > 8 * std::numeric_limits<Gfloat>::epsilon() * lengthProduct)
    {
        return std::nullopt;
    }
    const GdpPath path = fullConic(GGDP_ELLIPSE, points[0], x, y, points[1]);
    return finiteGdp(path) ? std::optional<GdpPath>(path) : std::nullopt;
}

std::optional<gks::GdpPath> gks::circleGdp(const Gpoint *points)
{
    const Gpoint axis{points[1].x - points[0].x, points[1].y - points[0].y};
    const GdpPath path = fullConic(GGDP_CIRCLE, points[0], axis, {-axis.y, axis.x}, points[1]);
    return (axis.x || axis.y) && finiteGdp(path) ? std::optional<GdpPath>(path) : std::nullopt;
}

std::optional<gks::GdpPath> gks::circularGdp(Gint identifier, const Gpoint *points)
{
    const double bx = static_cast<double>(points[1].x) - points[0].x;
    const double by = static_cast<double>(points[1].y) - points[0].y;
    const double cx = static_cast<double>(points[2].x) - points[0].x;
    const double cy = static_cast<double>(points[2].y) - points[0].y;
    const double ab = bx * bx + by * by;
    const double ac = cx * cx + cy * cy;
    const double cross = bx * cy - by * cx;
    if (!std::isfinite(cross) || std::abs(cross)
        <= 32 * std::numeric_limits<double>::epsilon() * std::max(ab, ac))
    {
        return std::nullopt;
    }
    const double x = (ab * cy - ac * by) / (2 * cross);
    const double y = (ac * bx - ab * cx) / (2 * cross);
    const double direction = cross > 0 ? 1 : -1;
    const GdpPath path{identifier,
        {static_cast<Gfloat>(points[0].x + x), static_cast<Gfloat>(points[0].y + y)},
        {static_cast<Gfloat>(-x), static_cast<Gfloat>(-y)},
        {static_cast<Gfloat>(y), static_cast<Gfloat>(-x)},
        points[0], points[1], points[2],
        directedAngle(bx - x, by - y, -x, -y, direction),
        directedAngle(cx - x, cy - y, -x, -y, direction)};
    return finiteGdp(path) ? std::optional<GdpPath>(path) : std::nullopt;
}

bool gks::finiteGdp(const GdpPath &path)
{
    return finitePoint(path.center) && finitePoint(path.axisX) && finitePoint(path.axisY)
        && finitePoint(path.start) && finitePoint(path.through) && finitePoint(path.end)
        && std::abs(static_cast<double>(path.center.x)) + std::hypot(path.axisX.x, path.axisY.x)
            <= std::numeric_limits<Gfloat>::max()
        && std::abs(static_cast<double>(path.center.y)) + std::hypot(path.axisX.y, path.axisY.y)
            <= std::numeric_limits<Gfloat>::max();
}

std::vector<Gpoint> gks::flattenGdp(const GdpPath &path, double scale)
{
    const double radius = std::hypot(path.axisX.x, path.axisX.y)
        + std::hypot(path.axisY.x, path.axisY.y);
    // The interpolation error for a parametric conic is at most r * step^2 / 8.
    const double maxStep = std::min(fullTurn / 16, std::sqrt(2 / (radius * scale)));
    std::vector<Gpoint> points{path.start};
    appendArcSpan(points, path, 0, path.throughAngle, path.through, maxStep);
    appendArcSpan(points, path, path.throughAngle, path.sweep, path.end, maxStep);
    if (path.identifier == GGDP_SECTOR)
    {
        points.push_back(path.center);
    }
    return points;
}
