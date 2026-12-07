#include <gks/calcomp_drum.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <utility>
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

enum class DrumIoOperation { Output, Wait };

struct DrumIoEvent
{
    DrumIoOperation operation;
    std::int64_t value;
};

bool operator==(const DrumIoEvent &left, const DrumIoEvent &right)
{
    return left.operation == right.operation && left.value == right.value;
}

void PrintTo(const DrumIoEvent &event, std::ostream *output)
{
    if (event.operation == DrumIoOperation::Output)
    {
        *output << "Set outputs to " << event.value;
    }
    else
    {
        *output << "Wait " << event.value << " us";
    }
}

class RecordingDrumIo : public gks::CalcompDrumDigitalIo
{
public:
    std::vector<DrumIoEvent> events;
    bool failNextWait = false;

    bool setOutputs(unsigned char mask) override
    {
        events.push_back({DrumIoOperation::Output, mask});
        return true;
    }

    bool wait(std::chrono::microseconds duration) override
    {
        events.push_back({DrumIoOperation::Wait, duration.count()});
        return !std::exchange(failNextWait, false);
    }
};

struct AdapterCommand
{
    CalcompDrumCommand command;
    unsigned char output;
};

class TestCalcompDrumAmsterdamMoves : public testing::TestWithParam<AdapterCommand> {};

TEST_P(TestCalcompDrumAmsterdamMoves, pulsesTheAmsterdamOutputLines)
{
    RecordingDrumIo io;
    gks::CalcompDrumAmsterdamAdapter adapter(io, gks::calcomp565AmsterdamTiming);
    const AdapterCommand move = GetParam();

    ASSERT_TRUE(adapter.send(move.command));

    const std::vector<DrumIoEvent> expected{{DrumIoOperation::Output, move.output},
        {DrumIoOperation::Wait, 1000}, {DrumIoOperation::Output, 0},
        {DrumIoOperation::Wait, 3000}};
    EXPECT_EQ(expected, io.events);
}

INSTANTIATE_TEST_SUITE_P(Directions, TestCalcompDrumAmsterdamMoves, testing::Values(
    AdapterCommand{CalcompDrumCommand::NegativeXNegativeY, 0x06},
    AdapterCommand{CalcompDrumCommand::NegativeX, 0x02},
    AdapterCommand{CalcompDrumCommand::NegativeXPositiveY, 0x0a},
    AdapterCommand{CalcompDrumCommand::NegativeY, 0x04},
    AdapterCommand{CalcompDrumCommand::PositiveY, 0x08},
    AdapterCommand{CalcompDrumCommand::PositiveXNegativeY, 0x05},
    AdapterCommand{CalcompDrumCommand::PositiveX, 0x01},
    AdapterCommand{CalcompDrumCommand::PositiveXPositiveY, 0x09}));

class TestCalcompDrumAmsterdamPen : public testing::TestWithParam<AdapterCommand> {};

TEST_P(TestCalcompDrumAmsterdamPen, waitsForThePenAfterItsPulse)
{
    RecordingDrumIo io;
    gks::CalcompDrumAmsterdamAdapter adapter(io, gks::calcomp565AmsterdamTiming);
    const AdapterCommand pen = GetParam();

    ASSERT_TRUE(adapter.send(pen.command));

    const std::vector<DrumIoEvent> expected{{DrumIoOperation::Output, pen.output},
        {DrumIoOperation::Wait, 1000}, {DrumIoOperation::Output, 0},
        {DrumIoOperation::Wait, 3000}, {DrumIoOperation::Wait, 100000}};
    EXPECT_EQ(expected, io.events);
}

INSTANTIATE_TEST_SUITE_P(Positions, TestCalcompDrumAmsterdamPen, testing::Values(
    AdapterCommand{CalcompDrumCommand::PenUp, 0x10},
    AdapterCommand{CalcompDrumCommand::PenDown, 0x20}));

TEST(TestCalcompDrumAmsterdamFailure, drivesTheOutputsIdleWhenAPulseIsInterrupted)
{
    RecordingDrumIo io;
    io.failNextWait = true;
    gks::CalcompDrumAmsterdamAdapter adapter(io, gks::calcomp565AmsterdamTiming);

    const bool written = adapter.send(CalcompDrumCommand::PositiveX);

    EXPECT_FALSE(written);
    const std::vector<DrumIoEvent> expected{
        {DrumIoOperation::Output, 1}, {DrumIoOperation::Wait, 1000}, {DrumIoOperation::Output, 0}};
    EXPECT_EQ(expected, io.events);
}

TEST(TestCalcompDrumAmsterdamFailure, blocksFurtherMotionAfterAnUncertainStep)
{
    RecordingDrumIo io;
    io.failNextWait = true;
    gks::CalcompDrumAmsterdamAdapter adapter(io, gks::calcomp565AmsterdamTiming);
    ASSERT_FALSE(adapter.send(CalcompDrumCommand::PositiveX));
    io.events.clear();

    const bool written = adapter.send(CalcompDrumCommand::PositiveY);

    EXPECT_FALSE(written);
    EXPECT_TRUE(io.events.empty());
}

class TestCalcompDrumGks : public terminal_test::TestTerminalCapture
{
protected:
    explicit TestCalcompDrumGks(Gwstype type = GWSTYPE_CALCOMP565)
        : TestTerminalCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 4, 0, 4};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void drawLine()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

TEST_F(TestCalcompDrumGks, advertisesAnOutputOnlyWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_CALCOMP565, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestCalcompDrumGks, reportsTheMetric565DrawingEnvelope)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_CALCOMP565, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_EQ(2795, size.raster.x);
    EXPECT_EQ(365761, size.raster.y);
    EXPECT_FLOAT_EQ(0.2794f, size.device.x);
    EXPECT_FLOAT_EQ(36.576f, size.device.y);
}

TEST_F(TestCalcompDrumGks, raisesThePenAtTheManuallyEstablishedOrigin)
{
    const std::string output = readOutput().bytes;

    EXPECT_EQ("CALCOMP-DRUM 1 565 100\nOUT 16\nWAIT 1000\nOUT 0\nWAIT 3000\nWAIT 100000\n",
        output);
}

TEST_F(TestCalcompDrumGks, recordsAPlotFromTheCurrentWorkstationViewport)
{
    const std::size_t before = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ("OUT 9\nWAIT 1000\nOUT 0\nWAIT 3000\n"
        "OUT 32\nWAIT 1000\nOUT 0\nWAIT 3000\nWAIT 100000\n"
        "OUT 1\nWAIT 1000\nOUT 0\nWAIT 3000\n", readOutput().bytes.substr(before));
}

TEST_F(TestCalcompDrumGks, discardsAPlotThatHasNotBeenTransmitted)
{
    const std::string before = readOutput().bytes;
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_EQ(before, readOutput().bytes);
}

TEST_F(TestCalcompDrumGks, raisesThePenWhenClosingAMarkedPlot)
{
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    EXPECT_EQ("OUT 16\nWAIT 1000\nOUT 0\nWAIT 3000\nWAIT 100000\n",
        readOutput().bytes.substr(before));
}

class TestCalcompDrumWriteFailure : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return gks::openCalcompDrumWithSink(std::move(sink), gks::calcomp565Amsterdam);
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_CALCOMP565);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        Glimit viewport{0, 4, 0, 4};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        Gpoint points[]{{0, 0}, {1, 0}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            gclosews(wsId);
        }

        TestGKSOpen::TearDown();
    }
};

TEST_F(TestCalcompDrumWriteFailure, reportsAnInterruptedRecordingToGks)
{
    terminal->failNextWrite = true;

    const Gint result = gupdatews(wsId, GPERFORM);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
}

TEST_F(TestCalcompDrumWriteFailure, avoidsReplayingRelativeMotionAfterAWriteError)
{
    terminal->failNextWrite = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gupdatews(wsId, GPERFORM));
    terminal->output.clear();

    const Gint result = gupdatews(wsId, GPERFORM);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_TRUE(terminal->output.empty());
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
