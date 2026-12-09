#include <gks/calcomp_amsterdam.h>
#include <gks/calcomp_drum.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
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

void PrintTo(const DrumStep &step, std::ostream *output)
{
    *output << "Delta (" << step.delta.x << ", " << step.delta.y << ") as ";
    gks::PrintTo(step.expected, output);
}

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

struct OctantEndpoint
{
    Gint x;
    Gint y;
};

void PrintTo(const OctantEndpoint &point, std::ostream *output)
{
    *output << '(' << point.x << ", " << point.y << ')';
}

class TestCalcompDrumOctant : public TestCalcompDrumPath,
    public testing::WithParamInterface<OctantEndpoint> {};

TEST_P(TestCalcompDrumOctant, reachesTheEndpointInEveryDirection)
{
    const OctantEndpoint finish = GetParam();
    const Gpoint start{10, 10};
    const Gpoint end{static_cast<Gfloat>(finish.x), static_cast<Gfloat>(finish.y)};

    ASSERT_TRUE(path.draw({start, end}, bounds, adapter));

    const Gipoint landed = recordedEndpoint();
    EXPECT_EQ(finish.x, landed.x);
    EXPECT_EQ(finish.y, landed.y);
}

TEST_P(TestCalcompDrumOctant, reachesTheEndpointWhenThePathIsReversed)
{
    const OctantEndpoint start = GetParam();
    const std::vector<Gpoint> points{{static_cast<Gfloat>(start.x),
        static_cast<Gfloat>(start.y)}, {10, 10}};

    ASSERT_TRUE(path.draw(points, bounds, adapter));

    const Gipoint landed = recordedEndpoint();
    EXPECT_EQ(10, landed.x);
    EXPECT_EQ(10, landed.y);
}

INSTANTIATE_TEST_SUITE_P(Directions, TestCalcompDrumOctant, testing::Values(
    OctantEndpoint{15, 12}, OctantEndpoint{12, 15}, OctantEndpoint{8, 15}, OctantEndpoint{5, 12},
    OctantEndpoint{5, 8}, OctantEndpoint{8, 5}, OctantEndpoint{12, 5}, OctantEndpoint{15, 8}));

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

TEST(TestCalcompDrumAmsterdamIdle, leavesAllSixLinesIdleWithoutPulsing)
{
    RecordingDrumIo io;
    gks::CalcompDrumAmsterdamAdapter adapter(io, gks::calcomp565AmsterdamTiming);

    const bool idled = adapter.idle();

    EXPECT_TRUE(idled);
    EXPECT_EQ((std::vector<DrumIoEvent>{{DrumIoOperation::Output, 0}}), io.events);
}

struct AdapterCommand
{
    CalcompDrumCommand command;
    unsigned char output;
};

void PrintTo(const AdapterCommand &command, std::ostream *output)
{
    gks::PrintTo(command.command, output);
    *output << " uses output mask " << static_cast<unsigned int>(command.output);
}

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
    explicit TestCalcompDrumGks(Gwstype type = GWSTYPE_CALCOMP565, std::string_view prefix = {})
        : TestTerminalCapture(type, false, prefix) {}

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

class TestCalcompDrumOutput : public TestCalcompDrumGks,
    public testing::WithParamInterface<Gwstype>
{
protected:
    explicit TestCalcompDrumOutput(std::string_view prefix = {})
        : TestCalcompDrumGks(GetParam(), prefix) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestCalcompDrumGks::SetUp());
        setDrawingViewport();
    }

    void setDrawingViewport()
    {
        Glimit viewport{0, 64, 0, 64};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    static std::size_t countSignal(std::string_view output, unsigned int mask)
    {
        const std::string command = "OUT " + std::to_string(mask) + "\n";
        std::size_t count = 0;
        for (std::size_t at = output.find(command); at != std::string_view::npos;
            at = output.find(command, at + command.size()))
        {
            ++count;
        }
        return count;
    }
};

TEST_P(TestCalcompDrumOutput, clipsPolylinesBeforeGeneratingSteps)
{
    Glimit clip{0.25f, 0.75f, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    Gpoint points[]{{0, 0.5f}, {1, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t ink = output.find("OUT 32\n");
    ASSERT_NE(std::string::npos, ink);
    EXPECT_EQ(32u, countSignal(std::string_view{output}.substr(ink), 1));
}

TEST_P(TestCalcompDrumOutput, drawsADotByDabbingThePen)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint point{0.5f, 0.5f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    const std::size_t lowered = output.find("OUT 32\n");
    ASSERT_NE(std::string::npos, lowered);
    EXPECT_NE(std::string::npos, output.find("OUT 16\n", lowered));
}

TEST_P(TestCalcompDrumOutput, strokesTextThroughTheMovementEncoder)
{
    Gtxfp font{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.25f));
    Gpoint label{0.25f, 0.25f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&label, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_GT(countSignal(readOutput().bytes.substr(before), 32), 0u);
}

TEST_P(TestCalcompDrumOutput, fillsAnAreaWithMultiplePenSpans)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.6f, 0.65f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_GT(countSignal(readOutput().bytes.substr(before), 32), 2u);
}

TEST_P(TestCalcompDrumOutput, drawsIndexedCellsWithTheInstalledPen)
{
    Grect rectangle{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dimension{2, 1};
    Gint indices[]{1, 0};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimension, indices));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_GT(countSignal(readOutput().bytes.substr(before), 32), 0u);
}

TEST_P(TestCalcompDrumOutput, dashesWithPenUpTravelBetweenInkRuns)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    Gpoint points[]{{0, 0.5f}, {1, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_GT(countSignal(readOutput().bytes.substr(before), 16), 1u);
}

TEST_P(TestCalcompDrumOutput, replaysAnUnsentSegmentInTheCurrentViewport)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(7));
    Gpoint points[]{{0, 0}, {0.5f, 0}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    Glimit viewport{0, 16, 0, 16};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    EXPECT_EQ(8u, countSignal(readOutput().bytes.substr(before), 1));
}

TEST_P(TestCalcompDrumOutput, refusesToClearTransmittedInk)
{
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const Gint result = gclearws(wsId, GALWAYS);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
}

TEST_P(TestCalcompDrumOutput, reportsTheAvailablePenLineWidths)
{
    Glnfac facilities{};
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GetParam(), 0, &count, &facilities));

    EXPECT_EQ(8, facilities.widths);
    EXPECT_FLOAT_EQ(8, facilities.max_width);
}

TEST_P(TestCalcompDrumOutput, reportsTheFixedInkColor)
{
    Gcobundl requested{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0, realized.red);
    EXPECT_FLOAT_EQ(0, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

TEST_P(TestCalcompDrumOutput, doesNotAdvertisePixelReadback)
{
    const Gpoint point{0.5f, 0.5f};
    Gint index = -1;

    const Gint result = ginqpixel(wsId, &point, &index);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, result);
}

INSTANTIATE_TEST_SUITE_P(Models, TestCalcompDrumOutput,
    testing::Values(GWSTYPE_CALCOMP565, GWSTYPE_CALCOMP563, GWSTYPE_CALCOMP564, GWSTYPE_CALCOMP566));

class TestCalcompDrumReplay : public TestCalcompDrumOutput
{
protected:
    explicit TestCalcompDrumReplay(std::string_view prefix = {})
        : TestCalcompDrumOutput(prefix), connectionPrefix(prefix) {}

    const std::string connectionPrefix;
    static constexpr Gint recorder = 18;
    std::string metafile;
    std::string replayPath;
    bool recorderOpen = false;
    bool recorderActive = false;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestCalcompDrumOutput::SetUp());
        metafile = path + ".gksm";
        replayPath = path + ".replay";
    }

    void drawScene()
    {
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
        Gpoint point{0.5f, 0.5f};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
        ASSERT_NO_FATAL_FAILURE(drawLine());
        Gtxfp font{1, GP_STROKE};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.125f));
        Gpoint label{0.125f, 0.5f};
        ASSERT_EQ(GERROR_NONE, gtext(&label, "A"));
    }

    void finishPlot()
    {
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
        ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    }

    void recordScene()
    {
        ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_OUTPUT));
        recorderOpen = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
        recorderActive = true;
        ASSERT_NO_FATAL_FAILURE(drawScene());
        ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
        recorderActive = false;
        ASSERT_EQ(GERROR_NONE, gclosews(recorder));
        recorderOpen = false;
        ASSERT_NO_FATAL_FAILURE(finishPlot());
    }

    void replayScene()
    {
        const std::string address = connectionPrefix + replayPath;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, address.c_str(), GetParam()));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_NO_FATAL_FAILURE(setDrawingViewport());
        ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_INPUT));
        recorderOpen = true;
        Ggksmit item{};
        ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
        while (item.type != 0)
        {
            std::vector<Gchar> record(item.length);
            ASSERT_EQ(GERROR_NONE, greadgksm(recorder, item.length, record.data()));
            ASSERT_EQ(GERROR_NONE, ginterpret(&item, record.data()));
            ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
        }
        ASSERT_EQ(GERROR_NONE, gclosews(recorder));
        recorderOpen = false;
        ASSERT_NO_FATAL_FAILURE(finishPlot());
    }

    void TearDown() override
    {
        if (recorderActive)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(recorder));
        }
        if (recorderOpen)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(recorder));
        }
        std::filesystem::remove(metafile);
        std::filesystem::remove(replayPath);
        TestCalcompDrumOutput::TearDown();
    }
};

TEST_P(TestCalcompDrumReplay, recordsTheSameAdapterSignalsForDirectDrawingAndGksmReplay)
{
    ASSERT_NO_FATAL_FAILURE(recordScene());
    const std::string direct = readOutput().bytes;
    ASSERT_GT(countSignal(direct, 32), 0u);

    ASSERT_NO_FATAL_FAILURE(replayScene());

    std::ifstream input(replayPath, std::ios::binary);
    ASSERT_TRUE(input.is_open());
    const std::string replay{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>{}};
    EXPECT_EQ(direct, replay);
}

INSTANTIATE_TEST_SUITE_P(Models, TestCalcompDrumReplay,
    testing::Values(GWSTYPE_CALCOMP565, GWSTYPE_CALCOMP563, GWSTYPE_CALCOMP564, GWSTYPE_CALCOMP566));

class TestCalcompProviderReplay : public TestCalcompDrumReplay
{
public:
    TestCalcompProviderReplay()
        : TestCalcompDrumReplay("provider:" GKS_TEST_CALCOMP_PROVIDER "|record://") {}
};

TEST_P(TestCalcompProviderReplay, submitsTheSameLogicalCommandsForDrawingAndReplay)
{
    ASSERT_NO_FATAL_FAILURE(recordScene());
    const std::string direct = readOutput().bytes;
    ASSERT_NE(std::string::npos, direct.find("\n9\n"));

    ASSERT_NO_FATAL_FAILURE(replayScene());

    std::ifstream stream(replayPath, std::ios::binary);
    const std::string replay{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>{}};
    EXPECT_EQ(direct, replay);
}

INSTANTIATE_TEST_SUITE_P(Models, TestCalcompProviderReplay,
    testing::Values(GWSTYPE_CALCOMP565, GWSTYPE_CALCOMP563, GWSTYPE_CALCOMP564, GWSTYPE_CALCOMP566));

struct DrumModelSpec
{
    Gwstype type;
    Gipoint raster;
    Gfloat widthMeters;
    unsigned int stepRest;
};

void PrintTo(const DrumModelSpec &spec, std::ostream *output)
{
    *output << "Workstation " << spec.type << ", " << spec.raster.x << " x " << spec.raster.y
        << " steps, " << spec.stepRest << " us idle";
}

class TestCalcompDrumModel : public TestCalcompDrumGks,
    public testing::WithParamInterface<DrumModelSpec>
{
protected:
    TestCalcompDrumModel() : TestCalcompDrumGks(GetParam().type) {}
};

TEST_P(TestCalcompDrumModel, reportsTheModelDrawingEnvelope)
{
    Gdspsize size{};
    const DrumModelSpec model = GetParam();

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(model.type, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_EQ(model.raster.x, size.raster.x);
    EXPECT_EQ(model.raster.y, size.raster.y);
    EXPECT_FLOAT_EQ(model.widthMeters, size.device.x);
    EXPECT_FLOAT_EQ(36.576f, size.device.y);
}

TEST_P(TestCalcompDrumModel, usesTheDocumentedMovementPeriod)
{
    const std::size_t before = readOutput().bytes.size();
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string expected = "OUT 9\nWAIT 1000\nOUT 0\nWAIT "
        + std::to_string(GetParam().stepRest) + "\n";
    EXPECT_EQ(0u, readOutput().bytes.substr(before).find(expected));
}

INSTANTIATE_TEST_SUITE_P(Models, TestCalcompDrumModel, testing::Values(
    DrumModelSpec{GWSTYPE_CALCOMP563, {2951, 144001}, 0.7493f, 4000},
    DrumModelSpec{GWSTYPE_CALCOMP564, {5901, 288001}, 0.7493f, 2334},
    DrumModelSpec{GWSTYPE_CALCOMP566, {2201, 288001}, 0.2794f, 2334}));

struct Calcomp563Option
{
    const char *prefix;
    Gipoint travel;
    Gint stepMicrometers;
    unsigned int stepRest;
};

void PrintTo(const Calcomp563Option &option, std::ostream *output)
{
    *output << option.stepMicrometers << " um steps, " << option.stepRest << " us idle";
}

class TestCalcomp563StepOption : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Calcomp563Option>
{
protected:
    TestCalcomp563StepOption() : TestTerminalCapture(GWSTYPE_CALCOMP563, false, GetParam().prefix) {}
};

TEST_P(TestCalcomp563StepOption, usesTheSelectedGearingForTheOpenWorkstation)
{
    Gwsti transform{};
    const Calcomp563Option option = GetParam();

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(static_cast<Gfloat>(option.travel.x), transform.current.v.xmax);
    EXPECT_FLOAT_EQ(static_cast<Gfloat>(option.travel.y), transform.current.v.ymax);
}

TEST_P(TestCalcomp563StepOption, recordsTheSelectedGearingAndPenTimingAtOpen)
{
    const std::string output = readOutput().bytes;
    const Calcomp563Option option = GetParam();

    const std::string expected = "CALCOMP-DRUM 1 563 " + std::to_string(option.stepMicrometers)
        + "\nOUT 16\nWAIT 1000\nOUT 0\nWAIT " + std::to_string(option.stepRest) + "\nWAIT 100000\n";
    EXPECT_EQ(expected, output);
}

INSTANTIATE_TEST_SUITE_P(Gearing, TestCalcomp563StepOption, testing::Values(
    Calcomp563Option{"step=0.010in:", {2950, 144000}, 254, 4000},
    Calcomp563Option{"step=0.005in:", {5900, 288000}, 127, 2334},
    Calcomp563Option{"step=0.1mm:", {7493, 365760}, 100, 2334}));

TEST(TestCalcomp563Connection, rejectsAnUnknownStepOption)
{
    const std::unique_ptr<gks::Workstation> workstation = gks::openCalcompDrum(
        "step=0.02in:calcomp-unknown-step.tmp", gks::calcomp563Standard);

    EXPECT_FALSE(workstation);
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
