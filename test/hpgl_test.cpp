#include <gks/hpgl.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

namespace
{
class TestHpglType : public TestGKSOpen {};

class TestHpglGks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 25;
    Hp2393aStream *stream = nullptr;

    void openPlotter(bool automaticFeed)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A, automaticFeed);
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_HPGL);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (stream)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }
};

class TestHpglNativeGdp : public terminal_test::TestTerminalCapture
{
protected:
    TestHpglNativeGdp() : TestTerminalCapture(GWSTYPE_HPGL, false, "curves=7475a:") {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    std::string output() const { return readOutput().bytes; }
};

class TestHpglNativeArc : public TestHpglNativeGdp, public testing::WithParamInterface<bool> {};

TEST_P(TestHpglNativeArc, encodesTheSignedSweepAndChordAngle)
{
    Gpoint start{0.75f, 0.5f};
    Gpoint middle{0.5f, GetParam() ? 0.75f : 0.25f};
    Gpoint end{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &middle, &end));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = output();
    const std::string arc = GetParam() ? "PA75,50;PD;AA50,50,180,5;PU;"
                                      : "PA75,50;PD;AA50,50,-180,5;PU;";
    EXPECT_NE(std::string::npos, bytes.find(arc)) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Sweep, TestHpglNativeArc, testing::Bool(),
    [](const testing::TestParamInfo<bool> &info) -> std::string
    {
        return info.param ? "Counterclockwise" : "Clockwise";
    });

TEST_F(TestHpglNativeGdp, keepsClippedArcsOnTheSharedPath)
{
    Glimit region{0.30f, 0.70f, 0.30f, 0.70f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &region));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &region));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    Gpoint start{0.75f, 0.5f};
    Gpoint middle{0.5f, 0.75f};
    Gpoint end{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &middle, &end));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = output();
    EXPECT_EQ(std::string::npos, bytes.find("AA")) << testing::PrintToString(bytes);
}

TEST_F(TestHpglNativeGdp, drawsAHollowCircleAndRetainsTheCenterAsThePenPosition)
{
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};
    Gpoint line[]{center, {0.7f, 0.6f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = output();
    EXPECT_NE(std::string::npos, bytes.find("PA50,50;CI25,5;PD70,60;PU;"))
        << testing::PrintToString(bytes);
}

class TestHpglNativeSector : public TestHpglNativeGdp,
    public testing::WithParamInterface<bool> {};

TEST_P(TestHpglNativeSector, usesTheMatchingWedgeInterior)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GetParam() ? GSOLID : GHOLLOW));
    Gpoint begin{0.5f, 0.75f};
    Gpoint middle{0.25f, 0.5f};
    Gpoint end{0.5f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gsector(&begin, &middle, &end));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = output();
    const std::string expected = GetParam() ? "FT1;PT0.3000;PA50,50;WG25,90,180,5;"
                                           : "PA50,50;EW25,90,180,5;";
    EXPECT_NE(std::string::npos, bytes.find(expected)) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(Interior, TestHpglNativeSector, testing::Bool(),
    [](const testing::TestParamInfo<bool> &info) -> std::string
    {
        return info.param ? "Solid" : "Hollow";
    });

class TestHpglPanelLocator : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestGKSOpen::SetUp());
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> transport = std::make_unique<Hp2393aStream>();
            stream = transport.get();
            stream->duplex = true;
            return gks::openHpglWithSink(std::move(transport), gks::HpglPaper::A, false, false, true);
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_HPGL_LOCATOR);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        stream->output.clear();
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 25;
    Hp2393aStream *stream = nullptr;
};

TEST_F(TestHpglPanelLocator, returnsTheDigitizedPanelPosition)
{
    stream->replies = {"0\r", "4\r", "25,60,0\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.6f, result.loc.position.y);
}

TEST_F(TestHpglPanelLocator, leavesThePenUpAfterCompletingTheDigitizer)
{
    stream->replies = {"4\r", "25,", "60,0\r"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, stream->output.find("DP;OS;OD;DC;PU;"));
}

TEST_F(TestHpglType, advertisesAnOutputOnlyWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_HPGL, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestHpglType, advertisesAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_HPGL, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestHpgl : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void line(Gpoint first, Gpoint last, Gint pattern = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
        workstation->polyline({first, last}, coordinates, pattern, color, width, nullptr);
        ASSERT_TRUE(workstation->update());
    }

    void openBuffered(std::deque<std::string> replies)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = std::move(replies);
        workstation = gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A, false, true);
    }

    void open(gks::HpglPaper paper = gks::HpglPaper::A, bool automaticFeed = false)
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = gks::openHpglWithSink(std::move(sink), paper, automaticFeed);
        ASSERT_TRUE(workstation);
    }
};

class TestHpglCoordinateMode : public TestHpgl, public testing::WithParamInterface<bool>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = GetParam();
        workstation = gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A,
            false, false, GetParam());
        ASSERT_NE(nullptr, workstation);
        stream->output.clear();
    }
};

TEST_P(TestHpglCoordinateMode, usesRelativeCoordinatesWhenTheFullRunIsShorter)
{
    const Gtran pixels{{0, 2000, 0, 2000}, {0, 2000, 0, 2000}};
    const std::vector<Gpoint> path{{1000, 1000}, {1001, 1000}, {1001, 1002}, {1000, 1002}};

    workstation->polyline(path, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA1000,1000;PR;PD1,0,0,2,-1,0;PU;PA;", stream->output);
}

TEST_P(TestHpglCoordinateMode, splitsLongRelativeRunsWithoutLiftingThePen)
{
    const Gtran pixels{{0, 2000, 0, 2000}, {0, 2000, 0, 2000}};
    std::vector<Gpoint> path;
    for (Gint index = 0; index <= 18; ++index)
    {
        path.push_back({1000.0f + index, 1000.0f});
    }

    workstation->polyline(path, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA1000,1000;PR;PD1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,"
        "1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0;PR1,0,1,0;PU;PA;", stream->output);
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestHpglCoordinateMode, testing::Bool());

class TestIbmPlotterCoordinateMode : public TestHpgl, public testing::WithParamInterface<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = GetParam() == GWSTYPE_IBM7371
            ? gks::openIbm7371WithSink(std::move(sink), gks::HpglPaper::A)
            : gks::openIbm7372WithSink(std::move(sink), gks::HpglPaper::A);
        ASSERT_NE(nullptr, workstation);
        stream->output.clear();
    }
};

TEST_P(TestIbmPlotterCoordinateMode, usesOnlyQualifiedAbsoluteCommandsAcrossTheListBoundary)
{
    const Gtran pixels{{0, 2000, 0, 2000}, {0, 2000, 0, 2000}};
    std::vector<Gpoint> path;
    for (Gint index = 0; index <= 18; ++index)
    {
        path.push_back({1000.0f + index, 1000.0f});
    }

    workstation->polyline(path, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA1000,1000;PD1001,1000,1002,1000,1003,1000,1004,1000,1005,1000,"
        "1006,1000,1007,1000,1008,1000,1009,1000,1010,1000,1011,1000,1012,1000,1013,1000,"
        "1014,1000,1015,1000,1016,1000;PA1017,1000,1018,1000;PU;", stream->output);
}

INSTANTIATE_TEST_SUITE_P(Ibm, TestIbmPlotterCoordinateMode,
    testing::Values(GWSTYPE_IBM7371, GWSTYPE_IBM7372));

TEST_F(TestHpgl, packsSignedCoordinatesWhenTheEndpointSupportsHpgl2)
{
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    stream = sink.get();
    workstation = gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A,
        false, false, false, false, true);
    ASSERT_NE(nullptr, workstation);
    stream->output.clear();
    const Gtran pixels{{0, 2000, 0, 2000}, {0, 2000, 0, 2000}};
    const std::vector<Gpoint> path{{1000, 1000}, {1001, 1000}, {1017, 983}};

    workstation->polyline(path, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA1000,1000;PE7a_?`B`;PU;", stream->output);
}

class TestHpgl2Connection : public terminal_test::TestTerminalCapture
{
protected:
    TestHpgl2Connection() : TestTerminalCapture(GWSTYPE_HPGL, false, "hpgl2:") {}
};

TEST_F(TestHpgl2Connection, enablesPackedOutputThroughTheWorkstationConnection)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint path[]{{0.5f, 0.5f}, {0.51f, 0.5f}, {0.52f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(3, path));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("PA50,50;PE7a_a_;PU;"));
}

TEST_F(TestHpgl, parksThePenWhenClosingAnEmptyJob)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("PU;SP0;", stream->output);
}

TEST(TestHpglConnection, initializesAPlainCaptureFile)
{
    const std::filesystem::path path = "terminal-capture-hpgl.plt";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } cleanup{path};

    std::unique_ptr<gks::Workstation> workstation = gks::openHpgl("terminal-capture-hpgl.plt");
    ASSERT_TRUE(workstation);
    workstation.reset();
    std::ifstream capture(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(capture),
        std::istreambuf_iterator<char>()};

    EXPECT_EQ("IN;PU;PA;", bytes);
}
TEST_F(TestHpgl, usesTheSelectedA4Bounds)
{
    open(gks::HpglPaper::A4);

    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(11041, size->x);
    EXPECT_EQ(7722, size->y);
}

TEST_F(TestHpglType, reportsTheDefaultPaperBounds)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_HPGL, &size));

    EXPECT_FLOAT_EQ(10365, size.device.x);
    EXPECT_FLOAT_EQ(7962, size.device.y);
}

TEST(TestHpglConnection, rejectsAnUnrecognizedPaperSetting)
{
    EXPECT_FALSE(gks::openHpgl("paper=invalid:NUL"));
}

TEST_F(TestHpgl, clipsAndRoundsBeforeEncodingPlotterCoordinates)
{
    open();
    stream->output.clear();
    const Gtran transform{{0, 10, 0, 10}, {100, 110, 200, 210}};
    const Glimit clip{1, 9, 0, 10};

    workstation->polyline({{0, 2.6f}, {5, 2.6f}, {10, 2.6f}}, transform,
        GLN_SOLID, 1, 1, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA101,203;PR;PD4,0,4,0;PU;PA;", stream->output);
}

TEST_F(TestHpgl, keepsDisconnectedPathsPenUpBetweenRuns)
{
    open();
    stream->output.clear();

    line({10, 20}, {30, 40});
    line({50, 60}, {70, 80});

    EXPECT_EQ("SP1;PA10,20;PD30,40;PU;PA50,60;PD70,80;PU;", stream->output);
}

TEST_F(TestHpgl, changesThePenOnlyWhenTheRealizedSlotChanges)
{
    open();
    stream->output.clear();
    workstation->setColor(3, {1, 0.01f, 0});

    line({10, 20}, {30, 40}, GLN_SOLID, 3);
    line({50, 60}, {70, 80}, GLN_SOLID, 3);

    EXPECT_EQ("SP2;PA10,20;PD30,40;PU;PA50,60;PD70,80;PU;", stream->output);
}

TEST_F(TestHpgl, leavesPaperColorUnmarked)
{
    open();
    stream->output.clear();

    line({10, 20}, {30, 40}, GLN_SOLID, 0);

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, changesNativeLinePatternOnlyWhenNeeded)
{
    open();
    stream->output.clear();

    line({10, 20}, {20, 20}, GLN_DASHED);
    line({30, 20}, {40, 20}, GLN_DASHED);
    line({50, 20}, {60, 20});

    EXPECT_EQ("SP1;LT2;PA10,20;PD20,20;PU;PA30,20;PD40,20;PU;"
        "LT;PA50,20;PD60,20;PU;", stream->output);
}

TEST_F(TestHpgl, rendersAWideLineWithPenSpacedStrokes)
{
    open();
    stream->output.clear();

    line({10, 48}, {80, 48}, GLN_SOLID, 1, 2);

    EXPECT_NE(std::string::npos, stream->output.find("PA10,36;PD80,36;"));
    EXPECT_NE(std::string::npos, stream->output.find("PA10,48;PD80,48;"));
}

TEST_F(TestHpgl, plotsADotByLoweringThePenInPlace)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};

    ASSERT_TRUE(workstation->drawMarker({32, 40}, coordinates, nullptr, GMK_DOT, 1, 2, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP2;PA32,40;PD;PU;", stream->output);
}

TEST_F(TestHpgl, drawsACircleWithThePenRaisedOnApproach)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};

    ASSERT_TRUE(workstation->drawMarker({32, 40}, coordinates, nullptr, GMK_CIRCLE, 4, 1, 12));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA32,40;CI12;", stream->output);
}

TEST_F(TestHpgl, letsSharedVectorsHandleAClippedCircle)
{
    open();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const Glimit clip{0, 35, 0, 100};

    const bool drawn = workstation->drawMarker({32, 40}, coordinates, &clip, GMK_CIRCLE, 4, 1, 12);

    EXPECT_FALSE(drawn);
}

TEST_F(TestHpgl, rendersStrokeTextWithTheSelectedPen)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 4, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("SP4;PA"));
}

TEST_F(TestHpgl, measuresTheSharedStrokeText)
{
    open();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {12, 0}, {0, 12}, "AA", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STROKE}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_GT(extent.concat.x, label.anchor.x);
}

TEST_F(TestHpgl, encodesACompatibleNativeLabel)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {20, 0}, {0, 20}, "A", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;DI1,0;SI0.0300,0.0500;PA20,20;LBA\x03PU;", stream->output);
}

TEST_F(TestHpgl, usesTheNativeCharacterAdvanceInTheExtent)
{
    open();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {20, 0}, {0, 20}, "AA", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(56, extent.concat.x);
}

class TestHpglExtendedLabel : public TestHpgl
{
protected:
    void SetUp() override
    {
        open();
        ASSERT_TRUE(workstation);
        stream->output.clear();
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    gks::Text label{{40, 40}, {20, 0}, {0, 20}, "AA", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
};

TEST_F(TestHpglExtendedLabel, usesAbsoluteDirectionForAQuarterTurn)
{
    label.base = {0, 20};
    label.up = {-20, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("DI0,1;"));
}

TEST_F(TestHpglExtendedLabel, usesTheExpandedNativeAdvance)
{
    label.expansion = 1.5f;
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(94, extent.concat.x);
}

TEST_F(TestHpglExtendedLabel, programsTheSlantFromTheTransformedUpVector)
{
    label.up = {10, 20};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("SL0.5000;"));
}

TEST_F(TestHpglExtendedLabel, restoresTheStandardSetAfterAGermanLabel)
{
    label.font.font = GTX_HPGL_GERMAN;
    label.string = "|";
    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());
    const std::size_t before = stream->output.size();
    label.font.font = 1;

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.substr(0, before).find("CS3;"));
    EXPECT_NE(std::string::npos, stream->output.substr(before).find("CS0;"));
}

TEST_F(TestHpgl, usesStrokesForClippedLabels)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {20, 0}, {0, 20}, "AA", Glimit{18, 35, 0, 100},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("LB"));
}

TEST_F(TestHpgl, shadesAnUnclippedRectangleNatively)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::FillArea rectangle{{{10, 20}, {70, 20}, {70, 80}, {10, 80}}, {},
        GSOLID, 1, 2, {}, {}, {}, {}};

    workstation->fillArea(rectangle, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP2;FT1;PT0.3000;PA10,20;RA70,80;", stream->output);
}

TEST_F(TestHpgl, clipsSolidFillsWithSharedPenSpacedSpans)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::FillArea triangle{{{10, 20}, {70, 20}, {40, 80}}, Glimit{32, 60, 20, 70},
        GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(triangle, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("SP1;PA32,20;PD60,20;PU;"));
}

TEST_F(TestHpgl, combinesAdjacentCellsOfTheSameColor)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::CellArray strip{{{10, 60}, {70, 48}}, {3, 1}, 3, {2, 2, 0}, {}};

    workstation->cellArray(strip, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP2;PA10,54;PD49,54;PU;", stream->output);
}

TEST_F(TestHpgl, clipsCellsWithoutRepositioningTheIndexedGrid)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::CellArray strip{{{10, 60}, {70, 48}}, {3, 1}, 3, {2, 3, 4},
        Glimit{30, 49, 0, 100}};

    workstation->cellArray(strip, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP3;PA30,54;PD49,54;PU;", stream->output);
}

TEST_F(TestHpgl, refusesToClearAnInkedSingleSheet)
{
    open();
    line({10, 20}, {30, 40});
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, clearsAnEmptySheetWithoutMovingIt)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, advancesAnInkedSheetOnlyWithTheExplicitFeedProfile)
{
    open(gks::HpglPaper::A, true);
    line({10, 20}, {30, 40});
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("PU;AF;", stream->output);
}

TEST_F(TestHpgl, discardsUntransmittedMarksWhenStartingOver)
{
    open();
    stream->output.clear();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    workstation->polyline({{10, 20}, {30, 40}}, coordinates, GLN_SOLID, 1, 1, nullptr);

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("IN;PU;PA;", stream->output);
}

TEST_F(TestHpgl, leavesAnAlreadyDrawnSheetIntactOnRegeneration)
{
    open();
    line({10, 20}, {30, 40});
    stream->output.clear();

    const bool cleared = workstation->clear(GCONDITIONALLY);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpglGks, redrawsRetainedPrimitivesOnceAfterAFeed)
{
    openPlotter(true);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint first[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    Gpoint second[]{{0.4f, 0.4f}, {0.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::size_t firstLine = stream->output.find("PA796,796");
    ASSERT_NE(std::string::npos, firstLine);
    EXPECT_LT(firstLine, stream->output.find("PA3185,3185"));
    EXPECT_EQ(0, stream->output.find("PU;AF;"));
    EXPECT_EQ(std::string::npos, stream->output.find("PA796,796", firstLine + 1));
}

TEST_F(TestHpgl, keepsPlotterCreditQueriesOutsideTheDrawingStream)
{
    openBuffered({"0\r", "4", "\r", "1024\r"});
    ASSERT_TRUE(workstation);

    EXPECT_EQ("\x1b.B\x1b.B" "IN;P" "\x1b.B" "U;PA;", stream->output);
}

TEST_F(TestHpgl, rejectsMalformedBufferCredit)
{
    openBuffered({"1025\r"});

    EXPECT_FALSE(workstation);
}

class UnresponsiveHpglSink : public Hp2393aStream
{
public:
    bool supportsRead() const override { return true; }

    gks::TerminalReadResult readSome([[maybe_unused]] char *bytes,
        [[maybe_unused]] std::size_t capacity) override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        return {gks::TerminalReadStatus::Timeout, 0};
    }
};

TEST(TestHpglConnection, timesOutAnUnansweredCreditRequest)
{
    std::unique_ptr<UnresponsiveHpglSink> sink = std::make_unique<UnresponsiveHpglSink>();

    std::unique_ptr<gks::Workstation> workstation =
        gks::openHpglWithSink(std::move(sink), gks::HpglPaper::A, false, true);

    EXPECT_FALSE(workstation);
}

TEST_F(TestHpgl, rejectsADisconnectDuringACreditReply)
{
    openBuffered({"10"});

    EXPECT_FALSE(workstation);
}

TEST_F(TestHpgl, sendsNoMoreDrawingAfterAnInterruptedVector)
{
    open();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    workstation->polyline({{10, 20}, {30, 40}}, coordinates, GLN_SOLID, 1, 1, nullptr);
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("SP1;PA10,20;PD30").size();
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    const bool finished = workstation->update();

    EXPECT_FALSE(finished);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, sendsNoCommandsThatCouldBecomePartOfAnInterruptedLabel)
{
    open();
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    const gks::Text label{{20, 20}, {20, 0}, {0, 20}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    workstation->drawText(label, coordinates);
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("SP1;DI1,0;SI0.0300,0.0500;PA20,20;LBA").size();
    ASSERT_FALSE(workstation->update());
    ASSERT_EQ('A', stream->output.back());
    stream->output.clear();

    const bool closed = workstation->close();

    EXPECT_FALSE(closed);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, doesNotRepeatAnInterruptedMediaAdvance)
{
    open(gks::HpglPaper::A, true);
    line({10, 20}, {30, 40});
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = std::string_view("PU;A").size();
    ASSERT_FALSE(workstation->clear(GALWAYS));
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHpgl, reusesTheCurrentPenPositionAcrossContinuousPaths)
{
    open();
    line({10, 20}, {30, 40});
    stream->output.clear();

    line({30, 40}, {50, 60});

    EXPECT_EQ("PD50,60;PU;", stream->output);
}

TEST_F(TestHpgl, givesWideDashesEnoughLengthForTheInstalledNib)
{
    open();
    stream->output.clear();

    line({10, 48}, {80, 48}, GLN_DASHED, 1, 2);

    EXPECT_NE(std::string::npos, stream->output.find("PA10,36;PD80,36;"));
}

TEST_F(TestHpglGks, reportsRealizedInkSeparatelyFromTheRequestedColor)
{
    openPlotter(false);
    Gcobundl requested{0.99f, 0.01f, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 3, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1, realized.red);
    EXPECT_FLOAT_EQ(0, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

TEST_F(TestHpglGks, keepsUnsegmentedOutputWhenReplayCannotClearTheSheet)
{
    openPlotter(false);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gwsdus update{};

    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, ginqwsdeferupdatest(wsId, &update));

    EXPECT_EQ(GNOTEMPTY, update.dspsurf);
}

TEST_F(TestHpglGks, rejectsRasterReadback)
{
    openPlotter(false);
    const Gpoint point{10, 10};
    Gint color = -1;

    const Gint result = ginqpixel(wsId, &point, &color);

    EXPECT_EQ(GERROR_WS_NO_PIXEL_READBACK, result);
}
} // namespace
