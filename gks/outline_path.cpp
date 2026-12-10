#include <gks/outline_path.h>

#include <gks/contour_fill.h>
#include <gks/gdp.h>
#include <gks/workstation.h>

#include <algorithm>
#include <cmath>
#include <ostream>

namespace
{
std::vector<std::vector<Gpoint>> flatten(const gks::OutlineShape &shape, double scale)
{
    std::vector<std::vector<Gpoint>> contours;
    gks::GdpPath path{};
    Gpoint current{};
    const auto finish = [&]() {
        if (!path.cubics.empty())
        {
            contours.push_back(gks::flattenGdp(path, scale));
            path.cubics.clear();
        }
    };
    for (const gks::OutlineCommand &command : shape.commands)
    {
        switch (command.verb)
        {
        case gks::OutlineVerb::Move:
            finish();
            current = command.points[0];
            break;
        case gks::OutlineVerb::Line:
            path.cubics.push_back({current, current, command.points[0], command.points[0]});
            current = command.points[0];
            break;
        case gks::OutlineVerb::Cubic:
            path.cubics.push_back({current, command.points[0], command.points[1], command.points[2]});
            current = command.points[2];
            break;
        }
    }
    finish();
    return contours;
}

void visitOutlineFill(const gks::OutlineShape &shape, const gks::Text &text,
    double scale, const gks::OutlineFillVisitor &visit)
{
    gks::tessellateContours(flatten(shape, scale), shape.evenOdd, [&](const std::vector<Gpoint> &polygon) {
        visit({polygon, text.clip, GSOLID, 1, text.colorIndex});
    });
}
}

void gks::writeOutline(std::ostream &output, const OutlineShape &shape, const OutlineOperators &operators)
{
    bool open = false;
    for (const OutlineCommand &command : shape.commands)
    {
        if (command.verb == OutlineVerb::Move && open)
        {
            output << operators.close << ' ';
        }
        const bool cubic = command.verb == OutlineVerb::Cubic;
        const std::string_view operation = cubic ? operators.cubic
            : command.verb == OutlineVerb::Move ? operators.move : operators.line;
        if (operators.prefix)
        {
            output << operation << ' ';
        }
        const std::size_t count = cubic ? 3 : 1;
        for (std::size_t i = 0; i < count; ++i)
        {
            output << command.points[i].x << ' ' << command.points[i].y << ' ';
        }
        if (!operators.prefix)
        {
            output << operation << '\n';
        }
        open = true;
    }
    if (open)
    {
        output << operators.close;
    }
}

std::optional<Glimit> gks::outlineControlBounds(const OutlineShape &shape)
{
    std::optional<Glimit> bounds;
    for (const OutlineCommand &command : shape.commands)
    {
        const std::size_t count = command.verb == OutlineVerb::Cubic ? 3 : 1;
        for (std::size_t i = 0; i < count; ++i)
        {
            const Gpoint point = command.points[i];
            if (!std::isfinite(point.x) || !std::isfinite(point.y))
            {
                return std::nullopt;
            }
            if (!bounds)
            {
                bounds = Glimit{point.x, point.x, point.y, point.y};
            }
            bounds->xmin = std::min(bounds->xmin, point.x);
            bounds->xmax = std::max(bounds->xmax, point.x);
            bounds->ymin = std::min(bounds->ymin, point.y);
            bounds->ymax = std::max(bounds->ymax, point.y);
        }
    }
    return bounds;
}

void gks::mapOutline(OutlineShape &shape, const OutlinePointMap &map)
{
    for (OutlineCommand &command : shape.commands)
    {
        const std::size_t count = command.verb == OutlineVerb::Cubic ? 3 : 1;
        for (std::size_t i = 0; i < count; ++i)
        {
            command.points[i] = map(command.points[i]);
        }
    }
}

bool gks::forEachOutlineFill(const Text &text, double scale, const OutlineFillVisitor &visit)
{
    return forEachOutlineGlyph(text, [&](const OutlineShape &shape) {
        visitOutlineFill(shape, text, scale, visit);
    });
}

bool gks::drawOutlineText(Workstation &workstation, const Text &text, const Gtran &transform)
{
    return forEachOutlineGlyph(text, [&](const OutlineShape &shape) {
        OutlineOutput *native = dynamic_cast<OutlineOutput *>(&workstation);
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        if (native && native->fillOutline(shape, transform, text.colorIndex, clip))
        {
            return;
        }
        const double scale = std::max(1.0, static_cast<double>(workstationScale(transform)));
        visitOutlineFill(shape, text, scale, [&](const FillArea &area) {
            workstation.fillArea(area, transform);
        });
    });
}
