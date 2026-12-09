#pragma once

#include <gks/calcomp_provider.h>

#include <chrono>

namespace gks
{
enum class CalcompDrumCommand : GcalcompCommand
{
    NegativeXNegativeY = GKS_CALCOMP_X_NEG_Y_NEG,
    NegativeX = GKS_CALCOMP_X_NEG,
    NegativeXPositiveY = GKS_CALCOMP_X_NEG_Y_POS,
    NegativeY = GKS_CALCOMP_Y_NEG,
    PositiveY = GKS_CALCOMP_Y_POS,
    PositiveXNegativeY = GKS_CALCOMP_X_POS_Y_NEG,
    PositiveX = GKS_CALCOMP_X_POS,
    PositiveXPositiveY = GKS_CALCOMP_X_POS_Y_POS,
    PenUp = GKS_CALCOMP_PEN_UP,
    PenDown = GKS_CALCOMP_PEN_DOWN
};

struct CalcompDrumTiming
{
    std::chrono::microseconds pulse;
    std::chrono::microseconds stepPeriod;
    std::chrono::microseconds penSettling;
};

inline constexpr CalcompDrumTiming calcomp565AmsterdamTiming{
    std::chrono::milliseconds{1}, std::chrono::milliseconds{4}, std::chrono::milliseconds{100}};

// Match the Amsterdam pulse and pen settling times at each model's maximum
// step rate. Round the period up so a 300 Hz profile never exceeds 300 Hz.
constexpr CalcompDrumTiming calcompDrumTiming(int32_t stepsPerSecond)
{
    return {calcomp565AmsterdamTiming.pulse,
        std::chrono::microseconds{(1000000 + stepsPerSecond - 1) / stepsPerSecond},
        calcomp565AmsterdamTiming.penSettling};
}

class CalcompDrumDigitalIo
{
public:
    virtual ~CalcompDrumDigitalIo() = default;
    virtual bool setOutputs(unsigned char mask) = 0;
    virtual bool wait(std::chrono::microseconds duration) = 0;
};

class CalcompDrumAmsterdamAdapter
{
public:
    CalcompDrumAmsterdamAdapter(CalcompDrumDigitalIo &io, CalcompDrumTiming timing);
    bool send(CalcompDrumCommand command);
    bool idle();

private:
    CalcompDrumDigitalIo &io;
    CalcompDrumTiming timing;
    bool failed = false;
};
}
