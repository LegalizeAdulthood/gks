#pragma once

#include <gks/gks.h>

#include <functional>
#include <memory>
#include <vector>

namespace gks
{
class Workstation
{
public:
    virtual ~Workstation() = default;
    virtual void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex) {}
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
