#include <gks/wy370.h>
#include <gks/request_input.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <terminal_capture.h>
#include <hp_test_stream.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string_view>

namespace
{
class TestWy370Type : public TestGKSOpen {};

TEST_F(TestWy370Type, reportsTheVisibleRaster)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_WY370, &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(480, size.raster.y);
}

TEST_F(TestWy370Type, supportsOutputAndInput)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_WY370, &category));

    EXPECT_EQ(GOUTIN, category);
}

class TestWy370SpecialPoints : public terminal_test::TestTerminalCapture
{
protected:
    TestWy370SpecialPoints() : TestTerminalCapture(GWSTYPE_WY370) {}

    Gint setIntensity(Gint percent)
    {
        const Gwy370pointintensity request{percent};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_WY370_SET_POINT_INTENSITY, &input, 0, nullptr, nullptr);
    }

    void drawDot()
    {
        Gpoint origin{0, 0};
        ASSERT_EQ(GERROR_NONE, gpolymarker(1, &origin));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    }
};

TEST_F(TestWy370SpecialPoints, roundsIntermediateIntensityDownBelowTheVisibilityThreshold)
{
    ASSERT_EQ(GERROR_NONE, setIntensity(49));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawDot());

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(before).find("\x1b\x1c. ` @\x1f"));
}

TEST_F(TestWy370SpecialPoints, transmitsTheFirstVisibleIntensity)
{
    ASSERT_EQ(GERROR_NONE, setIntensity(50));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawDot());

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(before).find("\x1b\x1c/ ` @\x1f"));
}

TEST_F(TestWy370SpecialPoints, restoresOrdinaryPointPlot)
{
    ASSERT_EQ(GERROR_NONE, setIntensity(49));
    ASSERT_NO_FATAL_FAILURE(drawDot());
    ASSERT_EQ(GERROR_NONE, setIntensity(-1));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawDot());

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1c ` @\x1f"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

class TestWy370 : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran pixels{{0, 639, 0, 479}, {0, 639, 0, 479}};

    void open(gks::Wy370Options options = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = gks::openWy370WithSink(std::move(sink), options);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint start, Gpoint end, Gint type = GLN_SOLID,
        Gint color = 1, Gfloat width = 1)
    {
        workstation->polyline({start, end}, pixels, type, color, width, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

struct WyGraphAddress
{
    bool enhanced;
    const char *name;
    std::string_view coordinates;
};

void PrintTo(const WyGraphAddress &test, std::ostream *output)
{
    *output << test.name;
}

class TestWy370ShortGraph : public TestWy370,
    public testing::WithParamInterface<WyGraphAddress> {};

TEST_P(TestWy370ShortGraph, omitsUnchangedAddressFields)
{
    gks::Wy370Options options;
    options.twelveBit = GetParam().enhanced;
    ASSERT_NO_FATAL_FAILURE(open(options));
    stream->output.clear();

    line({0, 0}, {1, 0});

    const std::size_t start = stream->output.find('\x1d');
    ASSERT_NE(std::string::npos, start);
    EXPECT_EQ((terminal_test::TerminalBytes{std::string(GetParam().coordinates)}),
        (terminal_test::TerminalBytes{stream->output.substr(start + 1)}));
}

INSTANTIATE_TEST_SUITE_P(Widths, TestWy370ShortGraph, testing::Values(
    WyGraphAddress{false, "10-bit", " ` @B"},
    WyGraphAddress{true, "12-bit", " `` @b`A"}));

TEST_F(TestWy370, escapesDelInAShortenedAddress)
{
    gks::Wy370Options options;
    options.escapeDel = true;
    ASSERT_NO_FATAL_FAILURE(open(options));
    stream->output.clear();

    line({0, 18}, {0, 19});

    EXPECT_NE(std::string::npos, stream->output.find("\x1d } @\x1b?@"));
}


class TestWy370IncrementalPlot : public TestWy370
{
protected:
    void drawEdge()
    {
        workstation->polyline({{636, 41}, {637, 41}, {637, 42}, {637, 41}, {637, 42}, {637, 41}},
            pixels, GLN_SOLID, 49, 1, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestWy370IncrementalPlot, usesTekPointStepsAtTheVisibleRightEdge)
{
    ASSERT_NO_FATAL_FAILURE(open());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawEdge());

    EXPECT_EQ("\x1b[49;1x\x1d\"c?Z\\\x1ePDHDH\x1f", stream->output);
}

TEST_F(TestWy370IncrementalPlot, retainsTheForegroundAcrossTheModeChange)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(drawEdge());
    stream->output.clear();

    line({630, 40}, {639, 40}, GLN_SOLID, 49);

    EXPECT_EQ(0u, stream->output.find('\x1d'));
}

TEST_F(TestWy370IncrementalPlot, leavesIncrementalModeBeforeTheNextGinRequest)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(drawEdge());
    gks::RequestInput *input = workstation->requestInput();

    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR}));

    EXPECT_NE(std::string::npos, stream->output.find("\x1ePDHDH\x1f\x1b\x1a"));

    input->end();
}

TEST_F(TestWy370, entersAndRestoresTheAnsiPersonality)
{
    gks::Wy370Options options;
    options.personality = gks::Wy370Personality::Ansi;
    open(options);

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b[?38h\x1f\x1b\x60\x1f\x1b[?38l", stream->output);
}

TEST_F(TestWy370, entersTekFromTheAsciiPersonality)
{
    gks::Wy370Options options;
    options.personality = gks::Wy370Personality::Ascii;

    open(options);

    EXPECT_EQ("\x1b->\x1f\x1b\x60", stream->output);
}

TEST_F(TestWy370, restoresAlphaAfterAnInterruptedClear)
{
    open();
    stream->output.clear();
    stream->failNextWrite = true;

    ASSERT_FALSE(workstation->clear(GALWAYS));
    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b[6\x1f\x1f\x1b\x60\x1b[64;1x\x1b\x0c", stream->output);
}

class TestWy370AddressWidth : public TestWy370, public testing::WithParamInterface<bool> {};

TEST_P(TestWy370AddressWidth, keepsTheRasterSizeIndependentOfWireWidth)
{
    open({GetParam()});

    const std::optional<Gipoint> size = workstation->rasterSize();

    ASSERT_TRUE(size);
    EXPECT_EQ(640, size->x);
    EXPECT_EQ(480, size->y);
}

TEST_F(TestWy370, mapsTenBitVectorEndpointsToVisibleAddressLimits)
{
    open();
    stream->output.clear();

    line({0, 0}, {639, 479});

    EXPECT_EQ("\x1b[64;1x\x1d\x20\x60\x20\x40\x38\x6c\x3f\x5f", stream->output);
}

TEST_F(TestWy370, sendsTheExtraFieldInTwelveBitMode)
{
    open({true});
    stream->output.clear();

    line({0, 0}, {639, 479});

    EXPECT_EQ("\x1b[64;1x\x1d\x20\x60\x60\x20\x40\x38\x6f\x6d\x3f\x5f", stream->output);
}

TEST_F(TestWy370, escapesLowYDelWhenTheTerminalRequiresIt)
{
    gks::Wy370Options options;
    options.escapeDel = true;
    open(options);
    stream->output.clear();

    line({0, 19}, {639, 19});

    EXPECT_EQ("\x1b[64;1x\x1d\x20\x1b?\x20\x40\x1b?\x3f\x5f", stream->output);
}

TEST_F(TestWy370, selectsTheNearestFixedForegroundColorOnce)
{
    open();
    workstation->setColor(2, {0.99f, 0.01f, 0.0f});
    stream->output.clear();

    line({0, 0}, {20, 20}, GLN_SOLID, 2);
    line({20, 20}, {40, 40}, GLN_SOLID, 2);

    const std::string selector = "\x1b[49;1x";
    EXPECT_EQ(0, stream->output.find(selector));
    EXPECT_EQ(std::string::npos, stream->output.find(selector, selector.size()));
}

TEST_F(TestWy370, keepsTheForegroundWhileSelectingTheClearBackground)
{
    open();
    workstation->setColor(0, {0, 0, 1});
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b[64;4x\x1b\x0c", stream->output);
}

TEST_F(TestWy370, usesNativeDashCommandsForSinglePixelVectors)
{
    open();
    stream->output.clear();

    line({0, 0}, {40, 30}, GLN_DASHED);

    EXPECT_EQ(1, std::count(stream->output.begin(), stream->output.end(), '\x1d'));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "c"));
}

TEST_F(TestWy370, rasterizesWideLinesUsingSolidSpans)
{
    open();
    stream->output.clear();

    line({10, 20}, {20, 20}, GLN_SOLID, 1, 3);

    EXPECT_EQ(3, std::count(stream->output.begin(), stream->output.end(), '\x1d'));
}

TEST_F(TestWy370, pointPlotsADotInTenBitAddressing)
{
    open();
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0, 0}, pixels, nullptr, GMK_DOT, 1, 49, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b[49;1x\x1c\x20\x60\x20\x40\x1f", stream->output);
}

TEST_F(TestWy370, clipsDotsBeforeSendingPointPlot)
{
    open();
    stream->output.clear();
    const Glimit clip{1, 20, 1, 20};

    const bool drawn = workstation->drawMarker({0, 0}, pixels, &clip, GMK_DOT, 1, 49, 0);
    ASSERT_TRUE(workstation->update());

    EXPECT_FALSE(drawn);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestWy370, leavesNonDotMarkersToTheVectorRenderer)
{
    open();

    const bool drawn = workstation->drawMarker({10, 10}, pixels, nullptr, GMK_PLUS, 1, 49, 2);

    EXPECT_FALSE(drawn);
}

class TestWy370Alpha : public TestWy370, public testing::WithParamInterface<std::pair<int, int>> {};

TEST_P(TestWy370Alpha, emitsTheMatchingAlphaSize)
{
    open();
    stream->output.clear();
    const Gfloat height = static_cast<Gfloat>(GetParam().first);
    const gks::Text label{{40, 40}, {height, 0}, {0, height}, "WY", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    const std::string size{'\x1b', static_cast<char>(GetParam().second)};
    EXPECT_NE(std::string::npos, stream->output.find(size));
    EXPECT_EQ("WY", stream->output.substr(stream->output.size() - 2));
}

TEST_F(TestWy370, measuresTheSelectedNativeAlphaCell)
{
    open();
    const gks::Text label{{40, 40}, {8, 0}, {0, 8}, "WY", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    Gextent extent{};

    ASSERT_TRUE(workstation->textExtent(label, pixels, extent));

    EXPECT_FLOAT_EQ(50, extent.concat.x);
}

TEST_F(TestWy370, usesStrokesWhenAlphaTextCannotFitTheClip)
{
    open();
    stream->output.clear();
    const gks::Text label{{40, 40}, {8, 0}, {0, 8}, "WY", Glimit{40, 45, 40, 50},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};

    workstation->drawText(label, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, stream->output.find("WY"));
}

INSTANTIATE_TEST_SUITE_P(AlphaLayouts, TestWy370Alpha,
    testing::Values(std::pair<int, int>{8, ':'}, std::pair<int, int>{13, '8'}));

TEST_F(TestWy370, fillsWithTheRequestedIndexedColor)
{
    open();
    stream->output.clear();
    const gks::FillArea area{{{10, 10}, {15, 10}, {15, 15}, {10, 15}}, {},
        GSOLID, 1, 49, {}, {}, {}, {}};

    workstation->fillArea(area, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b[49;1x"));
}

TEST_F(TestWy370, includesBackgroundCellsInIndexedRendering)
{
    open();
    stream->output.clear();
    const gks::CellArray array{{{0, 2}, {4, 0}}, {2, 1}, 2, {49, 0}, {}};

    workstation->cellArray(array, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b[1;1x"));
}

TEST_F(TestWy370, doesNotChangeColorForCellsOutsideTheClip)
{
    open();
    stream->output.clear();
    const gks::CellArray array{{{0, 2}, {4, 0}}, {2, 1}, 2, {49, 0}, Glimit{5, 10, 5, 10}};

    workstation->cellArray(array, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestWy370, mapsFragmentedGinFromTenBitAddressesInTwelveBitMode)
{
    open({true});
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR}));
    stream->replies = {"q?", "?8", ","};

    const gks::InputEvent result = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, result.kind);
    EXPECT_FLOAT_EQ(639, result.position.x);
    EXPECT_FLOAT_EQ(479, result.position.y);

    input->end();
}

TEST_F(TestWy370, usesTheRightMouseButtonToFinishAStroke)
{
    gks::Wy370Options options;
    options.terminator = gks::TekGinTerminator::Cr;
    open(options);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_STROKE}));
    stream->output.clear();
    stream->replies = {"\xf0    \r", "\xf1!!  \r"};
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    const gks::InputEvent result = input->read();

    EXPECT_EQ(gks::InputEventKind::Trigger, result.kind);
    EXPECT_EQ("\x1f\x1b\x1a\x1f", stream->output);

    input->end();
}

TEST_F(TestWy370, clearsGinBypassAfterCtrlC)
{
    open();
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input->begin({GECHO, {}, {}, GFN_REQUEST_LOCATOR}));
    stream->output.clear();
    stream->replies = {"\x03"};

    const gks::InputEvent result = input->read();
    input->end();

    EXPECT_EQ(gks::InputEventKind::Break, result.kind);
    EXPECT_EQ("\x1f", stream->output);
}

TEST_F(TestWy370, samplesAFragmentedGinPositionWithoutAKey)
{
    open();
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    stream->output.clear();
    stream->replies = {"??", "8,"};

    const gks::InputEvent result = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, result.kind);
    EXPECT_FLOAT_EQ(639, result.position.x);
    EXPECT_FLOAT_EQ(479, result.position.y);
    EXPECT_EQ("\x1b\x1a\x1b\x05", stream->output);

    input->stopContinuousInput();
}

TEST_F(TestWy370, leavesTheKeyedReportAfterACursorInquiry)
{
    open();
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    stream->replies = {"    q??8,"};
    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);

    const gks::InputEvent result = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, result.kind);
    EXPECT_FLOAT_EQ(639, result.position.x);

    input->stopContinuousInput();
}

TEST_F(TestWy370, rearmsGinAfterOutputInterruptsAnOutstandingInquiry)
{
    open();
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    line({0, 0}, {20, 20});
    stream->output.clear();
    input->selectPollDevice(GFN_REQUEST_LOCATOR);

    const gks::InputEvent result = input->poll();

    EXPECT_EQ(gks::InputEventKind::Idle, result.kind);
    EXPECT_EQ("\x1b\x1a", stream->output);

    input->stopContinuousInput();
}

TEST_F(TestWy370, rearmsAnEventCursorAfterOutput)
{
    open();
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);
    line({0, 0}, {20, 20});
    stream->output.clear();
    stream->replies = {"q??8,"};

    const gks::InputEvent result = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, result.kind);
    EXPECT_EQ("\x1b\x1a\x1f", stream->output);

    input->stopContinuousInput();
}

class TestWy370Gks : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 24;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            return gks::openWy370WithSink(std::move(sink));
        });
        const Gint opened = gopenws(wsId, nullptr, GWSTYPE_WY370);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
        stream->output.clear();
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
};

TEST_F(TestWy370Gks, reportsTheNominalColorOfTheNearestSelector)
{
    Gcobundl requested{0.99f, 0.01f, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_EQ(1, realized.red);
    EXPECT_EQ(0, realized.green);
    EXPECT_EQ(0, realized.blue);
}

TEST_F(TestWy370Gks, echoesStringEditsWhenRequested)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GREQUEST, GECHO));
    stream->replies = {"ax\bb\r"};
    Gchar value[8]{};
    Gistat status{};

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));

    EXPECT_NE(std::string::npos, stream->output.find("ab"));
}

TEST_F(TestWy370Gks, suppressesStringEchoWhenRequested)
{
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GREQUEST, GNOECHO));
    stream->replies = {"ab\r"};
    Gchar value[8]{};
    Gistat status{};

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));

    EXPECT_EQ(std::string::npos, stream->output.find("ab"));
}

TEST_F(TestWy370Gks, replaysRetainedVectorsWhenTheRealizedColorChanges)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint path[]{{0, 0}, {1, 1}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, path));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();
    Gcobundl red{1, 0, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &red));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b[49;1x"));
}

struct Wy370InputCase
{
    Giclass type;
    const char *name;
    Gint (*setMode)(Gint wsId, Gint device, Gimode mode, Gesw echo);
    const char *keys;
};

void PrintTo(const Wy370InputCase &input, std::ostream *output)
{
    *output << input.name;
}

class TestWy370Input : public TestWy370Gks, public testing::WithParamInterface<Wy370InputCase>
{
protected:
    void enqueue(Gimode mode)
    {
        const Wy370InputCase &input = GetParam();
        if (input.type == GPICK)
        {
            ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
            ASSERT_EQ(GERROR_NONE, gcreateseg(1));
            Gpoint path[]{{0, 0}, {1, 1}};
            ASSERT_EQ(GERROR_NONE, gpolyline(2, path));
            ASSERT_EQ(GERROR_NONE, gcloseseg());
            ASSERT_EQ(GERROR_NONE, gsetdet(1, GDETECTABLE));
        }
        ASSERT_EQ(GERROR_NONE, input.setMode(wsId, 1, mode, GECHO));
        if (input.keys)
        {
            const std::string keys(input.keys);
            stream->replies = {mode == GSAMPLE ? keys : keys + '\r'};
            return;
        }
        const std::string reply = mode == GSAMPLE ? ", ,'"
            : "., ,'";
        stream->replies.push_back(reply.substr(0, 1));
        stream->replies.push_back(reply.substr(1));
    }

    bool requestedMeasure(Giclass type)
    {
        switch (type)
        {
        case GLOCATOR:
        {
            Gqloc value{};
            return greqloc(wsId, 1, &value) == GERROR_NONE && value.status == GOK
                && value.loc.position.x > 0.4f;
        }
        case GISTROKE:
        {
            Gpoint point[2]{};
            Gqstroke value{};
            return greqstroke(wsId, 1, point, 2, &value) == GERROR_NONE
                && value.status == GOK && value.count == 1;
        }
        case GVALUATOR:
        {
            Gqval value{};
            return greqval(wsId, 1, &value) == GERROR_NONE
                && value.status == GOK && value.value == 0.25f;
        }
        case GCHOICE:
        {
            Gchoice value{};
            return greqchoice(wsId, 1, &value) == GERROR_NONE && value.choice == 3;
        }
        case GPICK:
        {
            Gqpick value{};
            return greqpick(wsId, 1, &value) == GERROR_NONE
                && value.status == GP_OK && value.pick.segment == 1;
        }
        case GISTRING:
        {
            char value[3]{};
            Gistat status{};
            return greqstring(wsId, 1, value, sizeof(value), &status) == GERROR_NONE
                && status == GOK && std::string_view(value) == "ab";
        }
        default:
            return false;
        }
    }

    bool sampledMeasure(Giclass type)
    {
        switch (type)
        {
        case GLOCATOR:
        {
            Gloc value{};
            return gsampleloc(wsId, 1, &value) == GERROR_NONE && value.position.x > 0.4f;
        }
        case GISTROKE:
        {
            Gpoint point[2]{};
            Gqstroke value{};
            return gsamplestroke(wsId, 1, point, 2, &value) == GERROR_NONE && value.count == 1;
        }
        case GVALUATOR:
        {
            Gfloat value{};
            return gsampleval(wsId, 1, &value) == GERROR_NONE && value == 0.25f;
        }
        case GCHOICE:
        {
            Gchoice value{};
            return gsamplechoice(wsId, 1, &value) == GERROR_NONE && value.choice == 3;
        }
        case GPICK:
        {
            Gqpick value{};
            return gsamplepick(wsId, 1, &value) == GERROR_NONE
                && value.status == GP_OK && value.pick.segment == 1;
        }
        case GISTRING:
        {
            char value[3]{};
            return gsamplestring(wsId, 1, value, sizeof(value)) == GERROR_NONE
                && std::string_view(value) == "ab";
        }
        default:
            return false;
        }
    }
};

TEST_P(TestWy370Input, requestsTheLogicalMeasure)
{
    enqueue(GREQUEST);

    EXPECT_TRUE(requestedMeasure(GetParam().type));
}

TEST_P(TestWy370Input, samplesTheLogicalMeasure)
{
    enqueue(GSAMPLE);

    EXPECT_TRUE(sampledMeasure(GetParam().type));
}

TEST_P(TestWy370Input, queuesTheSubscribedClass)
{
    enqueue(GEVENT);
    Gevent event{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));

    EXPECT_EQ(GetParam().type, event.inputClass);
}

INSTANTIATE_TEST_SUITE_P(Classes, TestWy370Input, testing::Values(
    Wy370InputCase{GLOCATOR, "Locator", gsetlocmode, nullptr},
    Wy370InputCase{GISTROKE, "Stroke", gsetstrokemode, nullptr},
    Wy370InputCase{GVALUATOR, "Valuator", gsetvalmode, "0.25"},
    Wy370InputCase{GCHOICE, "Choice", gsetchoicemode, "3"},
    Wy370InputCase{GPICK, "Pick", gsetpickmode, nullptr},
    Wy370InputCase{GISTRING, "String", gsetstringmode, "ax\b" "b"}),
    [](const testing::TestParamInfo<Wy370InputCase> &info) { return info.param.name; });


TEST_F(TestWy370Type, advertisesTheNativeLongDashStyle)
{
    Gint styles[8]{};
    Glnfac facilities{};
    facilities.types.integers = styles;
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GWSTYPE_WY370, 8, &count, &facilities));

    EXPECT_NE(styles + count, std::find(styles, styles + count, GLN_LONG_DASHED));
}

TEST_F(TestWy370, keepsTheSelectedForegroundAcrossAPlainClear)
{
    open();
    line({0, 0}, {20, 20}, GLN_SOLID, 49);
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b\x0c", stream->output);
}

TEST_F(TestWy370, keepsTheSelectedLineStyleAcrossAKeyboardRequest)
{
    open();
    line({0, 0}, {20, 20}, GLN_DASHED);
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input->begin({GNOECHO, {}, {}, GFN_REQUEST_STRING}));
    input->end();
    stream->output.clear();

    line({20, 20}, {40, 40}, GLN_DASHED);

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b" "c"));
}

TEST_F(TestWy370, plotsOnePixelCellsWithoutDependingOnZeroLengthVectors)
{
    open();
    stream->output.clear();
    const gks::CellArray cell{{{0, 1}, {1, 0}}, {1, 1}, 1, {49}, {}};

    workstation->cellArray(cell, pixels);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find('\x1c'));
}

TEST(TestWy370Connection, capturesConfiguredOutputInAFile)
{
    const std::filesystem::path path = "terminal-capture-wy370.bin";
    struct Cleanup
    {
        const std::filesystem::path &path;
        ~Cleanup()
        {
            std::error_code result;
            std::filesystem::remove(path, result);
        }
    } cleanup{path};

    std::unique_ptr<gks::Workstation> ws =
        gks::openWy370("ansi:tek12:escape-del:terminal-capture-wy370.bin");
    ASSERT_TRUE(ws);
    EXPECT_FALSE(ws->supportsInteractiveInput());
    ASSERT_TRUE(ws->close());
    ws.reset();
    std::ifstream capture(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(capture),
        std::istreambuf_iterator<char>()};

    EXPECT_EQ("\x1b[?38h\x1f\x1b\x60\x1f\x1b[?38l", bytes);
}

INSTANTIATE_TEST_SUITE_P(TekCoordinates, TestWy370AddressWidth, testing::Bool());
} // namespace
