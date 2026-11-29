#include <gks/hpgl.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestIbm7371Type : public TestGKSOpen {};

TEST_F(TestIbm7371Type, registersThePlotterCategory)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_IBM7371, &category));

    EXPECT_EQ(GOUTIN, category);
}

class TestIbm7371 : public testing::Test
{
protected:
    void open(gks::HpglPaper paper = gks::HpglPaper::A, gks::Ibm7371Options options = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        sink->duplex = options.locator;
        workstation = gks::openIbm7371WithSink(std::move(sink), paper, options);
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

TEST_F(TestIbm7371, initializesTheCaptureThroughTheSharedEncoder)
{
    open();

    EXPECT_EQ("IN;PU;PA;", stream->output);
}
TEST_F(TestIbm7371, reportsA4DrawableSteps)
{
    open(gks::HpglPaper::A4);

    const std::optional<Gipoint> bounds = workstation->rasterSize();

    ASSERT_TRUE(bounds);
    EXPECT_EQ(10901, bounds->x);
    EXPECT_EQ(7651, bounds->y);
}

TEST_F(TestIbm7371Type, reportsTheDefaultSheetInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_IBM7371, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2575f, size.device.x);
    EXPECT_FLOAT_EQ(0.19125f, size.device.y);
}

TEST(TestIbm7371Geometry, rejectsLargerSheets)
{
    const std::unique_ptr<gks::Workstation> workstation =
        gks::openIbm7371WithSink(std::make_unique<Hp2393aStream>(), gks::HpglPaper::A3);

    EXPECT_FALSE(workstation);
}
TEST_F(TestIbm7371, realizesARequestedBlueWithTheNearestLoadedPen)
{
    open();
    stream->output.clear();
    workstation->setColor(2, {0, 0, 1});

    line({5, 5}, {10, 10}, GLN_SOLID, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA5,5;PD10,10;PU;", stream->output);
}

TEST_F(TestIbm7371, leavesThePaperIndexUnmarked)
{
    open();
    stream->output.clear();

    line({5, 5}, {10, 10}, GLN_SOLID, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestIbm7371Type, reportsTwoPensAndPaper)
{
    Gcofac facilities{};
    Gint count{};

    ASSERT_EQ(GERROR_NONE, ginqcolorfacil(GWSTYPE_IBM7371, 3, &count, &facilities));

    EXPECT_EQ(3, facilities.colors);
}
TEST_F(TestIbm7371, clipsToTheConfiguredPhysicalSheetEdge)
{
    open();
    stream->output.clear();
    const Gtran nearEdge{{0, 100, 0, 100}, {10290, 10390, 0, 100}};

    workstation->polyline({{0, 20}, {80, 20}}, nearEdge, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA10290,20;PD10300,20;PU;", stream->output);
}

TEST_F(TestIbm7371, keepsThePenRaisedBetweenDisconnectedRuns)
{
    open();
    stream->output.clear();

    line({5, 5}, {10, 10});
    line({20, 20}, {30, 30});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA5,5;PD10,10;PU;PA20,20;PD30,30;PU;", stream->output);
}
TEST_F(TestIbm7371, cachesTheNativeLongDashSelection)
{
    open();
    stream->output.clear();

    line({5, 5}, {10, 5}, GLN_LONG_DASHED);
    line({20, 5}, {30, 5}, GLN_LONG_DASHED);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;LT3;PA5,5;PD10,5;PU;PA20,5;PD30,5;PU;", stream->output);
}

TEST_F(TestIbm7371, rendersWideLinesWithPenSpacedStrokes)
{
    open();
    stream->output.clear();

    line({10, 48}, {80, 48}, GLN_SOLID, 1, 2);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("PA10,36;PD80,36;"));
}
TEST_F(TestIbm7371, plotsACenteredPlusAndRestoresSymbolMode)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({20, 20}, coordinates, nullptr, GMK_PLUS, 2, 1, 6));
    line({20, 20}, {30, 30});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;DI1,0;SI0.0300,0.0300;SM+;PA20,20;SM;PD30,30;PU;", stream->output);
}

TEST_F(TestIbm7371, requestsVectorGeometryForClippedPlusMarkers)
{
    open();
    const Glimit clip{10, 22, 0, 100};

    const bool usedNative = workstation->drawMarker({20, 20}, coordinates, &clip,
        GMK_PLUS, 2, 1, 6);

    EXPECT_FALSE(usedNative);
}
TEST_F(TestIbm7371, usesNativeDirectionForVerticalLabels)
{
    open();
    stream->output.clear();
    const gks::Text label{{25, 20}, {0, 10}, {-10, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;DI0,1;SI0.0150,0.0250;PA25,20;LBAB\x03PU;", stream->output);
}

TEST_F(TestIbm7371, reportsTheRotatedNativeLabelAdvance)
{
    open();
    const gks::Text label{{25, 20}, {0, 10}, {-10, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, coordinates, extent));

    EXPECT_FLOAT_EQ(38, extent.concat.y);
}
TEST_F(TestIbm7371, fillsARectangleWithPenSpacedSpans)
{
    open();
    stream->output.clear();
    const gks::FillArea box{{{10, 12}, {70, 12}, {70, 48}, {10, 48}}, {},
        GSOLID, 1, 1, {}, {}, {}, {}};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(0, stream->output.find("SP1;PA10,12;PD70,12;PU;"));
}

TEST_F(TestIbm7371, doesNotFillInThePaperColor)
{
    open();
    stream->output.clear();
    const gks::FillArea box{{{10, 12}, {70, 12}, {70, 48}, {10, 48}}, {},
        GSOLID, 1, 0, {}, {}, {}, {}};

    workstation->fillArea(box, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}
TEST_F(TestIbm7371, mergesReversedCellsWithIdenticalRealizedInk)
{
    open();
    stream->output.clear();
    workstation->setColor(2, {0, 0, 1});
    const gks::CellArray row{{{40, 60}, {10, 57}}, {3, 1}, 3, {1, 2, 0}, {}};

    workstation->cellArray(row, coordinates);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("SP1;PA20,59;PD39,59;PU;", stream->output);
}
class TestIbm7371Gks : public TestGKSOpen
{
protected:
    void openPlotter(bool duplex = false, bool penExchange = false)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            sink->duplex = duplex;
            stream = sink.get();
            gks::Ibm7371Options options;
            options.locator = duplex;
            options.penExchange = penExchange;
            return gks::openIbm7371WithSink(std::move(sink), gks::HpglPaper::A, options);
        });
        const Gint result = gopenws(wsId, nullptr, GWSTYPE_IBM7371);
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

    static constexpr Gint wsId = 41;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
};

TEST_F(TestIbm7371Gks, replaysUnsentDrawingWithTheNewViewport)
{
    openPlotter();
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit before{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &before));
    Gpoint line[]{{0, 0}, {0.5f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    Glimit after{0, 40, 0, 40};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &after));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("PD20,20;PU;"));
}

TEST_F(TestIbm7371, preservesAMarkedSheet)
{
    open();
    line({10, 20}, {30, 40});
    ASSERT_TRUE(workstation->update());
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
}

TEST_F(TestIbm7371, returnsThePenToItsStationOnClose)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("PU;SP0;", stream->output);
}
class TestIbm7371Connection : public testing::Test
{
protected:
    void TearDown() override
    {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    static constexpr char path[] = "ibm7371-capture.plt";
};

TEST_F(TestIbm7371Connection, opensAnExplicitDuplexEndpoint)
{
    std::ofstream endpoint(path, std::ios::binary);
    ASSERT_TRUE(endpoint);
    endpoint.close();
    const std::string connection = std::string("paper=A4:duplex:") + path;

    const std::unique_ptr<gks::Workstation> workstation = gks::openIbm7371(connection.c_str());

    ASSERT_TRUE(workstation);
    const std::optional<Gipoint> size = workstation->rasterSize();
    ASSERT_TRUE(size);
    EXPECT_EQ(10901, size->x);
}

TEST_F(TestIbm7371Connection, writesTheSharedInitializationToAFile)
{
    std::unique_ptr<gks::Workstation> workstation = gks::openIbm7371(path);
    ASSERT_TRUE(workstation);

    workstation.reset();
    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};

    EXPECT_EQ("IN;PU;PA;", output);
}
struct CreditReply
{
    std::string_view data;
    std::optional<std::size_t> expected;
};

void PrintTo(const CreditReply &reply, std::ostream *output)
{
    *output << testing::PrintToString(reply.data);
}

class TestIbm7371Credit : public testing::TestWithParam<CreditReply> {};

TEST_P(TestIbm7371Credit, decodesBoundedFamilyCredit)
{
    const CreditReply &reply = GetParam();

    const std::optional<std::size_t> credit = gks::parseHpglCredit(reply.data, 255);

    EXPECT_EQ(reply.expected, credit);
}

INSTANTIATE_TEST_SUITE_P(ReferenceReplies, TestIbm7371Credit, testing::Values(
    CreditReply{"255", 255}, CreditReply{"0", 0}, CreditReply{"256", std::nullopt},
    CreditReply{"3x", std::nullopt}, CreditReply{"", std::nullopt}));
TEST_F(TestIbm7371Gks, mapsAFrontPanelLocatorPointIntoWorldCoordinates)
{
    openPlotter(true);
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    stream->output.clear();
    stream->replies = {"0\r", "4\r", "25,60,0\r"};
    Gqloc locator{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &locator));

    ASSERT_EQ(GOK, locator.status);
    EXPECT_FLOAT_EQ(0.25f, locator.loc.position.x);
    EXPECT_FLOAT_EQ(0.60f, locator.loc.position.y);
    EXPECT_EQ("PU;PA50,50;DP;OS;OS;OD;DC;PU;", stream->output);
}

TEST_F(TestIbm7371, keepsNativeLocatorInputOutOfFileCaptures)
{
    open();

    EXPECT_EQ(nullptr, workstation->requestInput());
}
TEST_F(TestIbm7371, repositionsThePenAfterAFrontPanelRequest)
{
    open(gks::HpglPaper::A, {true});
    line({10, 20}, {30, 40});
    ASSERT_TRUE(workstation->update());
    stream->replies = {"4\r", "75,85,0\r"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->read().kind);
    input->end();
    stream->output.clear();

    line({30, 40}, {40, 50});
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("PA30,40;PD40,50;PU;", stream->output);
}

TEST_F(TestIbm7371, cancelsDigitizingAfterAMalformedPoint)
{
    open(gks::HpglPaper::A, {true});
    stream->output.clear();
    stream->replies = {"4\r", "1,2,7\r"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent event = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Failed, event.kind);
    EXPECT_EQ("PU;DP;OS;OD;DC;PU;", stream->output);
}
TEST_F(TestIbm7371, boundsAnUnansweredLocatorRequest)
{
    gks::Ibm7371Options options;
    options.locator = true;
    options.locatorTimeout = std::chrono::milliseconds::zero();
    open(gks::HpglPaper::A, options);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));

    const gks::InputEvent event = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Failed, event.kind);
}
struct Ibm7371Exchange
{
    Hp2393aStream &stream;
    std::vector<Gibm7371penstage> stages;
    bool acceptReplacement = true;

    static Gint confirm(Gibm7371penstage stage, const Gcobundl *ink, void *context)
    {
        EXPECT_NE(nullptr, ink);
        Ibm7371Exchange &exchange = *static_cast<Ibm7371Exchange *>(context);
        EXPECT_NE(std::string::npos, exchange.stream.output.find("PU;SP0;"));
        exchange.stages.push_back(stage);
        return stage != GIBM7371_REPLACE_PEN || exchange.acceptReplacement;
    }
};

TEST_F(TestIbm7371Gks, changesTheRealizedInkAfterOperatorAcknowledgement)
{
    openPlotter(true, true);
    Gcobundl blue{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    Ibm7371Exchange exchange{*stream};

    ASSERT_EQ(GERROR_NONE, gexchangeibm7371pen(wsId, &blue, Ibm7371Exchange::confirm, &exchange));

    const std::vector<Gibm7371penstage> order{GIBM7371_VERIFY_PARKED, GIBM7371_REPLACE_PEN};
    EXPECT_EQ(order, exchange.stages);
    Gcobundl realized{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));
    EXPECT_FLOAT_EQ(1.0f, realized.blue);
}

TEST_F(TestIbm7371Gks, preservesTheOriginalInkWhenReplacementIsDeclined)
{
    openPlotter(true, true);
    Gcobundl blue{0, 0, 1};
    Ibm7371Exchange exchange{*stream, {}, false};

    ASSERT_EQ(GERROR_NONE, gexchangeibm7371pen(wsId, &blue, Ibm7371Exchange::confirm, &exchange));

    Gcobundl realized{};
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));
    EXPECT_FLOAT_EQ(1.0f, realized.red);
}

TEST_F(TestIbm7371Gks, rejectsPenChangesForACapture)
{
    openPlotter();
    Gcobundl blue{0, 0, 1};
    Ibm7371Exchange exchange{*stream};

    const Gint status = gexchangeibm7371pen(wsId, &blue, Ibm7371Exchange::confirm, &exchange);

    EXPECT_EQ(GERROR_INVALID_CONNID, status);
}
TEST_F(TestIbm7371Connection, reportsTheConfiguredSecondInk)
{
    const std::string connection = std::string("ink=0033ff:") + path;
    const std::unique_ptr<gks::Workstation> workstation = gks::openIbm7371(connection.c_str());
    ASSERT_TRUE(workstation);
    Gcobundl color{};

    ASSERT_EQ(gks::ColorRead::Complete, workstation->readColors(2, 1, &color));

    EXPECT_FLOAT_EQ(1.0f, color.blue);
}
TEST_F(TestIbm7371, stopsWritingAfterAnInterruptedLocatorReply)
{
    open(gks::HpglPaper::A, {true});
    stream->replies = {"4\r", "25,6"};
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    ASSERT_EQ(gks::InputEventKind::Closed, input->read().kind);
    input->end();
    stream->output.clear();

    line({10, 20}, {30, 40});
    const bool updated = workstation->update();

    EXPECT_FALSE(updated);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestIbm7371, stopsWritingAfterAnInterruptedDrawingCommand)
{
    open();
    line({10, 20}, {30, 40});
    stream->failNextWrite = true;
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    line({20, 30}, {40, 50});
    const bool updated = workstation->update();

    EXPECT_FALSE(updated);
    EXPECT_TRUE(stream->output.empty());
}
TEST_F(TestIbm7371Gks, flushesDrawingAndMovesPenUpToTheInitialLocatorPoint)
{
    openPlotter(true);
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    const Gloc initial{0, {0.6f, 0.45f}};
    const Gdefloc setup{1, viewport, initial.position};
    ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
    Gpoint path[]{{0.1f, 0.1f}, {0.2f, 0.2f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, path));
    stream->output.clear();
    stream->replies = {"4\r", "30,70,0\r"};
    Gqloc locator{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &locator));

    EXPECT_EQ("SP1;PA10,10;PD20,20;PU;PU;PA60,45;DP;OS;OD;DC;PU;", stream->output);
}
} // namespace
