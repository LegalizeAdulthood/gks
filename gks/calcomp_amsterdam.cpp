#include <gks/calcomp_amsterdam.h>

#include <array>

gks::CalcompDrumAmsterdamAdapter::CalcompDrumAmsterdamAdapter(CalcompDrumDigitalIo &io,
    CalcompDrumTiming timing) : io(io), timing(timing)
{
}

bool gks::CalcompDrumAmsterdamAdapter::send(CalcompDrumCommand command)
{
    constexpr unsigned char right = 1, left = 2, up = 4, down = 8, penUp = 16, penDown = 32;
    constexpr std::array<unsigned char, 10> signals{
        left | up, left, left | down, up, down, right | up, right, right | down, penUp, penDown};
    const std::size_t index = static_cast<std::size_t>(command);
    if (failed || index >= signals.size())
    {
        return false;
    }
    const bool pen = command == CalcompDrumCommand::PenUp || command == CalcompDrumCommand::PenDown;
    if (io.setOutputs(signals[index]) && io.wait(timing.pulse)
        && idle() && io.wait(timing.stepPeriod - timing.pulse)
        && (!pen || io.wait(timing.penSettling)))
    {
        return true;
    }

    // A relative move may already have taken effect, so preserve no position
    // assumptions after an error and require the caller to establish origin.
    failed = true;
    idle();
    return false;
}

bool gks::CalcompDrumAmsterdamAdapter::idle()
{
    return io.setOutputs(0);
}
