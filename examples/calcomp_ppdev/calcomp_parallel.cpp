#include <calcomp_parallel.h>

#include <algorithm>
#include <utility>

namespace calcomp_sample
{
ParallelPlotter::ParallelPlotter(std::unique_ptr<ParallelPort> port, gks::CalcompDrumTiming timing)
    : port(std::move(port)), adapter(*this, timing)
{
}

std::unique_ptr<ParallelPlotter> ParallelPlotter::open(std::unique_ptr<ParallelPort> port,
    const GcalcompDeviceV1 &device, const char *address)
{
    if (!port || !address || !*address || !device.max_steps_per_second)
    {
        return nullptr;
    }

    const int32_t rate = std::min(device.max_steps_per_second, 250u);
    std::unique_ptr<ParallelPlotter> plotter(
        new ParallelPlotter(std::move(port), gks::calcompDrumTiming(rate)));
    if (!plotter->port->claim(address))
    {
        return nullptr;
    }
    plotter->claimed = true;
    if (!plotter->adapter.idle() || !plotter->port->dataForward())
    {
        return nullptr;
    }
    return plotter;
}

ParallelPlotter::~ParallelPlotter()
{
    stop();
}

int32_t ParallelPlotter::submit(const GcalcompCommand *commands, uint32_t count, uint32_t &completed)
{
    completed = 0;
    if (!claimed)
    {
        return GKS_CALCOMP_ERROR;
    }
    for (; completed < count; ++completed)
    {
        if (!adapter.send(static_cast<gks::CalcompDrumCommand>(commands[completed])))
        {
            stop();
            return GKS_CALCOMP_ERROR;
        }
    }
    return GKS_CALCOMP_OK;
}

bool ParallelPlotter::setOutputs(unsigned char mask)
{
    return port->write(mask);
}

bool ParallelPlotter::wait(std::chrono::microseconds time)
{
    return port->wait(time);
}

void ParallelPlotter::stop()
{
    if (claimed)
    {
        adapter.idle();
        port->release();
        claimed = false;
    }
}
}
