#pragma once

#include <gks/calcomp_provider.h>
#include <gks/character_terminal.h>

#include <chrono>
#include <optional>
#include <vector>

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

struct CalcompDrumTiming
{
    std::chrono::microseconds pulse;
    std::chrono::microseconds stepPeriod;
    std::chrono::microseconds penSettling;
};

inline constexpr CalcompDrumTiming calcomp565AmsterdamTiming{
    std::chrono::milliseconds{1}, std::chrono::milliseconds{4}, std::chrono::milliseconds{100}};

struct CalcompDrumModel
{
    Gint number;
    Gipoint travel;
    Gint stepMicrometers;
    Gint maxStepsPerSecond;
    CalcompDrumTiming timing;

    constexpr Gipoint raster() const { return {travel.x + 1, travel.y + 1}; }

    Gpoint meters() const;
};

inline constexpr Gint calcompDrumMaximumWidth = 8;

// Match the Amsterdam pulse and pen settling times at each model's maximum
// step rate. Round the period up so a 300 Hz profile never exceeds 300 Hz.
constexpr CalcompDrumTiming calcompDrumTiming(Gint stepsPerSecond)
{
    return {calcomp565AmsterdamTiming.pulse,
        std::chrono::microseconds{(1000000 + stepsPerSecond - 1) / stepsPerSecond},
        calcomp565AmsterdamTiming.penSettling};
}

constexpr CalcompDrumModel makeCalcompDrumModel(Gint number, Gint widthMicrometers,
    Gint stepMicrometers, Gint maxStepsPerSecond)
{
    constexpr Gint rollMicrometers = 36576000;
    return {number, {widthMicrometers / stepMicrometers, rollMicrometers / stepMicrometers},
        stepMicrometers, maxStepsPerSecond, calcompDrumTiming(maxStepsPerSecond)};
}

inline constexpr Gint calcompDrumWideDrawingMicrometers = 749300;
inline constexpr Gint calcompDrumNarrowDrawingMicrometers = 279400;

inline constexpr CalcompDrumModel calcomp565Amsterdam = makeCalcompDrumModel(
    565, calcompDrumNarrowDrawingMicrometers, 100, 250);
inline constexpr CalcompDrumModel calcomp563Standard = makeCalcompDrumModel(
    563, calcompDrumWideDrawingMicrometers, 254, 200);
inline constexpr CalcompDrumModel calcomp564Standard = makeCalcompDrumModel(
    564, calcompDrumWideDrawingMicrometers, 127, 300);
inline constexpr CalcompDrumModel calcomp566Standard = makeCalcompDrumModel(
    566, calcompDrumNarrowDrawingMicrometers, 127, 300);

std::unique_ptr<TerminalByteSink> openCalcompProviderStream(std::string_view library,
    const char *address, const CalcompDrumModel &model);
std::unique_ptr<Workstation> openCalcompDrum(const Gconn *connection, CalcompDrumModel model);
std::unique_ptr<Workstation> openCalcompDrumWithSink(std::unique_ptr<TerminalByteSink> sink,
    CalcompDrumModel model);

class CalcompDrumDigitalIo
{
public:
    virtual ~CalcompDrumDigitalIo() = default;
    virtual bool setOutputs(unsigned char mask) = 0;
    virtual bool wait(std::chrono::microseconds duration) = 0;
};

std::unique_ptr<Workstation> openCalcompDrumWithIo(std::unique_ptr<CalcompDrumDigitalIo> io,
    CalcompDrumModel model);

class CalcompDrumAmsterdamAdapter : public CalcompDrumCommandSink
{
public:
    CalcompDrumAmsterdamAdapter(CalcompDrumDigitalIo &io, CalcompDrumTiming timing);
    bool send(CalcompDrumCommand command) override;

private:
    CalcompDrumDigitalIo &io;
    CalcompDrumTiming timing;
    bool failed = false;
};

class CalcompDrumPath
{
public:
    bool draw(const std::vector<Gpoint> &points, const Glimit &bounds,
        CalcompDrumCommandSink &sink);
    bool raisePen(CalcompDrumCommandSink &sink);
    bool dab(Gpoint point, const Glimit &bounds, CalcompDrumCommandSink &sink);

private:
    bool drawClippedPath(const std::vector<Gpoint> &points, CalcompDrumCommandSink &sink);
    bool setPen(bool lowered, CalcompDrumCommandSink &sink);
    bool moveTo(Gipoint target, CalcompDrumCommandSink &sink);

    Gipoint position{0, 0};
    std::optional<bool> penLowered;
};
}
