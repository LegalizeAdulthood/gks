#include <gks/contour_fill.h>

#include <tesselator.h>

#include <array>
#include <limits>
#include <memory>

GError gks::tessellateContours(const std::vector<std::vector<Gpoint>> &contours,
    bool evenOdd, const PolylineVisitor &triangle)
{
    const std::unique_ptr<TESStesselator, decltype(&tessDeleteTess)> tess(tessNewTess(nullptr), tessDeleteTess);
    if (!tess)
    {
        return GERROR_GKS_STORAGE_OVERFLOW;
    }
    bool any = false;
    for (const std::vector<Gpoint> &contour : contours)
    {
        if (contour.size() < 3)
        {
            continue;
        }
        if (contour.size() > std::numeric_limits<int>::max())
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        std::vector<std::array<TESSreal, 2>> points;
        points.reserve(contour.size());
        for (Gpoint point : contour)
        {
            points.push_back({static_cast<TESSreal>(point.x), static_cast<TESSreal>(point.y)});
        }
        tessAddContour(tess.get(), 2, points.data(), sizeof(points.front()), static_cast<int>(points.size()));
        any = true;
    }
    if (!any)
    {
        return GERROR_NONE;
    }
    if (!tessTesselate(tess.get(), evenOdd ? TESS_WINDING_ODD : TESS_WINDING_NONZERO,
            TESS_POLYGONS, 3, 2, nullptr))
    {
        return GERROR_INVALID_ITEM_CONTENT_DATA;
    }
    const TESSreal *vertices = tessGetVertices(tess.get());
    const TESSindex *elements = tessGetElements(tess.get());
    for (int i = 0; i < tessGetElementCount(tess.get()); ++i)
    {
        std::vector<Gpoint> points;
        points.reserve(3);
        for (int edge = 0; edge < 3; ++edge)
        {
            const TESSindex index = elements[3 * i + edge];
            if (index != TESS_UNDEF)
            {
                points.push_back({vertices[2 * index], vertices[2 * index + 1]});
            }
        }
        if (points.size() == 3)
        {
            triangle(points);
        }
    }
    return GERROR_NONE;
}
