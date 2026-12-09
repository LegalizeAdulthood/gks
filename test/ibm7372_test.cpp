#include <gks/hpgl.h>
#include <gks/stroke_text.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <terminal_capture.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestIbm7372Type : public TestGKSOpen {};

TEST_F(TestIbm7372Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_IBM7372, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestIbm7372CircularGdp : public terminal_test::TestTerminalCapture
{
protected:
    TestIbm7372CircularGdp() : TestTerminalCapture(GWSTYPE_IBM7372, false, "curves:") {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }
};

TEST_F(TestIbm7372CircularGdp, usesTheSelectedCarouselPenForTheArc)
{
    Gpoint start{0.75f, 0.5f};
    Gpoint middle{0.5f, 0.75f};
    Gpoint end{0.25f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(6));

    ASSERT_EQ(GERROR_NONE, garc(&start, &middle, &end));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("SP6;PA75,50;PD;AA50,50,180,5;PU;"))
        << testing::PrintToString(bytes);
}

TEST_F(TestIbm7372CircularGdp, usesTheSelectedCarouselPenForAHollowCircle)
{
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(4));

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("SP4;PA50,50;CI25,5;"))
        << testing::PrintToString(bytes);
}

TEST_F(TestIbm7372CircularGdp, stillShadesSolidCirclesWithPenSpacedSpans)
{
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(4));

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("PD")) << testing::PrintToString(bytes);
    EXPECT_EQ(std::string::npos, bytes.find("CI")) << testing::PrintToString(bytes);
}

class TestIbm7372 : public testing::Test
{
protected:
    void open(gks::HpglPaper paper = gks::HpglPaper::A, gks::Ibm7372Options options = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = options.locator;
        stream = sink.get();
        workstation = gks::openIbm7372WithSink(std::move(sink), paper, options);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint first, Gpoint last, Gint type = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({first, last}, coordinates, type, color, width, nullptr);
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestIbm7372, initializesARecordingThroughTheSharedEncoder)
{
    open();

    EXPECT_EQ("IN;PU;PA;", stream->output);
}
struct Sheet7372
{
    const char *name;
    Gfloat right;
    Gfloat top;
};

void PrintTo(const Sheet7372 &sheet, std::ostream *output)
{
    *output << sheet.name;
}

class TestIbm7372Sheet : public TestGKSOpen,
    public testing::WithParamInterface<Sheet7372>
{
protected:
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

    static constexpr Gint wsId = 42;
    const std::string path = std::string("ibm7372-paper-") + GetParam().name + ".plt";
    bool opened = false;
};

TEST_P(TestIbm7372Sheet, usesTheSelectedSheetForTheOpenViewport)
{
    const Sheet7372 &sheet = GetParam();
    const std::string connection = std::string("paper=") + sheet.name + ":" + path;
    Gwsti state{};

    ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_IBM7372));
    opened = true;
    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &state));

    EXPECT_FLOAT_EQ(sheet.right, state.current.v.xmax);
    EXPECT_FLOAT_EQ(sheet.top, state.current.v.ymax);
}

INSTANTIATE_TEST_SUITE_P(PaperSizes, TestIbm7372Sheet, testing::Values(
    Sheet7372{"A", 10365, 7962}, Sheet7372{"A4", 11040, 7721},
    Sheet7372{"B", 16640, 10365}, Sheet7372{"A3", 16158, 11040}));

TEST_F(TestIbm7372Type, reportsTheDefaultSheetInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_IBM7372, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.259125f, size.device.x);
    EXPECT_FLOAT_EQ(0.19905f, size.device.y);
}

class TestIbm7372Connection : public testing::Test
{
protected:
    void TearDown() override
    {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    const std::string path = std::string("ibm7372-") + testing::UnitTest::GetInstance()
        ->current_test_info()->name() + ".plt";
};

TEST_F(TestIbm7372Connection, reportsACustomInstalledPalette)
{
    const std::string connection = "pens=000000,ff0000,00ff00,0000ff,ff00ff,ffffff:" + path;
    const std::unique_ptr<gks::Workstation> workstation = gks::openIbm7372(connection.c_str());
    ASSERT_TRUE(workstation);
    Gcobundl ink{};

    ASSERT_EQ(gks::ColorRead::Complete, workstation->readColors(6, 1, &ink));

    EXPECT_FLOAT_EQ(1, ink.red);
    EXPECT_FLOAT_EQ(1, ink.green);
    EXPECT_FLOAT_EQ(1, ink.blue);
}

TEST_F(TestIbm7372, keepsTheSixthStationSelected)
{
    open();
    stream->output.clear();

    line({10, 10}, {20, 20}, GLN_SOLID, 6);
    line({20, 20}, {30, 30}, GLN_SOLID, 6);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP6;PA10,10;PD20,20;PU;PD30,30;PU;", stream->output);
}

TEST_F(TestIbm7372, leavesThePaperIndexUnmarked)
{
    open();
    stream->output.clear();

    line({10, 10}, {20, 20}, GLN_SOLID, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}
TEST_F(TestIbm7372, clipsLargeSheetVectorsBeforeRounding)
{
    open(gks::HpglPaper::B);
    stream->output.clear();
    const Gtran nearEdge{{0, 100, 0, 100}, {16630, 16730, 0, 100}};

    workstation->polyline({{0, 20.6f}, {80, 20.6f}}, nearEdge, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA16630,21;PD16640,21;PU;", stream->output);
}

TEST_F(TestIbm7372, travelsPenUpBetweenDisconnectedPaths)
{
    open();
    stream->output.clear();

    line({10, 10}, {20, 20});
    line({40, 40}, {50, 50});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA10,10;PD20,20;PU;PA40,40;PD50,50;PU;", stream->output);
}
TEST_F(TestIbm7372, cachesTheLongDashPatternAcrossPaths)
{
    open();
    stream->output.clear();

    line({10, 20}, {20, 20}, GLN_LONG_DASHED);
    line({30, 20}, {40, 20}, GLN_LONG_DASHED);
    line({50, 20}, {60, 20});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;LT3;PA10,20;PD20,20;PU;PA30,20;PD40,20;PU;"
        "LT;PA50,20;PD60,20;PU;", stream->output);
}

TEST_F(TestIbm7372, strokesWideLinesAtPenSpacing)
{
    open();
    stream->output.clear();

    line({10, 48}, {80, 48}, GLN_SOLID, 1, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("PA10,36;PD80,36;"));
}

TEST_F(TestIbm7372, restoresVectorModeAfterAPlusMarker)
{
    open(gks::HpglPaper::B);
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({20, 20}, coordinates, nullptr, GMK_PLUS, 2, 1, 6));
    line({20, 20}, {30, 30});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;DI1,0;SI0.0300,0.0300;SM+;PA20,20;SM;PD30,30;PU;", stream->output);
}

TEST_F(TestIbm7372, leavesAPlusAtTheSheetEdgeToClippedVectors)
{
    open(gks::HpglPaper::B);
    const Gtran edge{{0, 100, 0, 100}, {16590, 16690, 0, 100}};

    const bool native = workstation->drawMarker({48, 20}, edge, nullptr, GMK_PLUS, 2, 1, 6);

    EXPECT_FALSE(native);
}

TEST_F(TestIbm7372, plotsADotAtTheLastAddressableStep)
{
    open(gks::HpglPaper::B);
    stream->output.clear();
    const Gtran edge{{0, 100, 0, 100}, {16590, 16690, 0, 100}};

    ASSERT_TRUE(workstation->drawMarker({50, 40}, edge, nullptr, GMK_DOT, 1, 1, 1));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA16640,40;PD;PU;", stream->output);
}


TEST_F(TestIbm7372, plotsAnUpwardAnsiLabel)
{
    open();
    stream->output.clear();
    const gks::Text label{{25, 20}, {0, 10}, {-10, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;DI0,1;SI0.0150,0.0250;PA25,20;LBAB\x03PU;", stream->output);
}

TEST_F(TestIbm7372, returnsTheQuantizedNativeLabelAdvance)
{
    open();
    const gks::Text label{{25, 20}, {0, 10}, {-10.3f, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(38, extent.concat.y);
}


TEST_F(TestIbm7372Type, advertisesTheExtendedStrokeFonts)
{
    Gtxfp fonts[12]{};
    Gtxfac facilities{};
    facilities.fp_list = fonts;
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqtextfacil(GWSTYPE_IBM7372, 12, &count, &facilities));

    EXPECT_TRUE(std::any_of(fonts, fonts + facilities.fps, [](const Gtxfp &font) {
        return font.font == 9 && font.prec == GP_STROKE;
    }));
}

class TestIbm7372Glyph : public TestIbm7372,
    public testing::WithParamInterface<const char *> {};

TEST_P(TestIbm7372Glyph, measuresTheSameStrokeFallbackItDraws)
{
    open();
    stream->output.clear();
    const gks::Text label{{20, 20}, {10, 0}, {0, 10}, GetParam(), {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    const Gextent expected = gks::strokeTextExtent(label, false);
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(expected.concat.x, extent.concat.x);
}

TEST_P(TestIbm7372Glyph, keepsUnqualifiedBytesOutOfTheNativeLabel)
{
    open();
    stream->output.clear();
    const gks::Text label{{20, 20}, {10, 0}, {0, 10}, GetParam(), {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("LB"));
}

INSTANTIATE_TEST_SUITE_P(UnqualifiedBytes, TestIbm7372Glyph,
    testing::Values("A\x80", "A\x03"));


TEST_F(TestIbm7372Type, reportsTheIndexedFillInterior)
{
    Gflinter interiors[4]{};
    Gflfac facilities{};
    facilities.interiors = interiors;
    Gint hatchCount = 0;

    ASSERT_EQ(GERROR_NONE, ginqfillfacil(GWSTYPE_IBM7372, 0, &hatchCount, &facilities));

    EXPECT_TRUE(std::find(interiors, interiors + facilities.n_interiors, GPATTERN)
        != interiors + facilities.n_interiors);
}

TEST_F(TestIbm7372, fillsARectangleWithPenSpacedSpans)
{
    open();
    stream->output.clear();
    const gks::FillArea box{{{10, 12}, {70, 12}, {70, 48}, {10, 48}}, {},
        GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("SP1;PA10,12;PD70,12;PU;"));
}

TEST_F(TestIbm7372, drawsOnlyTheBoundaryOfAHollowFill)
{
    open();
    stream->output.clear();
    const gks::FillArea box{{{10, 12}, {70, 12}, {70, 48}, {10, 48}}, {},
        GHOLLOW, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA10,12;PD70,12,70,48,10,48,10,12;PU;", stream->output);
}

TEST_F(TestIbm7372, drawsHatchesWithTheSelectedPen)
{
    open();
    stream->output.clear();
    const gks::FillArea box{{{10, 12}, {70, 12}, {70, 48}, {10, 48}}, {},
        GHATCH, 1, 4, {}, {}, {}, {}};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("SP4;PA"));
}

TEST_F(TestIbm7372, rendersAllInksInAnIndexedFill)
{
    open();
    stream->output.clear();
    const gks::IndexedPattern pattern{{2, 1}, {4, 6}};
    const gks::FillArea box{{{10, 12}, {22, 12}, {22, 18}, {10, 18}}, {},
        GPATTERN, 1, 1, {4, 0}, {0, 4}, {10, 12},
        std::make_shared<gks::IndexedPattern>(pattern)};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("SP4;"));
    EXPECT_NE(std::string::npos, stream->output.find("SP6;"));
}


TEST_F(TestIbm7372, mergesReversedCellsWithTheSameRealizedPen)
{
    open(gks::HpglPaper::B);
    stream->output.clear();
    workstation->setColor(6, {1, 0, 1});
    const gks::CellArray row{{{40, 60}, {10, 57}}, {3, 1}, 3, {5, 6, 0}, {}};

    workstation->cellArray(row, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP5;PA20,59;PD39,59;PU;", stream->output);
}

TEST_F(TestIbm7372, clipsCellsAtTheLargeSheetBoundary)
{
    open(gks::HpglPaper::B);
    stream->output.clear();
    const Gtran edge{{0, 100, 0, 100}, {16590, 16690, 0, 100}};
    const gks::CellArray row{{{47, 13}, {53, 10}}, {2, 1}, 2, {4, 6}, {}};

    workstation->cellArray(row, edge);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP4;PA16637,12;PD16639,12;PU;SP6;PA16640,12;PD;PU;", stream->output);
}


class TestIbm7372Gks : public TestGKSOpen
{
protected:
    void openPlotter(gks::HpglPaper paper = gks::HpglPaper::A, bool locator = false)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            sink->duplex = locator;
            stream = sink.get();
            gks::Ibm7372Options options;
            options.locator = locator;
            return gks::openIbm7372WithSink(std::move(sink), paper, options);
        });
        const Gint result = gopenws(wsId, nullptr, GWSTYPE_IBM7372);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        opened = true;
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

    static constexpr Gint wsId = 43;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
};

TEST_F(TestIbm7372Gks, replaysThePendingDrawingAtTheNewViewport)
{
    openPlotter();
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit before{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &before));
    Gpoint points[]{{0, 0}, {0.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    Glimit after{0, 40, 0, 40};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &after));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("PD20,20;PU;"));
}

TEST_F(TestIbm7372, discardsUnsentMarksOnClear)
{
    open();
    stream->output.clear();
    line({10, 20}, {30, 40});

    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("IN;PU;PA;", stream->output);
}

TEST_F(TestIbm7372, requiresFreshPaperAfterTransmittedMarks)
{
    open();
    line({10, 20}, {30, 40});
    ASSERT_TRUE(workstation->update());

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_F(TestIbm7372, parksThePenOnClose)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("PU;SP0;", stream->output);
}


TEST_F(TestIbm7372Connection, opensAnExplicitDuplexEndpointOnBSheets)
{
    std::ofstream endpoint(path, std::ios::binary);
    ASSERT_TRUE(endpoint);
    endpoint.close();
    const std::string address = "paper=B:duplex:" + path;

    const std::unique_ptr<gks::Workstation> workstation = gks::openIbm7372(address.c_str());

    ASSERT_TRUE(workstation);
    const std::optional<Gipoint> raster = workstation->rasterSize();
    ASSERT_TRUE(raster);
    EXPECT_EQ(16641, raster->x);
}

TEST_F(TestIbm7372Connection, writesTheBinaryLabelTerminatorToACapture)
{
    std::unique_ptr<gks::Workstation> workstation = gks::openIbm7372(path.c_str());
    ASSERT_TRUE(workstation);
    const gks::Text label{{20, 20}, {10, 0}, {0, 10}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->close());
    workstation.reset();

    std::ifstream capture(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_EQ("IN;PU;PA;SP1;DI1,0;SI0.0150,0.0250;PA20,20;LBAB\x03PU;PU;SP0;", bytes);
}


TEST(TestIbm7372ConnectionOptions, rejectsUnqualifiedSoftwareCreditPolling)
{
    constexpr std::string_view address = "paper=B:buffer:duplex:COM1";

    const std::optional<gks::Ibm7372Connection> connection = gks::parseIbm7372Connection(address);

    EXPECT_FALSE(connection);
}

TEST(TestIbm7372ConnectionOptions, preservesTheExplicitTransport)
{
    constexpr std::string_view address = "paper=B:duplex:COM1";

    const std::optional<gks::Ibm7372Connection> connection = gks::parseIbm7372Connection(address);

    ASSERT_TRUE(connection);
    EXPECT_EQ("duplex:COM1", connection->transport);
}

struct FamilyCreditReply
{
    std::string_view bytes;
    std::optional<std::size_t> expected;
};

void PrintTo(const FamilyCreditReply &reply, std::ostream *output)
{
    *output << testing::PrintToString(reply.bytes);
}

class TestIbm7372FamilyCredit : public testing::TestWithParam<FamilyCreditReply> {};

TEST_P(TestIbm7372FamilyCredit, boundsTheSharedFamilyReply)
{
    const FamilyCreditReply &reply = GetParam();

    const std::optional<std::size_t> credit = gks::parseHpglCredit(reply.bytes, 1024);

    EXPECT_EQ(reply.expected, credit);
}

INSTANTIATE_TEST_SUITE_P(ReferenceReplies, TestIbm7372FamilyCredit, testing::Values(
    FamilyCreditReply{"0", 0}, FamilyCreditReply{"1024", 1024},
    FamilyCreditReply{"1025", std::nullopt}, FamilyCreditReply{"10x", std::nullopt}));


TEST(TestIbm7372ConnectionOptions, acceptsAnOptInDuplexLocator)
{
    constexpr std::string_view address = "paper=B:locator:duplex:COM1";

    const std::optional<gks::Ibm7372Connection> connection = gks::parseIbm7372Connection(address);

    ASSERT_TRUE(connection);
    EXPECT_EQ("duplex:COM1", connection->transport);
}

TEST(TestIbm7372ConnectionOptions, rejectsLocatorOnAWriteOnlyCapture)
{
    constexpr std::string_view address = "locator:plot.plt";

    const std::optional<gks::Ibm7372Connection> connection = gks::parseIbm7372Connection(address);

    EXPECT_FALSE(connection);
}

struct Ibm7372LocatorSheet
{
    gks::HpglPaper paper;
    Gfloat extent;
    const char *point;
    const char *trace;
};

void PrintTo(const Ibm7372LocatorSheet &sheet, std::ostream *output)
{
    *output << (sheet.paper == gks::HpglPaper::B ? "ANSI B" : "ANSI A");
}

class TestIbm7372Locator : public TestIbm7372Gks,
    public testing::WithParamInterface<Ibm7372LocatorSheet>
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const Ibm7372LocatorSheet &sheet = GetParam();
        openPlotter(sheet.paper, true);
        Glimit viewport{0, sheet.extent, 0, sheet.extent};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        stream->output.clear();
        stream->replies = {"4\r", sheet.point};
    }
};

TEST_P(TestIbm7372Locator, mapsThePanelPointBackToWorldSpace)
{
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.6f, result.loc.position.y);
}

INSTANTIATE_TEST_SUITE_P(Sheets, TestIbm7372Locator, testing::Values(
    Ibm7372LocatorSheet{gks::HpglPaper::A, 100, "25,60,0\r", "PU;PA50,50;DP;OS;OD;DC;PU;"},
    Ibm7372LocatorSheet{gks::HpglPaper::B, 10000, "2500,6000,0\r", "PU;PA5000,5000;DP;OS;OD;DC;PU;"}));

TEST_P(TestIbm7372Locator, restoresThePenUpAfterThePointReply)
{
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GetParam().trace, stream->output);
}

class TestIbm7372LocatorMode : public TestIbm7372Gks,
    public testing::WithParamInterface<Gimode> {};

TEST_P(TestIbm7372LocatorMode, offersRequestModeOnly)
{
    openPlotter(gks::HpglPaper::A, true);

    const Gint status = gsetlocmode(wsId, 1, GetParam(), GNOECHO);

    EXPECT_EQ(GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE, status);
}

INSTANTIATE_TEST_SUITE_P(Continuous, TestIbm7372LocatorMode, testing::Values(GSAMPLE, GEVENT));

TEST_F(TestIbm7372, boundsAnUnansweredPanelRequest)
{
    gks::Ibm7372Options options;
    options.locator = true;
    options.locatorTimeout = std::chrono::milliseconds::zero();
    open(gks::HpglPaper::A, options);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Failed, event.kind);

    input->end();
}

TEST_F(TestIbm7372, cancelsDigitizingAfterARejectedPointReply)
{
    gks::Ibm7372Options options;
    options.locator = true;
    open(gks::HpglPaper::B, options);
    stream->output.clear();
    stream->replies = {"4\r", "25,60,7\r"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Failed, input->read().kind);

    input->end();

    EXPECT_EQ("PU;DP;OS;OD;DC;PU;", stream->output);
}


TEST_F(TestIbm7372, stopsOutputAfterAnInvalidPanelStatus)
{
    gks::Ibm7372Options options;
    options.locator = true;
    open(gks::HpglPaper::B, options);
    stream->replies = {"7372\r"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Failed, input->read().kind);
    input->end();

    line({10, 20}, {30, 40});
    const bool written = workstation->update();

    EXPECT_FALSE(written);
}

TEST_F(TestIbm7372, sendsNoOutputAfterATruncatedPanelReply)
{
    gks::Ibm7372Options options;
    options.locator = true;
    open(gks::HpglPaper::B, options);
    stream->replies = {"4\r", "25,6"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Closed, input->read().kind);
    stream->output.clear();

    input->end();
    line({10, 20}, {30, 40});
    ASSERT_FALSE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestIbm7372, doesNotReuseStateAfterAPartialDrawingWrite)
{
    open(gks::HpglPaper::B);
    line({10, 20}, {30, 40}, GLN_DASHED, 5);
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 7;
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    line({30, 40}, {50, 60}, GLN_DASHED, 5);
    ASSERT_FALSE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}


TEST_F(TestIbm7372Gks, flushesDrawingBeforeTheFrontPanelExchange)
{
    openPlotter(gks::HpglPaper::B, true);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gloc initial{0, {0.6f, 0.45f}};
    const Gdefloc setup{1, viewport, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    Gpoint points[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    stream->output.clear();
    stream->replies = {"4\r", "30,70,0\r"};
    Gqloc locator{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &locator));

    EXPECT_EQ("SP1;PA10,10;PD20,20;PU;PU;PA60,45;DP;OS;OD;DC;PU;", stream->output);
}

TEST_F(TestIbm7372, leavesAPartialCircleAtTheEdgeToClippedVectors)
{
    open(gks::HpglPaper::B);
    const Gtran edge{{0, 100, 0, 100}, {16590, 16690, 0, 100}};

    const bool native = workstation->drawMarker({48, 20}, edge, nullptr, GMK_CIRCLE, 2, 1, 6);

    EXPECT_FALSE(native);
}

TEST_F(TestIbm7372, refusesANativeDotBeyondThePhysicalEdge)
{
    open(gks::HpglPaper::B);
    const Gtran edge{{0, 100, 0, 100}, {16590, 16690, 0, 100}};

    const bool native = workstation->drawMarker({51, 40}, edge, nullptr, GMK_DOT, 1, 1, 1);

    EXPECT_FALSE(native);
}


TEST_F(TestIbm7372Type, reportsTheNativeLongDashStyle)
{
    Gint styles[5]{};
    Glnfac facilities{};
    facilities.types.integers = styles;
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GWSTYPE_IBM7372, 5, &count, &facilities));

    EXPECT_NE(styles + 5, std::find(styles, styles + 5, GLN_LONG_DASHED));
}

} // namespace
