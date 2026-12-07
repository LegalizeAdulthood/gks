#include <gks/calcomp_drum.h>

#include <gtest/gtest.h>

#include <array>
#include <vector>

namespace gks
{
void PrintTo(CalcompDrumCommand command, std::ostream *output)
{
    constexpr std::array<const char *, 10> names{
        "-X -Y", "-X", "-X +Y", "-Y", "+Y", "+X -Y", "+X", "+X +Y", "Pen up", "Pen down"
    };
    *output << names.at(static_cast<std::size_t>(command));
}
}

namespace
{
using gks::CalcompDrumCommand;

class RecordingDrumCommands : public gks::CalcompDrumCommandSink
{
public:
    std::vector<CalcompDrumCommand> commands;

    bool send(CalcompDrumCommand command) override
    {
        commands.push_back(command);
        return true;
    }
};

struct DrumStep
{
    Gipoint delta;
    CalcompDrumCommand expected;
};

class TestCalcompDrumStep : public testing::TestWithParam<DrumStep> {};

TEST_P(TestCalcompDrumStep, emitsASingleMovementCommand)
{
    RecordingDrumCommands adapter;
    const DrumStep step = GetParam();

    const bool written = gks::sendCalcompDrumStep(step.delta, adapter);

    EXPECT_TRUE(written);
    EXPECT_EQ((std::vector<CalcompDrumCommand>{step.expected}), adapter.commands);
}

INSTANTIATE_TEST_SUITE_P(Directions, TestCalcompDrumStep, testing::Values(
    DrumStep{{-1, -1}, CalcompDrumCommand::NegativeXNegativeY},
    DrumStep{{-1, 0}, CalcompDrumCommand::NegativeX},
    DrumStep{{-1, 1}, CalcompDrumCommand::NegativeXPositiveY},
    DrumStep{{0, -1}, CalcompDrumCommand::NegativeY},
    DrumStep{{0, 1}, CalcompDrumCommand::PositiveY},
    DrumStep{{1, -1}, CalcompDrumCommand::PositiveXNegativeY},
    DrumStep{{1, 0}, CalcompDrumCommand::PositiveX},
    DrumStep{{1, 1}, CalcompDrumCommand::PositiveXPositiveY}));

TEST(TestCalcompDrumStepLimits, rejectsDeltasLargerThanOneStep)
{
    RecordingDrumCommands adapter;

    const bool written = gks::sendCalcompDrumStep({2, 0}, adapter);

    EXPECT_FALSE(written);
    EXPECT_TRUE(adapter.commands.empty());
}

TEST(TestCalcompDrumStepLimits, leavesTheAdapterIdleForAZeroStep)
{
    RecordingDrumCommands adapter;

    const bool written = gks::sendCalcompDrumStep({0, 0}, adapter);

    EXPECT_TRUE(written);
    EXPECT_TRUE(adapter.commands.empty());
}

class TestCalcompDrumPen : public testing::TestWithParam<bool> {};

TEST_P(TestCalcompDrumPen, emitsOnlyTheRequestedPenCommand)
{
    RecordingDrumCommands adapter;
    const bool lowered = GetParam();
    const CalcompDrumCommand expected = lowered ? CalcompDrumCommand::PenDown
        : CalcompDrumCommand::PenUp;

    const bool written = gks::sendCalcompDrumPen(lowered, adapter);

    EXPECT_TRUE(written);
    EXPECT_EQ((std::vector<CalcompDrumCommand>{expected}), adapter.commands);
}

INSTANTIATE_TEST_SUITE_P(Positions, TestCalcompDrumPen, testing::Bool());
}
