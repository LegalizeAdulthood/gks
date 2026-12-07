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

class TestCalcompDrumPath : public testing::Test
{
protected:
    RecordingDrumCommands adapter;
    gks::CalcompDrumPath path;
    static constexpr Glimit bounds{0, 20, 0, 20};

    Gipoint recordedEndpoint() const
    {
        constexpr std::array<Gipoint, 10> deltas{{
            {-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1},
            {1, -1}, {1, 0}, {1, 1}, {0, 0}, {0, 0}
        }};
        Gipoint result{0, 0};
        for (const CalcompDrumCommand command : adapter.commands)
        {
            const Gipoint delta = deltas.at(static_cast<std::size_t>(command));
            result.x += delta.x;
            result.y += delta.y;
        }
        return result;
    }
};

class TestCalcompDrumOctant : public TestCalcompDrumPath,
    public testing::WithParamInterface<Gipoint> {};

TEST_P(TestCalcompDrumOctant, reachesTheEndpointInEveryDirection)
{
    const Gipoint finish = GetParam();
    const Gpoint start{10, 10};
    const Gpoint end{static_cast<Gfloat>(finish.x), static_cast<Gfloat>(finish.y)};

    ASSERT_TRUE(path.draw({start, end}, bounds, adapter));

    const Gipoint landed = recordedEndpoint();
    EXPECT_EQ(finish.x, landed.x);
    EXPECT_EQ(finish.y, landed.y);
}

TEST_P(TestCalcompDrumOctant, reachesTheEndpointWhenThePathIsReversed)
{
    const Gipoint start = GetParam();
    const std::vector<Gpoint> points{{static_cast<Gfloat>(start.x),
        static_cast<Gfloat>(start.y)}, {10, 10}};

    ASSERT_TRUE(path.draw(points, bounds, adapter));

    const Gipoint landed = recordedEndpoint();
    EXPECT_EQ(10, landed.x);
    EXPECT_EQ(10, landed.y);
}

INSTANTIATE_TEST_SUITE_P(Directions, TestCalcompDrumOctant, testing::Values(
    Gipoint{15, 12}, Gipoint{12, 15}, Gipoint{8, 15}, Gipoint{5, 12},
    Gipoint{5, 8}, Gipoint{8, 5}, Gipoint{12, 5}, Gipoint{15, 8}));

TEST_F(TestCalcompDrumPath, raisesThePenWhenStartingADisconnectedPath)
{
    ASSERT_TRUE(path.draw({{0, 0}, {2, 0}}, bounds, adapter));
    adapter.commands.clear();

    ASSERT_TRUE(path.draw({{2, 2}, {3, 2}}, bounds, adapter));

    const std::vector<CalcompDrumCommand> expected{
        CalcompDrumCommand::PenUp, CalcompDrumCommand::PositiveY, CalcompDrumCommand::PositiveY,
        CalcompDrumCommand::PenDown, CalcompDrumCommand::PositiveX};
    EXPECT_EQ(expected, adapter.commands);
}

TEST_F(TestCalcompDrumPath, keepsThePenDownWhenContinuingFromThePreviousPoint)
{
    ASSERT_TRUE(path.draw({{0, 0}, {2, 0}}, bounds, adapter));
    adapter.commands.clear();

    ASSERT_TRUE(path.draw({{2, 0}, {2, 1}}, bounds, adapter));

    EXPECT_EQ((std::vector<CalcompDrumCommand>{CalcompDrumCommand::PositiveY}), adapter.commands);
}

TEST_F(TestCalcompDrumPath, skipsAPathThatQuantizesToOnePoint)
{
    const std::vector<Gpoint> points{{0.1f, 0.1f}, {0.4f, 0.4f}};

    ASSERT_TRUE(path.draw(points, bounds, adapter));

    EXPECT_TRUE(adapter.commands.empty());
}

TEST_F(TestCalcompDrumPath, clipsAnObliquePathBeforeQuantizing)
{
    const Glimit clip{0.49f, 1.49f, 0, 2};
    const std::vector<Gpoint> points{{-0.49f, 0.49f}, {2.49f, 1.49f}};

    ASSERT_TRUE(path.draw(points, clip, adapter));

    const std::vector<CalcompDrumCommand> expected{
        CalcompDrumCommand::PenUp, CalcompDrumCommand::PositiveY,
        CalcompDrumCommand::PenDown, CalcompDrumCommand::PositiveX};
    EXPECT_EQ(expected, adapter.commands);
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
