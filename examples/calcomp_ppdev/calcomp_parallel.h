#pragma once

#include <gks/calcomp_amsterdam.h>

#include <memory>

namespace calcomp_sample
{
class ParallelPort
{
public:
    virtual ~ParallelPort() = default;
    virtual bool claim(const char *address) = 0;
    virtual bool dataForward() = 0;
    virtual bool write(unsigned char bits) = 0;
    virtual bool wait(std::chrono::microseconds time) = 0;
    virtual void release() = 0;
};

class ParallelPlotter : private gks::CalcompDrumDigitalIo
{
public:
    static std::unique_ptr<ParallelPlotter> open(std::unique_ptr<ParallelPort> port,
        const GcalcompDeviceV1 &device, const char *address);
    ~ParallelPlotter() override;

    int32_t submit(const GcalcompCommand *commands, uint32_t count, uint32_t &completed);

private:
    ParallelPlotter(std::unique_ptr<ParallelPort> port, gks::CalcompDrumTiming timing);
    bool setOutputs(unsigned char mask) override;
    bool wait(std::chrono::microseconds time) override;
    void stop();

    std::unique_ptr<ParallelPort> port;
    gks::CalcompDrumAmsterdamAdapter adapter;
    bool claimed = false;
};
}
