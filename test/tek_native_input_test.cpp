#include <TestGKSOpen.h>
#include <error.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <gks/gks.h>
#include <gks/tek.h>
#include <gks/tek4107.h>
#include <gks/tek_color_open.h>
#include <gks/tek4112.h>
#include <gks/tek4207.h>

#include <filesystem>
#include <fstream>
#include <ostream>

namespace
{
class TestTekNativeLocator : public TestGKSOpen,
    public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr Glimit echoArea{0, 95, 0, 95};
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            switch (GetParam())
            {
            case GWSTYPE_TEK4112: return gks::openTek4112WithSink(std::move(sink));
            case GWSTYPE_TEK4207: return gks::openTek4207WithSink(std::move(sink));
            default: return gks::openTek4107WithSink(std::move(sink));
            }
        });
        const Gint status = gopenws(wsId, nullptr, GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        TestGKSOpen::TearDown();
    }

    void initializeRubberBand()
    {
        Gloc initial{0, {0.25f, 0.5f}};
        Gdefloc setup{4, echoArea, initial.position};
        ASSERT_EQ(GERROR_NONE, ginitloc(wsId, 1, &initial, &setup));
        terminal->output.clear();
    }
};

TEST_P(TestTekNativeLocator, anchorsTheNativeRubberBand)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    terminal->reads = {"La  , ,Z"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIX0\x20\x60\x6c\x20\x46"));
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIR02\x1bIE01"));
}

TEST_P(TestTekNativeLocator, cancelsTheNativeRubberBand)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    terminal->reads = {"Z"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIR00"));
}

TEST_P(TestTekNativeLocator, leavesRubberBandDisabledWhenEchoIsOff)
{
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GREQUEST, GNOECHO));
    terminal->reads = {"a , ,"};
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bIR02"));
}

INSTANTIATE_TEST_SUITE_P(Keyboard, TestTekNativeLocator,
    testing::Values(GWSTYPE_TEK4107, GWSTYPE_TEK4112, GWSTYPE_TEK4207));

class TestTekNativeView : public TestTekNativeLocator
{
protected:
    Gint selectView(const Gteknativeview &view)
    {
        Gescin input{};
        input.workstation = {wsId, &view, sizeof(view)};
        return gescape(GESC_TEK_SET_NATIVE_VIEW, &input, 0, nullptr, nullptr);
    }

    Gteknativeview firstView{2, {0, 0}, {95, 95}, {0, 0}, {2047, 1535},
        1, 0, 2, 1, 1};
    Gteknativeview secondView{3, {0, 0}, {63, 63}, {2048, 0}, {4095, 1535},
        1, 0, 3, 1, 1};
};

TEST_P(TestTekNativeView, writesViewGeometryAndSurfaceAttributes)
{
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, selectView(firstView));

    const std::string commands = "\x1bRC2\x1bRW\x20\x60\x60\x20\x40"
        "\x20\x6f\x77\x20\x57\x1bRV\x20\x60\x60\x20\x40"
        "\x2b\x6f\x7f\x2f\x5f\x1bRA102\x1bRI211\x1bRN211";
    EXPECT_EQ((terminal_test::TerminalBytes{commands}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekNativeView, reselectsAViewWithoutReprogrammingItsSettings)
{
    ASSERT_EQ(GERROR_NONE, selectView(firstView));
    ASSERT_EQ(GERROR_NONE, selectView(secondView));
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, selectView(firstView));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bRC2"}), (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekNativeView, updatesOnlySurfaceVisibilityAndPriority)
{
    ASSERT_EQ(GERROR_NONE, selectView(firstView));
    firstView.visibility = 2;
    firstView.priority = 2;
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, selectView(firstView));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bRI212\x1bRN212"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekNativeView, writesTheSharedColorRepresentationToTheViewSurface)
{
    ASSERT_EQ(GERROR_NONE, selectView(secondView));
    terminal->output.clear();
    Gcobundl color{0.25f, 0.50f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, terminal->output.find("\x1bTG143"));
}

TEST_P(TestTekNativeView, mapsNativeLocatorInputToTheSelectedWindow)
{
    ASSERT_EQ(GERROR_NONE, selectView(firstView));
    ASSERT_NO_FATAL_FAILURE(initializeRubberBand());
    terminal->reads = {"La  , ,Z"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIV00"));
}

INSTANTIATE_TEST_SUITE_P(RasterViews, TestTekNativeView, testing::Values(GWSTYPE_TEK4207));

Gint setGinControls(Gint wsId, const Gtekgincontrols &request)
{
    Gescin input{};
    input.workstation = {wsId, &request, sizeof(request)};
    return gescape(GESC_TEK_SET_GIN_CONTROLS, &input, 0, nullptr, nullptr);
}

class TestTekGinControls : public TestTekNativeLocator {};

TEST_P(TestTekGinControls, emitsTheSpecifiedPickAperture)
{
    terminal->output.clear();
    const Gtekgincontrols request{GTEK_GIN_PICK_APERTURE, 24};

    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bIA" "A8"}), (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekGinControls, skipsAnUnchangedPickAperture)
{
    const Gtekgincontrols request{GTEK_GIN_PICK_APERTURE, 24};
    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));

    EXPECT_TRUE(terminal->output.empty());
}

TEST_P(TestTekGinControls, encodesTheTenPercentRgbCursor)
{
    terminal->output.clear();
    Gtekgincontrols request{GTEK_GIN_CURSOR_COLOR};
    request.cursorColor = {0.1f, 0.1f, 0.1f};

    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bTC:::"}), (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTekGinControls, encodesIndependentShiftedAndHighPressureSpeeds)
{
    terminal->output.clear();
    const Gtekgincontrols request{GTEK_GIN_CURSOR_SPEED, 0, 4, 8, 12};

    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bIJ" "4I8"}), (terminal_test::TerminalBytes{terminal->output}));
}

INSTANTIATE_TEST_SUITE_P(Series4200, TestTekGinControls, testing::Values(GWSTYPE_TEK4207));

class TestTekNativePick : public TestTekNativeLocator
{
protected:
    void addDetectableSegment(Gint segment, Gfloat y, Gint firstIdentifier, Gint secondIdentifier)
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
        ASSERT_EQ(GERROR_NONE, gsetpickid(firstIdentifier));
        Gpoint first[]{{0.1f, y}, {0.4f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
        ASSERT_EQ(GERROR_NONE, gsetpickid(secondIdentifier));
        Gpoint second[]{{0.6f, y}, {0.9f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gsetdet(segment, GDETECTABLE));
    }

    void drawResidentPicture()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_NO_FATAL_FAILURE(addDetectableSegment(100001, 0.25f, 0, 123));
        ASSERT_NO_FATAL_FAILURE(addDetectableSegment(200002, 0.75f, 101, 60001));
        ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    }
};

TEST_P(TestTekNativePick, labelsDistinctPrimitiveGroupsInEachResidentSegment)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_NO_FATAL_FAILURE(addDetectableSegment(100001, 0.25f, 0, 123));
    ASSERT_NO_FATAL_FAILURE(addDetectableSegment(200002, 0.75f, 101, 60001));
    terminal->output.clear();

    const Gint status = gredrawsegws(wsId);

    ASSERT_EQ(GERROR_NONE, status);
    const std::size_t first = terminal->output.find("\x1bMI2");
    ASSERT_NE(std::string::npos, first);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bMI2", first + 1));
}

TEST_P(TestTekNativePick, returnsTheResidentSegmentAndPrimitiveIdentity)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    terminal->reads = {"La  , ,  < ", " 2Z"};
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, result.status);
    EXPECT_EQ(200002, result.pick.segment);
    EXPECT_EQ(60001, result.pick.identifier);
}

TEST_P(TestTekNativePick, usesHostGeometryForAMixedPicture)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    Gpoint line[]{{0.1f, 0.5f}, {0.9f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    terminal->output.clear();
    terminal->reads = {"a , ,"};
    Gqpick result{};

    const Gint status = greqpick(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1b\x1a"));
}

TEST_P(TestTekNativePick, samplesTheMostRecentNativePick)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"La  , ,  <  2Z"};
    Gqpick report{};

    const Gint status = gsamplepick(wsId, 1, &report);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, report.status);
    EXPECT_EQ(60001, report.pick.identifier);
}

TEST_P(TestTekNativePick, preservesThePreviousSampleWhileAReportIsPending)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"La  , ,  <  2Z"};
    Gqpick initial{};
    ASSERT_EQ(GERROR_NONE, gsamplepick(wsId, 1, &initial));
    ASSERT_EQ(GP_OK, initial.status);
    Gqpick pending{};

    const Gint status = gsamplepick(wsId, 1, &pending);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GP_OK, pending.status);
    EXPECT_EQ(initial.pick.identifier, pending.pick.identifier);
}

TEST_P(TestTekNativePick, queuesTriggeredPickReportsInTerminalOrder)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GEVENT, GECHO));
    terminal->reads = {"La  , ,  <  2Lb  , ,  ;  1"};
    Gevent firstEvent{};
    Gevent secondEvent{};
    Gqpick first{};
    Gqpick second{};

    const Gint firstStatus = gawaitevent(0, &firstEvent);
    const Gint firstPickStatus = ggetpick(&first);
    const Gint secondStatus = gawaitevent(0, &secondEvent);
    const Gint secondPickStatus = ggetpick(&second);

    ASSERT_EQ(GERROR_NONE, firstStatus);
    ASSERT_EQ(GERROR_NONE, secondStatus);
    ASSERT_EQ(GERROR_NONE, firstPickStatus);
    ASSERT_EQ(GERROR_NONE, secondPickStatus);
    ASSERT_EQ(GP_OK, first.status);
    ASSERT_EQ(GP_OK, second.status);
    EXPECT_EQ(60001, first.pick.identifier);
    EXPECT_EQ(0, second.pick.identifier);
}

TEST_P(TestTekNativePick, reportsAnAuthoritativeNativeMiss)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"La  & )  0  0Z"};
    Gqpick report{};

    const Gint status = gsamplepick(wsId, 1, &report);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GP_NOPICK, report.status);
}

TEST_P(TestTekNativePick, rejectsAStaleNativeSegmentId)
{
    ASSERT_NO_FATAL_FAILURE(drawResidentPicture());
    ASSERT_EQ(GERROR_NONE, gsetpickmode(wsId, 1, GSAMPLE, GECHO));
    terminal->reads = {"La  , ,  >  1Z"};
    Gqpick report{};

    const Gint status = gsamplepick(wsId, 1, &report);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GP_NOPICK, report.status);
}

TEST(TestTekGinSelection, preservesAFilePassedAsANonDuplexConnection)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / "gks-test-native-gin-nonduplex.txt";
    const std::string contents{"preserve"};
    {
        std::ofstream output(path, std::ios::binary);
        output << contents;
        ASSERT_TRUE(output);
    }
    const std::string connection = "tek-gin:keyboard|" + path.string();

    const std::unique_ptr<gks::Workstation> workstation = gks::openTek4107(connection.c_str());

    EXPECT_EQ(nullptr, workstation);
    EXPECT_EQ(contents.size(), std::filesystem::file_size(path));

    std::filesystem::remove(path);
}

INSTANTIATE_TEST_SUITE_P(Hardware, TestTekNativePick,
    testing::Values(GWSTYPE_TEK4107, GWSTYPE_TEK4112, GWSTYPE_TEK4207));

struct TekGinSelection
{
    Gwstype type;
    gks::TekGinDevice device;
    const char *enable;
};

void PrintTo(const TekGinSelection &selection, std::ostream *stream)
{
    *stream << "workstation " << selection.type << ", GIN device "
        << static_cast<int>(selection.device);
}

class TestTekGinDevice : public TestGKSOpen,
    public testing::WithParamInterface<TekGinSelection>
{
protected:
    static constexpr Gint wsId = 17;
    static constexpr Glimit echoArea{0, 95, 0, 95};
    RequestByteStream *terminal = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            return gks::openTekColorWithGinDevice(std::move(sink), GetParam().type, GetParam().device);
        });
        const Gint status = gopenws(wsId, nullptr, GetParam().type);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void TearDown() override
    {
        EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        TestGKSOpen::TearDown();
    }
};

TEST_P(TestTekGinDevice, routesLocatorToTheSelectedNativeDevice)
{
    terminal->reads = {"La  , ,Z"};
    terminal->output.clear();
    Gqloc result{};

    const Gint status = greqloc(wsId, 1, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find(GetParam().enable));
}

INSTANTIATE_TEST_SUITE_P(Native, TestTekGinDevice, testing::Values(
    TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Keyboard, "\x1bIE01"},
    TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Tablet0, "\x1bIE81"},
    TekGinSelection{GWSTYPE_TEK4112, gks::TekGinDevice::Thumbwheels, "\x1bIE01"},
    TekGinSelection{GWSTYPE_TEK4205, gks::TekGinDevice::Mouse, "\x1bIE" "D01"}));

TEST(TestTekGinSelection, rejectsATabletOnThe4205)
{
    std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();

    const std::unique_ptr<gks::Workstation> workstation =
        gks::openTekColorWithGinDevice(std::move(sink), GWSTYPE_TEK4205, gks::TekGinDevice::Tablet0);

    EXPECT_EQ(nullptr, workstation);
}

class TestTekNativeStroke : public TestTekGinDevice {};

TEST_P(TestTekNativeStroke, finishesAStrokeOnRelease)
{
    Gdefstroke setup{1, echoArea, 16};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    terminal->reads = {"L1  , ,LJ  8 8LO  0 0", "Z"};
    Gpoint points[16]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, 16, &result);

    ASSERT_EQ(GERROR_NONE, status);
    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2, result.count);
}

TEST_P(TestTekNativeStroke, programsTheSymmetricIntegralDistanceFilter)
{
    Gdefstroke setup{1, echoArea, 16};
    setup.interval = {0.125f, 0.125f};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    terminal->reads = {"L1  , ,Z"};
    terminal->output.clear();
    Gpoint points[16]{};
    Gqstroke result{};

    const Gint status = greqstroke(wsId, 1, points, 16, &result);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIF:<0"));
}

TEST_P(TestTekNativeStroke, combinesNativeReportTimingWithGksDistance)
{
    Gdefstroke setup{1, echoArea, 16};
    setup.interval = {0.125f, 0.125f};
    ASSERT_EQ(GERROR_NONE, ginitstroke(wsId, 1, 0, nullptr, 0, &setup));
    Gtekgincontrols request{GTEK_GIN_STROKE_INTERVAL};
    request.strokeInterval = 2;
    ASSERT_EQ(GERROR_NONE, setGinControls(wsId, request));
    terminal->reads = {"L1  , ,Z"};
    terminal->output.clear();
    Gpoint points[16]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, 16, &result));

    EXPECT_NE(std::string::npos, terminal->output.find("\x1bIF:<2"));
}

INSTANTIATE_TEST_SUITE_P(Tablet, TestTekNativeStroke,
    testing::Values(TekGinSelection{GWSTYPE_TEK4107, gks::TekGinDevice::Tablet0, "\x1bIE81"}));
}
