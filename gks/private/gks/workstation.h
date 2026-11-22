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
    virtual void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint colorIndex) {}
};

// A null result means the backend could not open the connection.
using WorkstationFactory = std::function<std::unique_ptr<Workstation>(const Gconn *connection)>;

void setWorkstationFactoryForTest(WorkstationFactory factory);
}
