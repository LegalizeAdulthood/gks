#pragma once

#include <gks/text.h>

#include <functional>
#include <memory>
#include <vector>

namespace gks
{
struct FillFacilities
{
    Gint interiors;
    const Gflinter *styles;
    Gintlist hatches;
    Gint bundles;
};

struct FillArea
{
    std::vector<Gpoint> points;
    std::optional<Glimit> clip;
    Gflinter interior;
    Gint styleIndex;
    Gint colorIndex;
};

class Workstation
{
public:
    virtual ~Workstation() = default;
    virtual void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex) {}
    // Return false to request the shared vector rendering for this marker.
    virtual bool drawMarker([[maybe_unused]] const Gpoint &center,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] const Glimit *clip,
        [[maybe_unused]] Gint type, [[maybe_unused]] Gfloat size,
        [[maybe_unused]] Gint colorIndex, [[maybe_unused]] Gfloat deviceRadius) { return false; }
    virtual void fillArea([[maybe_unused]] const FillArea &area,
        [[maybe_unused]] const Gtran &transform) {}
    virtual void drawText([[maybe_unused]] const Text &text,
        [[maybe_unused]] const Gtran &transform) {}
    virtual bool textExtent([[maybe_unused]] const Text &text,
        [[maybe_unused]] const Gtran &transform, [[maybe_unused]] Gextent &extent) const
    {
        return false;
    }
    virtual void setColor([[maybe_unused]] Gint index,
        [[maybe_unused]] const Gcobundl &color) {}
    virtual bool clear(Gclrflag flag) { return true; }
    // Report the new client size when a backing surface was resized.
    virtual bool prepareRegeneration([[maybe_unused]] Gipoint &newSize) { return true; }
    virtual bool update() { return true; }
    virtual bool close() { return true; }
};

// A null result means the backend could not open the connection.
using WorkstationFactory = std::function<std::unique_ptr<Workstation>(const Gconn *connection)>;

void setWorkstationFactoryForTest(WorkstationFactory factory);
}
