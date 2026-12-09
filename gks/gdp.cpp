#include <gks/gdp.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>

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

Gpoint midpoint(Gpoint a, Gpoint b)
{
    return {static_cast<Gfloat>((static_cast<double>(a.x) + b.x) / 2),
        static_cast<Gfloat>((static_cast<double>(a.y) + b.y) / 2)};
}

double cubicDeviation(Gpoint control, Gpoint near, Gpoint far)
{
    const double x = (2.0 * near.x + far.x) / 3;
    const double y = (2.0 * near.y + far.y) / 3;
    return std::hypot(control.x - x, control.y - y);
}

void appendCubic(std::vector<Gpoint> &points, const std::array<Gpoint, 4> &curve,
    double tolerance, int depth)
{
    if (depth == 16 || std::max(cubicDeviation(curve[1], curve[0], curve[3]),
            cubicDeviation(curve[2], curve[3], curve[0])) <= tolerance)
    {
        points.push_back(curve[3]);
        return;
    }
    const Gpoint first = midpoint(curve[0], curve[1]);
    const Gpoint middle = midpoint(curve[1], curve[2]);
    const Gpoint last = midpoint(curve[2], curve[3]);
    const Gpoint left = midpoint(first, middle);
    const Gpoint right = midpoint(middle, last);
    const Gpoint split = midpoint(left, right);
    appendCubic(points, {curve[0], first, left, split}, tolerance, depth + 1);
    appendCubic(points, {split, right, last, curve[3]}, tolerance, depth + 1);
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

std::optional<gks::GdpPath> gks::interpolatingGdp(Gint identifier, Gint count, const Gpoint *points)
{
    std::vector<Gpoint> knots;
    knots.reserve(count);
    for (Gint index = 0; index < count; ++index)
    {
        const Gpoint point = points[index];
        if (!finitePoint(point))
        {
            return std::nullopt;
        }
        if (knots.empty() || knots.back().x != point.x || knots.back().y != point.y)
        {
            knots.push_back(point);
        }
    }
    const bool closed = identifier == GGDP_CLOSED_CURVE;
    if (closed && knots.size() > 1 && knots.front().x == knots.back().x
        && knots.front().y == knots.back().y)
    {
        knots.pop_back();
    }
    if (knots.size() < (closed ? 3u : 2u))
    {
        return std::nullopt;
    }

    GdpPath path{};
    path.identifier = identifier;
    const std::size_t size = knots.size();
    const std::size_t countSegments = closed ? size : size - 1;
    for (std::size_t index = 0; index < countSegments; ++index)
    {
        const Gpoint start = knots[index];
        const Gpoint end = knots[(index + 1) % size];
        const Gpoint before = !closed && index == 0 ? start : knots[(index + size - 1) % size];
        const Gpoint after = !closed && index + 2 == size ? end : knots[(index + 2) % size];
        const auto control = [](Gpoint anchor, Gpoint first, Gpoint second) {
            return Gpoint{
                static_cast<Gfloat>(anchor.x + (static_cast<double>(second.x) - first.x) / 6),
                static_cast<Gfloat>(anchor.y + (static_cast<double>(second.y) - first.y) / 6)};
        };
        path.cubics.push_back({start, control(start, before, end), control(end, after, start), end});
    }
    return finiteGdp(path) ? std::optional<GdpPath>(std::move(path)) : std::nullopt;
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

std::optional<gks::GdpPath> gks::ringGdp(const Gpoint *points)
{
    const Gpoint outer[]{points[0], points[2]};
    std::optional<GdpPath> path = circleGdp(outer);
    const double inner = std::hypot(static_cast<double>(points[1].x) - points[0].x,
        static_cast<double>(points[1].y) - points[0].y);
    if (!path || !(inner > 0))
    {
        return std::nullopt;
    }
    const double radius = std::hypot(static_cast<double>(path->axisX.x), path->axisX.y);
    if (inner >= radius)
    {
        return std::nullopt;
    }
    path->identifier = GGDP_RING;
    path->innerRadiusRatio = inner / radius;
    return path;
}

std::array<std::vector<Gpoint>, 2> gks::ringContours(const GdpPath &path, double scale)
{
    GdpPath outer = path;
    outer.identifier = GGDP_CIRCLE;
    std::vector<Gpoint> outside = flattenGdp(outer, scale);
    std::vector<Gpoint> inside;
    inside.reserve(outside.size());
    for (const Gpoint &point : outside)
    {
        inside.push_back({
            static_cast<Gfloat>(path.center.x + path.innerRadiusRatio * (point.x - path.center.x)),
            static_cast<Gfloat>(path.center.y + path.innerRadiusRatio * (point.y - path.center.y))});
    }
    return {std::move(outside), std::move(inside)};
}

std::array<std::vector<Gpoint>, 2> gks::ringFillPolygons(const GdpPath &path, double scale)
{
    const std::array<std::vector<Gpoint>, 2> contours = ringContours(path, scale);
    const std::vector<Gpoint> &outside = contours[0];
    const std::vector<Gpoint> &inside = contours[1];
    const std::size_t middle = outside.size() / 2;
    std::array<std::vector<Gpoint>, 2> halves;
    const auto appendHalf = [&](std::vector<Gpoint> &half, std::size_t first, std::size_t last)
    {
        const std::ptrdiff_t begin = static_cast<std::ptrdiff_t>(first);
        const std::ptrdiff_t end = static_cast<std::ptrdiff_t>(last);
        half.assign(outside.begin() + begin, outside.begin() + end + 1);
        half.insert(half.end(), std::make_reverse_iterator(inside.begin() + end + 1),
            std::make_reverse_iterator(inside.begin() + begin));
    };
    appendHalf(halves[0], 0, middle);
    appendHalf(halves[1], middle, outside.size() - 1);
    return halves;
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
    if (!path.cubics.empty())
    {
        return std::all_of(path.cubics.begin(), path.cubics.end(), [](const std::array<Gpoint, 4> &cubic) {
            return std::all_of(cubic.begin(), cubic.end(), finitePoint);
        });
    }
    return finitePoint(path.center) && finitePoint(path.axisX) && finitePoint(path.axisY)
        && finitePoint(path.start) && finitePoint(path.through) && finitePoint(path.end)
        && std::abs(static_cast<double>(path.center.x)) + std::hypot(path.axisX.x, path.axisY.x)
            <= std::numeric_limits<Gfloat>::max()
        && std::abs(static_cast<double>(path.center.y)) + std::hypot(path.axisX.y, path.axisY.y)
            <= std::numeric_limits<Gfloat>::max();
}

bool gks::gdpBoundsWithin(const GdpPath &path, const Glimit &bounds)
{
    const auto inside = [&](Gpoint point) {
        return point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax;
    };
    if (!path.cubics.empty())
    {
        return std::all_of(path.cubics.begin(), path.cubics.end(), [&](const std::array<Gpoint, 4> &cubic) {
            return std::all_of(cubic.begin(), cubic.end(), inside);
        });
    }
    const double rx = std::hypot(static_cast<double>(path.axisX.x), path.axisY.x);
    const double ry = std::hypot(static_cast<double>(path.axisX.y), path.axisY.y);
    return path.center.x - rx >= bounds.xmin && path.center.x + rx <= bounds.xmax
        && path.center.y - ry >= bounds.ymin && path.center.y + ry <= bounds.ymax;
}

std::optional<gks::AxisAlignedGdp> gks::axisAlignedGdp(const GdpPath &path)
{
    if (!path.cubics.empty() || path.identifier == GGDP_RING)
    {
        return std::nullopt;
    }
    const double rx = std::hypot(static_cast<double>(path.axisX.x), path.axisY.x);
    const double ry = std::hypot(static_cast<double>(path.axisX.y), path.axisY.y);
    const double cross = static_cast<double>(path.axisX.x) * path.axisY.y
        - static_cast<double>(path.axisX.y) * path.axisY.x;
    const double covariance = static_cast<double>(path.axisX.x) * path.axisX.y
        + static_cast<double>(path.axisY.x) * path.axisY.y;
    if (!(rx > 0 && ry > 0) || cross == 0
        || std::abs(covariance) > 8 * std::numeric_limits<Gfloat>::epsilon() * rx * ry)
    {
        return std::nullopt;
    }
    return AxisAlignedGdp{rx, ry,
        std::atan2(path.axisX.y / ry, path.axisX.x / rx),
        cross > 0 ? path.sweep : -path.sweep};
}

std::vector<Gpoint> gks::flattenGdp(const GdpPath &path, double scale)
{
    if (path.identifier == GGDP_RING)
    {
        std::array<std::vector<Gpoint>, 2> contours = ringContours(path, scale);
        contours[0].insert(contours[0].end(), contours[1].rbegin(), contours[1].rend());
        return std::move(contours[0]);
    }
    if (!path.cubics.empty())
    {
        std::vector<Gpoint> points{path.cubics.front()[0]};
        for (const std::array<Gpoint, 4> &cubic : path.cubics)
        {
            appendCubic(points, cubic, 0.25 / scale, 0);
        }
        return points;
    }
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
