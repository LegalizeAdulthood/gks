#pragma once

#include <gks/gks.h>

#include <functional>
#include <memory>

namespace gks
{
class Workstation
{
public:
    virtual ~Workstation() = default;
};

// A null result means the backend could not open the connection.
using WorkstationFactory = std::function<std::unique_ptr<Workstation>(const Gconn *)>;

void setWorkstationFactoryForTest(WorkstationFactory factory);
}
