#include <gks/gks.h>
#include <gks/gkserror.h>

#include <gks/stroke_text.h>
#include <gks/tek4661.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <array>
#include <cmath>
#include <iterator>
#include <locale>
#include <sstream>

namespace
{
class TestTek4661Type : public TestGKSOpen {};

TEST_F(TestTek4661Type, registersAsAnOutputWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_TEK4661, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestTek4661Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4661, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4661Capture : public TestGKSOpen
{
protected:
    void openPlotter(const std::string &connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4661));
        opened = true;
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    std::string captureText() const
    {
        std::ifstream capture(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4661-" + name + ".txt";
    }

    static constexpr Gint wsId = 41;
    const std::string path = capturePath();
    bool opened = false;
};

TEST_F(TestTek4661Capture, writesTheInitialPenUpRecord)
{
    openPlotter(path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    EXPECT_EQ("# 4661 ADDRESS 3 SCALE FULL,FULL\nREMOTE 34\n", captureText());
}

TEST_F(TestTek4661Type, reportsTheDrawingAreaInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4661, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.381f, size.device.x);
    EXPECT_FLOAT_EQ(0.254f, size.device.y);
}

TEST_F(TestTek4661Capture, opensWithInclusiveXYEndpoints)
{
    openPlotter(path);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(0, transform.current.v.xmin);
    EXPECT_FLOAT_EQ(0, transform.current.v.ymin);
    EXPECT_FLOAT_EQ(3000, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(2000, transform.current.v.ymax);
}

class TestTek4661Viewport : public TestTek4661Capture,
    public testing::WithParamInterface<bool> {};

TEST_P(TestTek4661Viewport, rejectsCoordinatesOutsideTheDrawingArea)
{
    openPlotter(path);
    Glimit viewport = GetParam() ? Glimit{0, 3001, 0, 2001} : Glimit{-1, 3000, -1, 2000};

    const Gint status = gsetwsviewport(wsId, &viewport);

    EXPECT_EQ(GERROR_WS_VIEWPORT_NOT_IN_DISPLAY, status);
}

INSTANTIATE_TEST_SUITE_P(Corners, TestTek4661Viewport, testing::Bool());


TEST_F(TestTek4661Capture, recordsTheSelectedCalculatorSetup)
{
    const std::string connection = std::string("address=0:scale=half,full:") + path;
    openPlotter(connection.c_str());

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    EXPECT_EQ("# 4661 ADDRESS 0 SCALE HALF,FULL\nREMOTE 04\n", captureText());
}

class TestTek4661InvalidSetup : public TestTek4661Capture,
    public testing::WithParamInterface<const char *> {};

TEST_P(TestTek4661InvalidSetup, refusesAnInvalidCaptureSetup)
{
    const std::string connection = std::string(GetParam()) + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4661);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

INSTANTIATE_TEST_SUITE_P(Connections, TestTek4661InvalidSetup, testing::Values(
    "address=10:", "address=-1:", "scale=half:", "scale=half,other:", "duplex:"));


class TestTek4661 : public testing::Test
{
protected:
    void open(gks::Tek4661Setup setup = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openTek4661WithSink(std::move(sink), setup);
        ASSERT_TRUE(workstation);
        stream->output.clear();
    }

    void line(Gpoint from, Gpoint to, Gint type = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({from, to}, coordinates, type, color, width, nullptr);
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

class TestTek4661Adapter : public TestTek4661
{
protected:
    void openAdapter(bool relative = false)
    {
        std::unique_ptr<Hp2393aStream> endpoint = std::make_unique<Hp2393aStream>();
        stream = endpoint.get();
        stream->duplex = true;
        stream->replies = {"O", "K\n", "OK\n"};
        gks::Tek4661Setup setup;
        setup.relative = relative;
        workstation = gks::openTek4661WithAdapter(std::move(endpoint), setup);
        ASSERT_TRUE(workstation);
        stream->output.clear();
    }

    void acknowledge(std::size_t records)
    {
        stream->replies.assign(records, "OK\n");
    }
};

TEST_F(TestTek4661Adapter, executesAbsoluteMovesWithAnAcknowledgmentForEachRecord)
{
    openAdapter();
    line({10, 20}, {5, 20});
    acknowledge(6);

    const bool updated = workstation->update();

    EXPECT_TRUE(updated);
    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.025\nREMOTE 32 0.100\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661Adapter, returnsToAbsoluteCoordinatesAfterARelativePath)
{
    openAdapter(true);
    line({10, 20}, {5, 25});
    line({30, 20}, {35, 15});
    acknowledge(12);

    const bool updated = workstation->update();

    EXPECT_TRUE(updated);
    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 35 -0.025\nREMOTE 36 0.025\nREMOTE 34\n"
        "REMOTE 31 0.150\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 35 0.025\nREMOTE 36 -0.025\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661Adapter, neverReissuesAMoveWhenItsAcknowledgmentIsLost)
{
    openAdapter();
    line({10, 20}, {15, 25});
    acknowledge(4);

    EXPECT_FALSE(workstation->update());
    EXPECT_FALSE(workstation->update());
    EXPECT_FALSE(workstation->close());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.075\nREMOTE 32 0.125\n", stream->output);
}

TEST_F(TestTek4661Adapter, refusesToOpenAnAdapterWithoutAReadyReply)
{
    std::unique_ptr<Hp2393aStream> endpoint = std::make_unique<Hp2393aStream>();
    endpoint->duplex = true;
    endpoint->replies = {"NO\n"};

    const std::unique_ptr<gks::Workstation> result =
        gks::openTek4661WithAdapter(std::move(endpoint));

    EXPECT_FALSE(result);
}

TEST_F(TestTek4661, writesXBeforeYAndKeepsDisjointTravelPenUp)
{
    open();

    line({10, 20}, {20, 30});
    line({25, 35}, {30, 40});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.100\nREMOTE 32 0.150\nREMOTE 34\n"
        "REMOTE 31 0.125\nREMOTE 32 0.175\nREMOTE 33\n"
        "REMOTE 31 0.150\nREMOTE 32 0.200\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, retainsTheAbsoluteXOperandForVerticalMotion)
{
    open();
    line({10, 20}, {10, 30});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    line({10, 30}, {10, 40});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 33\nREMOTE 32 0.200\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, clipsBothEndsBeforeConvertingToInches)
{
    open();
    const Gtran limits{{0, 3010, 0, 2000}, {-5, 3005, 0, 2000}};

    workstation->polyline({{0, 20}, {3010, 20}}, limits, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.000\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 15.000\nREMOTE 32 0.100\nREMOTE 34\n", stream->output);
}

class TestTek4661HalfScale : public TestTek4661,
    public testing::WithParamInterface<bool> {};

TEST_P(TestTek4661HalfScale, doublesOnlyTheHalfScaleAxisOperand)
{
    const bool halfX = GetParam();
    open({4, halfX, !halfX});

    line({10, 20}, {10, 30});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(halfX ? "REMOTE 41 0.100\nREMOTE 42 0.100\nREMOTE 43\n"
        "REMOTE 42 0.150\nREMOTE 44\n"
        : "REMOTE 41 0.050\nREMOTE 42 0.200\nREMOTE 43\n"
        "REMOTE 42 0.300\nREMOTE 44\n", stream->output);
}

INSTANTIATE_TEST_SUITE_P(Axes, TestTek4661HalfScale, testing::Bool());


TEST_F(TestTek4661, travelsPenUpAcrossDashGaps)
{
    open();

    line({10, 20}, {50, 20}, GLN_DASHED);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.130\nREMOTE 32 0.100\nREMOTE 34\n"
        "REMOTE 31 0.180\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.250\nREMOTE 32 0.100\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, strokesWideLinesWithMultiplePasses)
{
    open();

    line({10, 20}, {50, 20}, GLN_SOLID, 1, 2);
    ASSERT_TRUE(workstation->update());

    constexpr std::string_view down = "REMOTE 33\n";
    const std::size_t first = stream->output.find(down);
    ASSERT_NE(std::string::npos, first);
    EXPECT_NE(std::string::npos, stream->output.find(down, first + down.size()));
}

TEST_F(TestTek4661Type, advertisesTheSoftwareLinePatterns)
{
    Gint types[5]{};
    Glnfac facilities{};
    facilities.types.integers = types;
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GWSTYPE_TEK4661, 5, &count, &facilities));

    EXPECT_EQ(5, count);
    EXPECT_EQ(GLN_LONG_DASHED, types[4]);
}


TEST_F(TestTek4661Capture, realizesTheSuppliedInkInsteadOfTheRequestedColor)
{
    const std::string connection = std::string("ink=0000ff:") + path;
    openPlotter(connection.c_str());
    Gcobundl requested{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0, realized.red);
    EXPECT_FLOAT_EQ(0, realized.green);
    EXPECT_FLOAT_EQ(1, realized.blue);
}

TEST_F(TestTek4661Type, reportsWhitePaperAsThePredefinedBackground)
{
    Gcobundl color{};

    ASSERT_EQ(GERROR_NONE, ginqpredcolorrep(GWSTYPE_TEK4661, 0, &color));

    EXPECT_FLOAT_EQ(1, color.red);
    EXPECT_FLOAT_EQ(1, color.green);
    EXPECT_FLOAT_EQ(1, color.blue);
}

TEST_F(TestTek4661, leavesThePaperIndexUnmarked)
{
    open();

    line({10, 20}, {50, 20}, GLN_SOLID, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestTek4661, drawsADotWithAPenDownAndPenUpPair)
{
    open();

    ASSERT_TRUE(workstation->drawMarker({10, 20}, coordinates, nullptr, GMK_DOT, 1, 1, 3));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, clipsDotsBeyondThePhysicalGrid)
{
    open();
    const Gtran edge{{0, 100, 0, 100}, {2990, 3090, 0, 100}};

    workstation->drawMarker({20, 30}, edge, nullptr, GMK_DOT, 1, 1, 3);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4661, leavesScaledMarkerOutlinesToTheVectorRenderer)
{
    open();

    const bool native = workstation->drawMarker({20, 30}, coordinates, nullptr, GMK_PLUS, 2, 1, 6);

    EXPECT_FALSE(native);
}


gks::Text rotatedStrokeLabel()
{
    return {{40, 20}, {0, 10}, {-10, 0}, "AB", {},
        {GAH_CENTER, GAV_HALF}, GTP_UP, {1, GP_STROKE}, 1, 1, 0};
}

TEST_F(TestTek4661, rendersTextUsingPenStrokes)
{
    open();
    const gks::Text label = rotatedStrokeLabel();

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("REMOTE 33\n"));
}

TEST_F(TestTek4661, reportsTheExtentOfTheSelectedStrokeText)
{
    open();
    const gks::Text label = rotatedStrokeLabel();
    const Gextent stroke = gks::strokeTextExtent(label, false);
    Gextent reported{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, reported));

    EXPECT_FLOAT_EQ(stroke.concat.x, reported.concat.x);
    EXPECT_FLOAT_EQ(stroke.concat.y, reported.concat.y);
    EXPECT_FLOAT_EQ(stroke.corner_1.x, reported.corner_1.x);
    EXPECT_FLOAT_EQ(stroke.corner_1.y, reported.corner_1.y);
}

TEST_F(TestTek4661Type, reportsTheStrokeFontFacilities)
{
    Gtxfp fonts[12]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqtextfacil(GWSTYPE_TEK4661, numOf(fonts), &count, &facilities));

    EXPECT_GE(count, numOf(fonts));
    EXPECT_EQ(numOf(fonts), facilities.fps);
    EXPECT_EQ(GP_STROKE, fonts[0].prec);
}


gks::FillArea fillBox(Gflinter interior, Gint styleIndex = 1, Gint colorIndex = 1)
{
    return {{{10, 12}, {20, 12}, {20, 18}, {10, 18}}, {},
        interior, styleIndex, colorIndex, {}, {}, {}, {}};
}

TEST_F(TestTek4661, fillsASolidRectangleWithPenSpacedSpans)
{
    open();
    const gks::FillArea area = fillBox(GSOLID);

    workstation->fillArea(area, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0U, stream->output.find("REMOTE 31 0.050\nREMOTE 32 0.060\nREMOTE 33\n"
        "REMOTE 31 0.100\nREMOTE 32 0.060\nREMOTE 34\n"));
}

TEST_F(TestTek4661, drawsAClosedHollowOutline)
{
    open();
    const gks::FillArea area = fillBox(GHOLLOW);

    workstation->fillArea(area, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.060\nREMOTE 33\n"
        "REMOTE 31 0.100\nREMOTE 32 0.060\nREMOTE 32 0.090\n"
        "REMOTE 31 0.050\nREMOTE 32 0.090\nREMOTE 32 0.060\nREMOTE 34\n",
        stream->output);
}

TEST_F(TestTek4661, writesHatchPassesWithTheInstalledPen)
{
    open();
    const gks::FillArea area = fillBox(GHATCH, -1);

    workstation->fillArea(area, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("REMOTE 33\n"));
}

TEST_F(TestTek4661, drawsIndexedPatternInkWithThePen)
{
    open();
    gks::FillArea area = fillBox(GPATTERN);
    area.patternWidth = {4, 0};
    area.patternHeight = {0, 4};
    area.patternReference = {10, 12};
    area.indexedPattern = std::make_shared<gks::IndexedPattern>(gks::IndexedPattern{{2, 1}, {0, 1}});

    workstation->fillArea(area, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("REMOTE 33\n"));
}

TEST_F(TestTek4661Type, reportsIndexedPatternAsAFillInterior)
{
    Gflinter interiors[4]{};
    Gflfac facilities{};
    facilities.interiors = interiors;
    Gint hatchCount = 0;

    ASSERT_EQ(GERROR_NONE, ginqfillfacil(GWSTYPE_TEK4661, 0, &hatchCount, &facilities));

    EXPECT_TRUE(std::find(interiors, interiors + facilities.n_interiors, GPATTERN)
        != interiors + facilities.n_interiors);
}


TEST_F(TestTek4661, mergesReversedAdjacentInkCells)
{
    open();
    const gks::CellArray row{{{40, 60}, {10, 57}}, {3, 1}, 3, {1, 1, 0}, {}};

    workstation->cellArray(row, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.100\nREMOTE 32 0.295\nREMOTE 33\n"
        "REMOTE 31 0.195\nREMOTE 32 0.295\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, clipsACellToTheLastPlotterStep)
{
    open();
    const Gtran edge{{0, 100, 0, 100}, {2990, 3090, 0, 100}};
    const gks::CellArray row{{{10, 13}, {15, 10}}, {1, 1}, 1, {1}, {}};

    workstation->cellArray(row, edge);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 15.000\nREMOTE 32 0.060\nREMOTE 33\nREMOTE 34\n", stream->output);
}

TEST_F(TestTek4661, leavesPaperCellsBlank)
{
    open();
    const gks::CellArray row{{{40, 60}, {10, 57}}, {1, 1}, 1, {0}, {}};

    workstation->cellArray(row, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


class TestTek4661Gks : public TestGKSOpen
{
protected:
    void openPlotter()
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openTek4661WithSink(std::move(sink));
        });
        const Gint result = gopenws(wsId, nullptr, GWSTYPE_TEK4661);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
};

TEST_F(TestTek4661Gks, replaysUnsentMarksAtTheLatestViewport)
{
    openPlotter();
    Glimit original{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &original));
    Gpoint points[]{{0.1f, 0.1f}, {0.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    Glimit smaller{0, 40, 0, 40};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &smaller));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("REMOTE 31 0.100\nREMOTE 32 0.100\n"));
}

TEST_F(TestTek4661, discardsUnsentDrawingOnClear)
{
    open();
    line({10, 20}, {30, 40});

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4661, requiresAFreshSheetAfterInking)
{
    open();
    line({10, 20}, {30, 40});
    ASSERT_TRUE(workstation->update());

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_F(TestTek4661, closesWithThePenUpAndKeepsTheOrigin)
{
    open();
    line({10, 20}, {30, 40});

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 31 0.150\nREMOTE 32 0.200\nREMOTE 34\n", stream->output);
}


class TestTek4661Interrupted : public TestTek4661,
    public testing::WithParamInterface<std::size_t>
{
protected:
    void SetUp() override
    {
        open();
        line({10, 20}, {30, 40});
        stream->acceptedBeforeFailure = GetParam();
        stream->failNextWrite = true;
        ASSERT_FALSE(workstation->update());
        stream->output.clear();
    }
};

TEST_P(TestTek4661Interrupted, refusesToAppendAfterAnInterruptedRecord)
{
    line({30, 40}, {50, 60});

    const bool written = workstation->update();

    EXPECT_FALSE(written);
    EXPECT_TRUE(stream->output.empty());
}

TEST_P(TestTek4661Interrupted, refusesToReplayAfterAnInterruptedRecord)
{
    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_P(TestTek4661Interrupted, doesNotAppendAPenCommandOnClose)
{
    const bool closed = workstation->close();

    EXPECT_FALSE(closed);
    EXPECT_TRUE(stream->output.empty());
}

INSTANTIATE_TEST_SUITE_P(MoveAndPenRecords, TestTek4661Interrupted, testing::Values(21U, 39U));


using PlotPosition = std::array<Gint, 2>;

struct PlotStroke
{
    PlotPosition from;
    PlotPosition to;

    bool operator==(const PlotStroke &other) const { return from == other.from && to == other.to; }
};

void PrintTo(const PlotStroke &stroke, std::ostream *output)
{
    *output << testing::PrintToString(stroke.from) << " to " << testing::PrintToString(stroke.to);
}

std::optional<std::vector<PlotStroke>> decodeCalculatorCapture(const std::string &capture)
{
    std::istringstream input(capture);
    std::string record;
    if (!std::getline(input, record) || record != "# 4661 ADDRESS 3 SCALE FULL,FULL")
    {
        return std::nullopt;
    }

    std::vector<PlotStroke> strokes;
    PlotPosition position{};
    Gint xOperand = 0;
    bool relativeX = false;
    bool down = false;
    bool drew = false;
    while (std::getline(input, record))
    {
        std::istringstream fields(record);
        fields.imbue(std::locale::classic());
        std::string keyword;
        Gint remote = 0;
        if (!(fields >> keyword >> remote) || keyword != "REMOTE" || remote < 31 || remote > 36)
        {
            return std::nullopt;
        }
        if (remote == 33)
        {
            down = true;
            drew = false;
            continue;
        }
        if (remote == 34)
        {
            if (down && !drew)
            {
                strokes.push_back({position, position});
            }
            down = false;
            continue;
        }

        double inches = 0;
        if (!(fields >> inches))
        {
            return std::nullopt;
        }
        const Gint coordinate = static_cast<Gint>(std::lround(inches / 0.005));
        if (remote == 31 || remote == 35)
        {
            xOperand = coordinate;
            relativeX = remote == 35;
            continue;
        }
        const PlotPosition next{
            xOperand + (relativeX ? position[0] : 0),
            coordinate + (remote == 36 ? position[1] : 0)};
        if (down)
        {
            strokes.push_back({position, next});
            drew = true;
        }
        position = next;
    }
    return down ? std::nullopt : std::optional<std::vector<PlotStroke>>(std::move(strokes));
}

TEST(TestTek4661CalculatorExample, retainsTheRelativeXOperandAcrossYCommands)
{
    // Operator's Manual, Data Input, example of absolute Y with a retained relative X.
    const std::string example = "# 4661 ADDRESS 3 SCALE FULL,FULL\n"
        "REMOTE 34\nREMOTE 31 0.000\nREMOTE 32 0.000\n"
        "REMOTE 35 0.500\nREMOTE 33\nREMOTE 32 4.000\nREMOTE 32 4.500\nREMOTE 34\n";

    const std::optional<std::vector<PlotStroke>> trace = decodeCalculatorCapture(example);

    const std::vector<PlotStroke> expected{{{0, 0}, {100, 800}}, {{100, 800}, {200, 900}}};
    ASSERT_TRUE(trace);
    EXPECT_EQ(expected, *trace);
}

TEST_F(TestTek4661Gks, plotsMixedVectorsAndDotsThroughTheCalculatorProfile)
{
    openPlotter();
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint segment[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    Gpoint dot[]{{0.75f, 0.5f}};
    Gpoint vertical[]{{0.75f, 0.5f}, {0.75f, 0.65f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, segment));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, dot));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, vertical));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::vector<PlotStroke> expected{
        {{10, 20}, {30, 40}}, {{75, 50}, {75, 50}}, {{75, 50}, {75, 65}}};
    const std::optional<std::vector<PlotStroke>> trace = decodeCalculatorCapture(stream->output);
    ASSERT_TRUE(trace);
    EXPECT_EQ(expected, *trace);
}

TEST_F(TestTek4661, leavesAPolylineTangentToTheCornerUnmarked)
{
    open();
    const Gtran edge{{0, 100, 0, 100}, {-10, 90, -10, 90}};

    workstation->polyline({{5, 15}, {15, 5}}, edge, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestTek4661, keepsThePenDownForConnectedPathsInOneBatch)
{
    open();

    line({10, 20}, {10, 30});
    line({10, 30}, {10, 40});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("REMOTE 31 0.050\nREMOTE 32 0.100\nREMOTE 33\n"
        "REMOTE 32 0.150\nREMOTE 32 0.200\nREMOTE 34\n", stream->output);
}
} // namespace
