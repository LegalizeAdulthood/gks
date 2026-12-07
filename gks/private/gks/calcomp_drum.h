#pragma once

#include <gks/gks.h>

#include <optional>
#include <vector>

namespace gks
{
enum class CalcompDrumCommand : unsigned char
{
    NegativeXNegativeY,
    NegativeX,
    NegativeXPositiveY,
    NegativeY,
    PositiveY,
    PositiveXNegativeY,
    PositiveX,
    PositiveXPositiveY,
    PenUp,
    PenDown
};

class CalcompDrumCommandSink
{
public:
    virtual ~CalcompDrumCommandSink() = default;
    virtual bool send(CalcompDrumCommand command) = 0;
};

inline bool sendCalcompDrumStep(Gipoint delta, CalcompDrumCommandSink &sink)
{
    if (delta.x < -1 || delta.x > 1 || delta.y < -1 || delta.y > 1)
    {
        return false;
    }

    using Command = CalcompDrumCommand;
    // The adapter assigns electrical signals to these logical directions.
    constexpr std::optional<Command> steps[3][3]{
        {Command::NegativeXNegativeY, Command::NegativeX, Command::NegativeXPositiveY},
        {Command::NegativeY, std::nullopt, Command::PositiveY},
        {Command::PositiveXNegativeY, Command::PositiveX, Command::PositiveXPositiveY}
    };
    const std::optional<Command> command = steps[delta.x + 1][delta.y + 1];
    return !command || sink.send(*command);
}

inline bool sendCalcompDrumPen(bool lowered, CalcompDrumCommandSink &sink)
{
    return sink.send(lowered ? CalcompDrumCommand::PenDown : CalcompDrumCommand::PenUp);
}

class CalcompDrumPath
{
public:
    bool draw(const std::vector<Gpoint> &points, const Glimit &bounds,
        CalcompDrumCommandSink &sink);
    bool raisePen(CalcompDrumCommandSink &sink);

private:
    bool drawClippedPath(const std::vector<Gpoint> &points, CalcompDrumCommandSink &sink);
    bool setPen(bool lowered, CalcompDrumCommandSink &sink);
    bool moveTo(Gipoint target, CalcompDrumCommandSink &sink);

    Gipoint position{0, 0};
    std::optional<bool> penLowered;
};
}
