#include <gks/hp2623a.h>
#include <gks/hp2627a.h>
#include <gks/hp262x.h>

#include <TestGKSOpen.h>
#include <error.h>
#include <hp_test_stream.h>
#include <hp_vector_capture.h>
#include <input_event_test.h>
#include <terminal_capture.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <utility>

namespace
{
class TestHp262xPackedVector : public testing::TestWithParam<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        workstation = GetParam() == GWSTYPE_HP2623A
            ? gks::openHp2623aWithSink(std::move(sink)) : gks::openHp2627aWithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
        stream->output.clear();
    }

    void draw()
    {
        const Gint color = GetParam() == GWSTYPE_HP2627A ? 3 : 1;
        workstation->polyline(points, transform, GLN_SOLID, color, 1, nullptr);
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 400, 0, 350}, {0, 400, 0, 350}};
    const std::vector<Gpoint> points{{360, 180}, {348, 186}};
};

TEST_P(TestHp262xPackedVector, transmitsThePackedVectorStream)
{
    draw();

    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pia+(%4j4&Z"));
}

TEST_P(TestHp262xPackedVector, restartsFromAnAbsolutePointAfterAnInterruptedWrite)
{
    stream->failNextWrite = true;
    draw();
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    draw();
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pia+(%4j4&Z"));
}

INSTANTIATE_TEST_SUITE_P(Monochrome, TestHp262xPackedVector, testing::Values(GWSTYPE_HP2623A));
INSTANTIATE_TEST_SUITE_P(Color, TestHp262xPackedVector, testing::Values(GWSTYPE_HP2627A));


class TestHp262xRasterOperation : public terminal_test::TestTerminalCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestHp262xRasterOperation() : TestTerminalCapture(GetParam()) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    void drawCell()
    {
        Grect cell{{0.2f, 0.35f}, {0.3f, 0.25f}};
        Gidim dimensions{1, 1};
        Gint ink = 1;
        ASSERT_EQ(GERROR_NONE, gcellarray(&cell, &dimensions, &ink));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }

    Gint apply(const Ghp262xrasterop &request)
    {
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_HP262X_RASTER_OPERATION, &input, 0, nullptr, nullptr);
    }

    static constexpr Gpoint sample{0.25f, 0.30f};
    static constexpr Gipoint lower{22, 28};
    static constexpr Gipoint upper{27, 33};
};

TEST_P(TestHp262xRasterOperation, erasesOnlyTheSelectedRectangle)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    const Gpoint untouched{0.21f, 0.30f};
    Gint pixel = -1;

    ASSERT_EQ(GERROR_NONE, apply({lower, upper, GHP262X_ERASE}));

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &pixel));
    EXPECT_EQ(0, pixel);
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &untouched, &pixel));
    EXPECT_NE(0, pixel);
}

TEST_P(TestHp262xRasterOperation, complementsEveryNativePlaneInTheRectangle)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    Gint before = -1;
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &before));
    Gint after = -1;

    ASSERT_EQ(GERROR_NONE, apply({lower, upper, GHP262X_COMPLEMENT}));

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &after));
    EXPECT_EQ(before ^ (GetParam() == GWSTYPE_HP2623A ? 1 : 7), after);
}

TEST_P(TestHp262xRasterOperation, rejectsARegionOutsideGraphicsMemory)
{
    const Ghp262xrasterop request{{0, 0}, {9999, 20}, GHP262X_ERASE};
    const std::size_t before = readOutput().bytes.size();

    const Gint status = apply(request);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(Hp262x, TestHp262xRasterOperation,
    testing::Values(GWSTYPE_HP2623A, GWSTYPE_HP2627A));

struct Hp2627aStatusCase
{
    gks::hp2627a::Report report;
    const char *command;
    const char *payload;
};

void PrintTo(const Hp2627aStatusCase &testCase, std::ostream *output)
{
    *output << testCase.command;
}

class TestHp2627aStatus : public testing::TestWithParam<Hp2627aStatusCase> {};

TEST_P(TestHp2627aStatus, acceptsTheDocumentedSplitReply)
{
    Hp2393aStream stream;
    stream.duplex = true;
    const Hp2627aStatusCase report = GetParam();
    stream.replies = {report.payload, "\r", "\n"};

    const bool valid = gks::hp2627a::checkStatus(stream, report.report, {"\r\n", true});

    ASSERT_TRUE(valid);
    EXPECT_EQ(std::string(report.command) + "\x11\r", stream.output);
}

TEST_P(TestHp2627aStatus, rejectsExtraFieldsAndReleasesEcho)
{
    Hp2393aStream stream;
    stream.duplex = true;
    const Hp2627aStatusCase report = GetParam();
    stream.replies = {std::string(report.payload) + ",8\x1e"};

    const bool valid = gks::hp2627a::checkStatus(stream, report.report, {"\x1e", false});

    EXPECT_FALSE(valid);
    EXPECT_EQ(std::string(report.command) + "\r", stream.output);
}

INSTANTIATE_TEST_SUITE_P(Reports, TestHp2627aStatus, testing::Values(
    Hp2627aStatusCase{gks::hp2627a::Report::Identity, "\x1b*s1^", "2627A"},
    Hp2627aStatusCase{gks::hp2627a::Report::Display, "\x1b*s5^",
        "+00000,+00000,+00511,+00389,00002.,00002."},
    Hp2627aStatusCase{gks::hp2627a::Report::Capabilities, "\x1b*s6^",
        "3,8,2,2,1,0,0,1,1,1,1,2,0,0,0,0,"},
    Hp2627aStatusCase{gks::hp2627a::Report::Shading, "\x1b*s11^", "2,8,8,"}));

class TestHp2627aType : public TestGKSOpen {};

TEST_F(TestHp2627aType, advertisesAFixedColorRaster)
{
    Gdspsize size{};

    const Gint result = ginqdisplaysize(GWSTYPE_HP2627A, &size);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(512, size.raster.x);
    EXPECT_EQ(390, size.raster.y);
}

TEST_F(TestHp2627aType, advertisesEightColors)
{
    Gint count = 0;
    Gcofac facilities{};

    const Gint result = ginqcolorfacil(GWSTYPE_HP2627A, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(8, facilities.colors);
}

class TestHp2627aOpen : public TestGKSOpen
{
protected:
    static constexpr Gint wsId = 21;
    Hp2393aStream *stream = nullptr;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return gks::openHp2627aWithSink(std::move(sink));
        });
        const Gint result = gopenws(wsId, nullptr, GWSTYPE_HP2627A);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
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

TEST_F(TestHp2627aOpen, realizesTheNearestFixedColor)
{
    Gcobundl request{0.9f, 0.1f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &request));
    Gcobundl realized{};

    const Gint result = ginqcolorrepvalue(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(1.0f, realized.red);
    EXPECT_EQ(0.0f, realized.green);
    EXPECT_EQ(1.0f, realized.blue);
}

TEST_F(TestHp2627aOpen, retainsTheRequestedColor)
{
    Gcobundl request{0.2f, 0.3f, 0.4f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 6, &request));
    Gcobundl stored{};

    const Gint result = ginqcolorrepvalue(wsId, 6, GSET, &stored);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(request.red, stored.red);
    EXPECT_EQ(request.green, stored.green);
    EXPECT_EQ(request.blue, stored.blue);
}

TEST_F(TestHp2627aType, reportsTheFixedBluePen)
{
    Gcobundl color{};

    const Gint result = ginqpredcolorrep(GWSTYPE_HP2627A, 4, &color);

    ASSERT_EQ(GERROR_NONE, result);
    EXPECT_EQ(0.0f, color.red);
    EXPECT_EQ(0.0f, color.green);
    EXPECT_EQ(1.0f, color.blue);
}

class TestHp2627a : public testing::Test
{
protected:
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        sink->duplex = true;
        stream = sink.get();
        workstation = gks::openHp2627aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
    }
};

TEST_F(TestHp2627a, opensTheGraphicsDisplayOnDuplexConnections)
{
    EXPECT_EQ("\x1b*dC", stream->output);
}

TEST_F(TestHp2627a, clearsWithColoredImageControlWhenTheBackgroundChanges)
{
    workstation->setColor(0, {0, 0, 1});
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b*e4B", stream->output);
}

TEST_F(TestHp2627a, reusesTheSelectedBackgroundOnClear)
{
    workstation->setColor(0, {0, 0, 1});
    ASSERT_TRUE(workstation->clear(GALWAYS));
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b*d4A", stream->output);
}

TEST_F(TestHp2627a, reselectsTheBackgroundAfterAFailedClear)
{
    workstation->setColor(0, {0, 0, 1});
    stream->failNextWrite = true;
    ASSERT_FALSE(workstation->clear(GALWAYS));
    stream->output.clear();

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_EQ("\x1b*dC\x1b*e4B", stream->output);
}

class TestHp2627aNativeEcho : public TestHp2627a
{
protected:
    gks::RequestInput *input = nullptr;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2627a::SetUp());
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    gks::InputPrompt locator(Gesw echo = GECHO) const
    {
        return {echo, {0, 511, 0, 389}, {}, GFN_REQUEST_LOCATOR,
            false, GREQUEST, Gpoint{12, 34}, 0, 4};
    }
};

TEST_F(TestHp2627aNativeEcho, enablesTheNativeLineWithThePenRaisedAtTheAnchor)
{
    const gks::InputPrompt prompt = locator();

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pfa12,34Z\x1b*pA\x1b*dM"));
}

TEST_F(TestHp2627aNativeEcho, doesNotArmTheNativeLineWithoutEcho)
{
    const gks::InputPrompt prompt = locator(GNOECHO);

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b*d12,34O\x1b*dL", stream->output);
}

TEST_F(TestHp2627aNativeEcho, erasesTheNativeLineAfterSelection)
{
    stream->replies = {"+00040,+00024,046\r"};
    ASSERT_TRUE(input->begin(locator()));
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1b*dN\x1b*dL", stream->output);
}

TEST_F(TestHp2627aNativeEcho, disablesAnUncertainPreviewDuringWriteRecovery)
{
    stream->failNextWrite = true;
    stream->acceptedBeforeFailure = 28;
    ASSERT_FALSE(input->begin(locator()));
    stream->output.clear();

    input->end();

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*dN\x1b*dL"));
}

class TestHp262xTablet : public testing::TestWithParam<Gwstype>
{
protected:
    void open(std::deque<std::string> replies, gks::hp2393a::StatusFormat format = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = std::move(replies);
        workstation = GetParam() == GWSTYPE_HP2623A
            ? gks::openHp2623aWithSink(std::move(sink), format, true)
            : gks::openHp2627aWithSink(std::move(sink), format, true);
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
    }

    static gks::InputPrompt prompt(GFunction function = GFN_REQUEST_LOCATOR)
    {
        return {GECHO, {0, 511, 0, 389}, {}, function};
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
};

TEST_P(TestHp262xTablet, selectsSynchronousDefaultsForAnIdentifiedTablet)
{
    ASSERT_NO_FATAL_FAILURE(open({"1", "\r", "\n"}, {"\r\n", true}));

    const std::string output = stream->output;

    EXPECT_EQ("\x1b*s32^\x11\r\x1b*dC\x1b*j1A", output);
}

TEST_P(TestHp262xTablet, mapsTheDocumentedSplitPenPosition)
{
    ASSERT_NO_FATAL_FAILURE(open({"1\x1e"}, {"\x1e", false}));
    stream->replies = {"+00105,", "+00040,128", "\x1e"};
    ASSERT_TRUE(input->begin(prompt()));

    const gks::InputEvent position = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(105, position.position.x);
    EXPECT_EQ(40, position.position.y);

    input->end();
}

TEST_P(TestHp262xTablet, triggersTheLocatorOnceAfterThePosition)
{
    ASSERT_NO_FATAL_FAILURE(open({"1\r"}));
    stream->replies = {"+00105,+00040,128\r"};
    ASSERT_TRUE(input->begin(prompt()));
    ASSERT_EQ(gks::InputEventKind::Position, input->read().kind);

    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_EQ(gks::InputEventKind::Closed, input->read().kind);

    input->end();
}

TEST_P(TestHp262xTablet, rearmsStrokePointsUntilTheKeyboardCompletesTheStroke)
{
    ASSERT_NO_FATAL_FAILURE(open({"1\r"}));
    stream->replies = {"}+00105,+00040,128\r", "}+00108,+00050,128\r",
        "+00110,+00052,046\r"};
    ASSERT_TRUE(input->begin(prompt(GFN_REQUEST_STROKE)));

    const gks::InputEvent first = input->read();
    const gks::InputEvent second = input->read();
    const gks::InputEvent last = input->read();
    const gks::InputEvent trigger = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, first.kind);
    EXPECT_EQ(gks::InputEventKind::Position, second.kind);
    EXPECT_EQ(gks::InputEventKind::Position, last.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_NE(std::string::npos, stream->output.find(
        "\x1b*j1D\x1b*s4^\x11\r\x1b*s4^\x11\r\x1b*s4^\x11\r"))
        << testing::PrintToString(stream->output);

    input->end();
}

TEST_P(TestHp262xTablet, resumesAPartialEventOnTheNextPoll)
{
    ASSERT_NO_FATAL_FAILURE(open({"1\r\n"}, {"\r\n", false}));
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GECHO));
    gks::InputPrompt locator = prompt();
    locator.continuous = true;
    locator.mode = GEVENT;
    input->setContinuousPrompt(locator);
    stream->replies = {"+00105,+00040,128\r"};
    ASSERT_EQ(gks::InputEventKind::Idle, input->poll().kind);

    stream->replies = {"\n"};
    const gks::InputEvent position = input->poll();
    const gks::InputEvent trigger = input->poll();

    EXPECT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(gks::InputEventKind::Trigger, trigger.kind);
    EXPECT_EQ(GFN_REQUEST_LOCATOR, trigger.target);

    input->stopContinuousInput();
}

TEST_P(TestHp262xTablet, retainsKeyboardLocationWhenNoTabletIsAttached)
{
    ASSERT_NO_FATAL_FAILURE(open({"0\r"}));
    stream->replies = {"+00105,+00040,128\r", "+00012,+00034,046\r"};
    ASSERT_TRUE(input->begin(prompt()));

    const gks::InputEvent position = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, position.kind);
    EXPECT_EQ(12, position.position.x);
    EXPECT_EQ(34, position.position.y);
    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*j1A"));

    input->end();
}

TEST_P(TestHp262xTablet, suspendsTabletTrackingDuringNativeLabels)
{
    ASSERT_NO_FATAL_FAILURE(open({"1\r"}));
    const gks::Text label{{0.5f, 0.5f}, {0, 0.07f}, {-0.07f, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 1, 1, 0};
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    stream->output.clear();

    workstation->drawText(label, transform);
    ASSERT_TRUE(workstation->update());

    const std::string &output = stream->output;
    const std::size_t offline = output.find("\x1b*j0A");
    const std::size_t text = output.find("\x1b*lAB\r", offline);
    ASSERT_NE(std::string::npos, text) << testing::PrintToString(output);
    EXPECT_EQ(text + std::string_view("\x1b*lAB\r").size(), output.find("\x1b*j1A", text))
        << testing::PrintToString(output);
}

INSTANTIATE_TEST_SUITE_P(Tablet, TestHp262xTablet,
    testing::Values(GWSTYPE_HP2623A, GWSTYPE_HP2627A),
    [](const testing::TestParamInfo<Gwstype> &info) -> std::string
    {
        return info.param == GWSTYPE_HP2623A ? "HP2623A" : "HP2627A";
    });

class TestHp262xHostEcho : public testing::TestWithParam<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        workstation = GetParam() == GWSTYPE_HP2623A
            ? gks::openHp2623aWithSink(std::move(sink))
            : gks::openHp2627aWithSink(std::move(sink));
        ASSERT_TRUE(workstation);
        input = workstation->requestInput();
        ASSERT_NE(nullptr, input);
        stream->output.clear();
    }

    static gks::InputPrompt locator(Gesw echo = GECHO, Gint pet = 4)
    {
        return {echo, {10, 24, 30, 45}, {}, GFN_REQUEST_LOCATOR,
            false, GREQUEST, Gpoint{12, 34}, 0, pet};
    }

    static gks::InputEcho lineEcho(const Glimit &area)
    {
        gks::InputEcho echo{area};
        echo.paths.push_back({{{12, 34}, {40, 34}}, {GLN_SOLID, 1, 1}});
        return echo;
    }

    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    gks::RequestInput *input = nullptr;
};

TEST_P(TestHp262xHostEcho, reportsMotionWithoutWaitingForAKey)
{
    stream->replies = {"+00018,+00036\r"};
    ASSERT_TRUE(input->begin(locator()));

    const gks::InputEvent event = input->read();

    EXPECT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_FLOAT_EQ(18, event.position.x);
}

TEST_P(TestHp262xHostEcho, clipsAndReversesTheLine)
{
    const gks::InputPrompt prompt = locator();
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    input->setEcho(GFN_REQUEST_LOCATOR, lineEcho(prompt.area));

    input->end();

    const std::string vector = "\x1b*pfa12,34 24,34Z";
    const std::size_t first = terminal_test::expandHpVectors(stream->output).bytes.find(vector);
    ASSERT_NE(std::string::npos, first);
    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find(vector, first + vector.size()));
}

TEST_P(TestHp262xHostEcho, ignoresHostGeometryWithoutEcho)
{
    const gks::InputPrompt prompt = locator(GNOECHO);
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();

    input->setEcho(GFN_REQUEST_LOCATOR, lineEcho(prompt.area));

    EXPECT_TRUE(stream->output.empty());
}

TEST_P(TestHp262xHostEcho, restoresAClippedRectangleWithEachCornerComplementedOnce)
{
    const gks::InputPrompt prompt = locator(GECHO, 5);
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    gks::InputEcho echo{prompt.area};
    echo.paths.push_back({{{12, 34}, {8, 34}, {8, 33}, {12, 33}, {12, 34}},
        {GLN_SOLID, 1, 1}});
    input->setEcho(GFN_REQUEST_LOCATOR, echo);

    input->end();

    const std::string rectangle = "\x1b*pfb10,33 11,33 12,33 10,34 11,34 12,34Z";
    const std::size_t first = stream->output.find(rectangle);
    ASSERT_NE(std::string::npos, first);
    EXPECT_NE(std::string::npos, stream->output.find(rectangle, first + rectangle.size()));
}

TEST_P(TestHp262xHostEcho, collapsesAZeroWidthOutlineToOneLine)
{
    const gks::InputPrompt prompt = locator(GECHO, 5);
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    gks::InputEcho echo{prompt.area};
    echo.paths.push_back({{{12, 34}, {12, 35}, {12, 34}}, {GLN_SOLID, 1, 1}});

    input->setEcho(GFN_REQUEST_LOCATOR, echo);

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pfb12,34 12,35Z"));
}

TEST_P(TestHp262xHostEcho, displaysInitialStringOnTheMessageLine)
{
    const gks::InputPrompt prompt{GECHO, {0, 100, 0, 100}, "initial", GFN_REQUEST_STRING};

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&j15LString: initial"}), (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestHp262xHostEcho, replacesTheEntireMessageWhenEditingText)
{
    const gks::InputPrompt prompt{GECHO, {0, 100, 0, 100}, "initial", GFN_REQUEST_STRING};
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();

    input->echoText("edit", 4);

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&j12LString: edit"}), (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestHp262xHostEcho, restoresTheFunctionKeyLabelsOnCancellation)
{
    const gks::InputPrompt prompt{GECHO, {0, 100, 0, 100}, {}, GFN_REQUEST_VALUATOR};
    ASSERT_TRUE(input->begin(prompt));
    stream->replies = {"\x03"};
    ASSERT_EQ(gks::InputEventKind::Break, input->read().kind);
    stream->output.clear();

    input->end();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&jC"}), (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestHp262xHostEcho, restoresTheMessageAfterTheInputEnds)
{
    ASSERT_TRUE(workstation->message("Drawing"));
    const gks::InputPrompt prompt{GECHO, {0, 100, 0, 100}, {}, GFN_REQUEST_CHOICE};
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();

    input->end();

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&j7LDrawing"}), (terminal_test::TerminalBytes{stream->output}));
}

TEST_P(TestHp262xHostEcho, suppressesThePromptWithEchoOff)
{
    const gks::InputPrompt prompt{GNOECHO, {0, 100, 0, 100}, "private", GFN_REQUEST_STRING};

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_TRUE(stream->output.empty());
}

INSTANTIATE_TEST_SUITE_P(Hp262x, TestHp262xHostEcho,
    testing::Values(GWSTYPE_HP2623A, GWSTYPE_HP2627A));

TEST_F(TestHp2627aNativeEcho, restoresAnOutlineOverDifferentColorsBeforeTheNextPrimitive)
{
    const Glimit canvas{0, 100, 0, 100};
    const Gtran transform{{0, 1, 0, 1}, canvas};
    ASSERT_TRUE(workstation->drawMarker({0.12f, 0.34f}, transform, nullptr, GMK_DOT, 1, 1, 0));
    ASSERT_TRUE(workstation->drawMarker({0.13f, 0.34f}, transform, nullptr, GMK_DOT, 1, 2, 0));
    ASSERT_TRUE(workstation->update());
    gks::InputPrompt prompt = locator();
    prompt.promptEchoType = 5;
    ASSERT_TRUE(input->begin(prompt));
    stream->output.clear();
    gks::InputEcho echo{prompt.area};
    echo.paths.push_back({{{12, 34}, {13, 34}, {12, 34}}, {GLN_SOLID, 1, 1}});
    input->setEcho(GFN_REQUEST_LOCATOR, echo);
    const std::string shown = stream->output;
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0.20f, 0.34f}, transform, nullptr, GMK_DOT, 1, 2, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m3a11B\x1b*pfb12,34 13,34Z\x1b*pA\x1b*m2a1B", shown);
    EXPECT_EQ(shown + "\x1b*pfa20,34D", stream->output);
    Gint colors[]{-1, -1};
    ASSERT_TRUE(workstation->readPixels({12, 34}, {2, 1}, colors, 2));
    EXPECT_EQ(1, colors[0]);
    EXPECT_EQ(2, colors[1]);
}


class TestHp262xGks : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 31;
    Hp2393aStream *stream = nullptr;
    bool opened = false;
    bool active = false;

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *connection)
        {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            return GetParam() == GWSTYPE_HP2623A
                ? gks::openHp2623aWithSink(std::move(sink))
                : gks::openHp2627aWithSink(std::move(sink));
        });
        const Gint result = gopenws(wsId, nullptr, GetParam());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, result);
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        stream->output.clear();
    }

    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    void seedAreaPattern()
    {
        Gint colors[64]{};
        for (Gint i = 0; i < 64; ++i)
        {
            colors[i] = i % 4 < 2 ? 1 : 0;
        }
        const Gptbundl tile{{8, 8}, colors};
        Gpoint reference{0, 0};
        Gpoint size{0.08f, 0.08f};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, 64, &tile));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
        Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(4, box));
        stream->output.clear();
    }

    Gint programLine(Gint lineType, Gint mask, Gint repeat)
    {
        const Ghp262xlinepattern pattern{lineType, mask, repeat};
        Gescin input{};
        input.workstation = {wsId, &pattern, sizeof(pattern)};
        return gescape(GESC_HP262X_SET_LINE_PATTERN, &input, 0, nullptr, nullptr);
    }

    void line(Gfloat y)
    {
        Gpoint points[]{{0.1f, y}, {0.8f, y}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }
};

TEST_P(TestHp262xGks, advertisesAllFourAdditionalFirmwareLineStyles)
{
    Gint types[8]{};
    Glnfac facilities{};
    facilities.types = {0, types};
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqlinefacil(GetParam(), 8, &count, &facilities));

    ASSERT_EQ(8, count);
    EXPECT_EQ((std::vector<Gint>{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_HP262X_PRESET_2, GLN_HP262X_PRESET_3, GLN_HP262X_PRESET_6, GLN_HP262X_PRESET_7}),
        (std::vector<Gint>(types, types + count)));
}

TEST_P(TestHp262xGks, selectsAndReusesTheFirmwareLineStyle)
{
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));
    const std::string first = terminal_test::expandHpVectors(stream->output).bytes;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(line(0.3f));

    EXPECT_NE(std::string::npos, first.find("10B\x1b*pfa10,20 80,20Z"));
    EXPECT_EQ("\x1b*pfa10,30 80,30Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_P(TestHp262xGks, choosesTheFirmwareLineStyleFromABundle)
{
    Gasfs aspects{};
    ASSERT_EQ(GERROR_NONE, ginqasf(&aspects));
    aspects.ln_type = GBUNDLED;
    ASSERT_EQ(GERROR_NONE, gsetasf(&aspects));
    const Glnbundl lineBundle{GLN_HP262X_PRESET_3, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetlinerep(wsId, 2, &lineBundle));
    ASSERT_EQ(GERROR_NONE, gsetlineind(2));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("6B\x1b*pfa10,20 80,20Z"));
}

TEST_P(TestHp262xGks, programsTheDashMaskOnlyOnceForConsecutiveLines)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 170, 3));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    ASSERT_NO_FATAL_FAILURE(line(0.3f));

    const std::size_t first = stream->output.find("170 3C");
    ASSERT_NE(std::string::npos, first);
    EXPECT_EQ(std::string::npos, stream->output.find("170 3C", first + 1));
}

TEST_P(TestHp262xGks, redrawsRetainedLinesAfterAMaskChange)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 170, 3));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));
    ASSERT_EQ(GERROR_NONE, gcreateseg(101));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    stream->output.clear();
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 204, 4));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, stream->output.find("204 4C"));
}

TEST_P(TestHp262xGks, preservesProgrammablePhaseWhenTheLineIsClipped)
{
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 240, 2));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));
    Gpoint points[]{{-0.07f, 0.2f}, {0.30f, 0.2f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa9,20 17,20Z"));
}


TEST_P(TestHp262xGks, checksTheModelRepeatLimit)
{
    const Gint expected = GetParam() == GWSTYPE_HP2623A
        ? GERROR_INVALID_ESCAPE_DATA : GERROR_NONE;

    const Gint result = programLine(GLN_HP262X_PRESET_7, 170, 17);

    EXPECT_EQ(expected, result);
}

TEST_P(TestHp262xGks, usesTheMatchingAreaRowInsteadOfProgrammingItAgain)
{
    ASSERT_NO_FATAL_FAILURE(seedAreaPattern());
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 51, 1));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    const char *expected = GetParam() == GWSTYPE_HP2623A
        ? "\x1b*m2A\x1b*pfa10,20 80,20Z"
        : "\x1b*m2a3B\x1b*pfa10,20 80,20Z";
    EXPECT_EQ(expected, terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_P(TestHp262xGks, usesTheProgrammedLineWhenTheAreaRowPhaseDiffers)
{
    ASSERT_NO_FATAL_FAILURE(seedAreaPattern());
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 204, 1));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));

    ASSERT_NO_FATAL_FAILURE(line(0.2f));

    EXPECT_NE(std::string::npos, stream->output.find("204 1C"));
}

TEST_P(TestHp262xGks, keepsTheNextAreaFillAfterALine)
{
    ASSERT_NO_FATAL_FAILURE(seedAreaPattern());
    ASSERT_EQ(GERROR_NONE, programLine(GLN_HP262X_PRESET_7, 51, 1));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_HP262X_PRESET_7));
    ASSERT_NO_FATAL_FAILURE(line(0.2f));
    stream->output.clear();
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_EQ(std::string::npos, stream->output.find('D'));
    EXPECT_NE(std::string::npos, stream->output.find("10,10 90,90E"));
}

TEST_P(TestHp262xGks, selectsTheNineOrigins)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gpoint anchor{0.5f, 0.5f};
    const Gtxhor columns[]{GAH_LEFT, GAH_CENTER, GAH_RIGHT};
    const Gtxver rows[]{GAV_BOTTOM, GAV_HALF, GAV_TOP};
    const Gint origins[][3]{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};

    for (std::size_t column = 0; column < 3; ++column)
    {
        for (std::size_t row = 0; row < 3; ++row)
        {
            SCOPED_TRACE(origins[column][row]);
            Gtxalign alignment{columns[column], rows[row]};
            ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
            stream->output.clear();
            ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
            const std::string command = std::to_string(origins[column][row]) + "Q\x1b*pfa50,50Z\x1b*lAB\r";
            EXPECT_NE(std::string::npos, stream->output.find(command));
        }
    }
}

TEST_P(TestHp262xGks, reportsTheNativeCenteredBaseline)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_CENTER, GAV_BASE};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.43f, extent.corner_1.x);
    EXPECT_FLOAT_EQ(0.48f, extent.corner_1.y);
    EXPECT_FLOAT_EQ(0.50f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.50f, extent.concat.y);
}

TEST_P(TestHp262xGks, selectsTheFixedSlantAndReusesIt)
{
    Gtxfp font{GTXF_HP262X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    const std::string first = stream->output;
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, first.find("o1Q"));
    EXPECT_EQ("\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_P(TestHp262xGks, restoresUprightGraphicsTextAfterASlantedLabel)
{
    Gtxfp font{GTXF_HP262X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gpoint anchor{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));
    font.font = 1;
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "AB"));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b*mP"));
}

TEST_P(TestHp262xGks, reportsTheFortyFiveDegreeSlantOverhang)
{
    Gtxfp font{GTXF_HP262X_SLANTED, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    Gpoint anchor{0.5f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "AB", &extent));

    EXPECT_FLOAT_EQ(0.64f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.71f, extent.corner_3.x);
}

TEST_P(TestHp262xGks, sendsGksMessagesToTheDedicatedStatusLine)
{
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, gmessage(wsId, "Plot ready"));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1b&j10LPlot ready"}),
        (terminal_test::TerminalBytes{stream->output}));
}

INSTANTIATE_TEST_SUITE_P(Hp262x, TestHp262xGks, testing::Values(GWSTYPE_HP2623A, GWSTYPE_HP2627A));

class TestHp2623aPreset : public TestHp262xGks {};

TEST_P(TestHp2623aPreset, reportsTheMonochromeExamplePattern)
{
    Gint colors[64]{};
    Gptbundl pattern{{}, colors};

    ASSERT_EQ(GERROR_NONE, ginqpatrep(wsId, 2, GREALIZED, 64, &pattern));

    EXPECT_EQ(8u, pattern.dimensions.x_dim);
    EXPECT_EQ(8u, pattern.dimensions.y_dim);
    EXPECT_EQ(0, colors[2]);
    EXPECT_EQ(1, colors[3]);
}

TEST_P(TestHp2623aPreset, loadsADocumentedMonochromeTileForAFill)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    Gpoint reference{0, 0};
    Gpoint size{0.08f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("24 36 66 129 129 66 36 24D"));
}

TEST_P(TestHp2623aPreset, drawsTheMonochromeHatchThroughTheAreaRegister)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHATCH));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("24 36 66 129 129 66 36 24D\x1b*m2a3b"));
}

INSTANTIATE_TEST_SUITE_P(Hp2623a, TestHp2623aPreset, testing::Values(GWSTYPE_HP2623A));

class TestHp2627aPreset : public TestHp262xGks {};

TEST_P(TestHp2627aPreset, reportsTheColorPresetRepresentations)
{
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqpatfacil(GetParam(), &count));

    ASSERT_EQ(9, count);
    for (Gint index = 2; index <= count; ++index)
    {
        SCOPED_TRACE(index);
        Gint indices[64]{};
        Gptbundl pattern{{}, indices};
        ASSERT_EQ(GERROR_NONE, ginqpredpatrep(GetParam(), index, 64, &pattern));
        EXPECT_EQ(8u, pattern.dimensions.x_dim);
        EXPECT_EQ(8u, pattern.dimensions.y_dim);
        EXPECT_NE(indices + 64, std::find(indices, indices + 64, 1));
    }
}

TEST_P(TestHp2627aPreset, selectsTheColorPresetForAMatchingTile)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(8));
    Gpoint reference{0, 0};
    Gpoint size{0.08f, 0.08f};
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("9g10,10 90,90E"));
}

TEST_P(TestHp2627aPreset, drawsTheColorHatchWithTheSelectedPen)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHATCH));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(3));
    Gpoint box[]{{0.1f, 0.1f}, {0.9f, 0.1f}, {0.9f, 0.9f}, {0.1f, 0.9f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, box));

    EXPECT_NE(std::string::npos, stream->output.find("3g10,10 90,90E"));
}

INSTANTIATE_TEST_SUITE_P(Hp2627a, TestHp2627aPreset, testing::Values(GWSTYPE_HP2627A));

class TestHp262xNationalLabel : public TestGKSOpen, public testing::WithParamInterface<Gwstype>
{
protected:
    static constexpr Gint wsId = 31;
    static constexpr const char *pound = "\xc2\xa3";
    Gpoint anchor{0.5f, 0.5f};

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        std::string name = test->name();
        std::replace(name.begin(), name.end(), '/', '-');
        path = std::filesystem::temp_directory_path() / ("gks-hp262x-" + name + ".tmp");
        const std::string connection = "graphics=uk:" + path.string();
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GetParam()));
        opened = true;
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.07f));
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    }

    void TearDown() override
    {
        close();
        std::error_code error;
        std::filesystem::remove(path, error);
        EXPECT_FALSE(error);
        TestGKSOpen::TearDown();
    }

    void close()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
            opened = false;
        }
    }

    std::string commandStream() const
    {
        std::ifstream stream(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

private:
    std::filesystem::path path;
    bool opened = false;
    bool active = false;
};

TEST_P(TestHp262xNationalLabel, encodesTheBritishPoundInTheGraphicsLabel)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, pound));
    close();

    EXPECT_NE(std::string::npos, commandStream().find("\x1b*l#\r"));
}

TEST_P(TestHp262xNationalLabel, reportsTheNativeExtentOfOneNationalGlyph)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, pound, &extent));

    EXPECT_FLOAT_EQ(0.57f, extent.concat.x);
}

TEST_P(TestHp262xNationalLabel, fallsBackWhenTheTerminalWouldSubstituteAnAsciiGlyph)
{
    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "#"));
    close();

    EXPECT_EQ(std::string::npos, commandStream().find("\x1b*l"));
}

INSTANTIATE_TEST_SUITE_P(Hp262x, TestHp262xNationalLabel,
    testing::Values(GWSTYPE_HP2623A, GWSTYPE_HP2627A));

class TestHp2627aVectors : public TestHp2627a
{
protected:
    void drawLine(Gint color = 4, Gint style = GLN_DASHED)
    {
        workstation->polyline({{-0.5f, 0.5f}, {1.5f, 0.5f}}, transform, style, color, 1, nullptr);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2627aVectors, drawsClippedVectorsWithThePrimaryPen)
{
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawLine());

    EXPECT_EQ("\x1b*m2a4x4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2627aVectors, retainsTheRealizedPenAcrossAliasedLogicalColors)
{
    workstation->setColor(2, {0, 0, 1});
    ASSERT_NO_FATAL_FAILURE(drawLine());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawLine(2));

    EXPECT_EQ("\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2627aVectors, usesTheSharedClippedWideLineSpans)
{
    const Glimit clip{0, 1, 0.5f, 1};
    stream->output.clear();

    workstation->polyline({{0, 0.5f}, {1, 0.5f}}, transform, GLN_SOLID, 4, 3, &clip);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a4x1B\x1b*pfa0,50 100,50Z\x1b*pfa0,51 100,51Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2627aVectors, reselectsNativeDrawingStateAfterAShortWrite)
{
    ASSERT_NO_FATAL_FAILURE(drawLine());
    stream->failNextWrite = true;
    workstation->polyline({{0, 0}, {1, 1}}, transform, GLN_SOLID, 2, 1, nullptr);
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawLine());

    EXPECT_EQ("\x1b*dC\x1b*m2a4x4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(stream->output).bytes);
}

TEST_F(TestHp2627a, plotsANativeColorDotAtTheRasterEdge)
{
    const Gtran edge{{0, 1, 0, 1}, {0, 511, 0, 511}};
    stream->output.clear();

    const bool drawn = workstation->drawMarker({1, 389.0f / 511}, edge,
        nullptr, GMK_DOT, 1, 6, 0);
    ASSERT_TRUE(workstation->update());

    ASSERT_TRUE(drawn);
    EXPECT_EQ("\x1b*m2a6x1B\x1b*pfa511,389D", stream->output);
}

TEST_F(TestHp2627a, batchesOnlyDotsWithMatchingRealizedPens)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->drawMarker({0, 0}, transform, nullptr, GMK_DOT, 1, 4, 0));
    ASSERT_TRUE(workstation->drawMarker({0.25f, 0.25f}, transform, nullptr, GMK_DOT, 1, 4, 0));
    ASSERT_TRUE(workstation->drawMarker({0.5f, 0.5f}, transform, nullptr, GMK_DOT, 1, 2, 0));
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b*m2a4x1B\x1b*m11B\x1b*pfb0,0 25,25Z"
        "\x1b*m2x1B\x1b*pfa50,50D", stream->output);
}

class TestHp2627aText : public TestHp2627a
{
protected:
    gks::Text label{{0.5f, 0.5f}, {0, 0.07f}, {-0.07f, 0}, "AB", {},
        {GAH_LEFT, GAV_BOTTOM}, GTP_RIGHT, {1, GP_STRING}, 4, 1, 0};

    void drawLabel()
    {
        workstation->drawText(label, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2627aText, usesTheIndependentTextPenForRotatedLabels)
{
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawLabel());

    EXPECT_EQ("\x1b*n4X\x1b*m2a1b1m2np1Q\x1b*pfa50,50Z\x1b*lAB\r", stream->output);
}

TEST_F(TestHp2627aText, measuresUsingNativeLabelGeometry)
{
    Gextent extent{};

    const bool measured = workstation->textExtent(label, transform, extent);

    ASSERT_TRUE(measured);
    EXPECT_FLOAT_EQ(0.64f, extent.concat.y);
    EXPECT_FLOAT_EQ(0.4f, extent.corner_3.x);
}

TEST_F(TestHp2627aText, strokesLabelsBeyondTheNativeRecordLimit)
{
    label.string.assign(74, 'A');
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawLabel());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*l"));
}

class TestHp2627aFill : public TestHp2627a
{
protected:
    gks::FillArea area{{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f}},
        {}, GSOLID, 1, 4};

    void drawArea()
    {
        workstation->fillArea(area, transform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2627aFill, fillsAClippedRectangleWithTheAreaSelector)
{
    area.clip = Glimit{0.5f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a4x1g50,25 75,75E", stream->output);
}

TEST_F(TestHp2627aFill, usesANativeDotForAClippedSinglePixel)
{
    area.points = {{0.249f, 0.249f}, {0.251f, 0.249f}, {0.251f, 0.251f}, {0.249f, 0.251f}};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a4x1B\x1b*pfa25,25D", stream->output);
}

TEST_F(TestHp2627aFill, closesNativePolygonsWithTheBoundaryPenDisabled)
{
    area.points.pop_back();
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a4x1gH\x1b*pfas25,25 75,25 75,75T", stream->output);
}

TEST_F(TestHp2627aFill, fallsBackWhenAPolygonCrossesTheClip)
{
    area.points.pop_back();
    area.clip = Glimit{0.5f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa50,"));
    EXPECT_EQ(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfas"));
}

class TestHp2627aContourFill : public TestHp2627aFill
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestHp2627aFill::SetUp());
        area.points = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f},
            {0.25f, 0.25f}, {0.4f, 0.4f}, {0.6f, 0.4f}, {0.6f, 0.6f}, {0.4f, 0.6f},
            {0.4f, 0.4f}, {0.25f, 0.25f}};
        stream->output.clear();
    }
};

TEST_F(TestHp2627aContourFill, encodesTheHoleWithALiftBetweenContours)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a4x1gH\x1b*pfas25,25 75,25 75,75 25,75a40,40 60,40 60,60 40,60T",
        stream->output);
}

TEST_F(TestHp2627aContourFill, usesSpansWhenTheClipCrossesTheContours)
{
    area.clip = Glimit{0.5f, 1, 0, 1};

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*pfas"));
    EXPECT_EQ(std::string::npos, stream->output.find("\x1b*pfa50,50 "));
}

class TestHp2627aPolygonCapacity : public TestHp2627aFill,
    public testing::WithParamInterface<std::size_t> {};

TEST_P(TestHp2627aPolygonCapacity, usesTheDocumentedEdgeLimit)
{
    const std::size_t edges = GetParam();
    area.points.clear();
    for (std::size_t i = 0; i < edges; ++i)
    {
        const double angle = static_cast<double>(i) * 6.28318530718 / edges;
        area.points.push_back({0.5f + 0.3f * static_cast<Gfloat>(std::cos(angle)),
            0.5f + 0.3f * static_cast<Gfloat>(std::sin(angle))});
    }
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ(edges <= 148, stream->output.find("\x1b*pfas") != std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Edges, TestHp2627aPolygonCapacity, testing::Values(148u, 149u));

class TestHp2627aPattern : public TestHp2627aFill
{
protected:
    void SetUp() override
    {
        TestHp2627aFill::SetUp();
        area.interior = GPATTERN;
        area.patternWidth = {0.02f, 0};
        area.patternHeight = {0, 0.02f};
        area.patternReference = {0.01f, 0};
        setTile({2, 2}, {4, 2, 2, 2});
        stream->output.clear();
    }

    void setTile(Gidim size, const std::vector<Gint> &colors)
    {
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(
            gks::IndexedPattern{size, colors});
    }
};

TEST_F(TestHp2627aPattern, installsThePhaseCorrectTileWithBothRealizedPens)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m85 0 85 0 85 0 85 0D\x1b*m4a4x2y2g25,25 75,75E", stream->output);
}

TEST_F(TestHp2627aPattern, reusesTheDownloadedTileAndItsPens)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m25,25 75,75E", stream->output);
}

TEST_F(TestHp2627aPattern, usesHostSpansForAnUnrepresentableTile)
{
    setTile({2, 2}, {1, 2, 4, 7});

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ(std::string::npos, stream->output.find("2y"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pf"));
}

class TestHp2627aDither : public TestHp2627aPattern
{
protected:
    void SetUp() override
    {
        TestHp2627aPattern::SetUp();
        area.patternWidth = {0.04f, 0};
        area.patternHeight = {0, 0.04f};
        area.patternReference = {};
        setTile({4, 4}, {0, 2, 0, 2, 7, 0, 7, 0, 0, 3, 0, 2, 7, 0, 7, 0});
    }
};

TEST_F(TestHp2627aDither, selectsAFixedDitherForTheExactWhiteTile)
{
    setTile({4, 4}, std::vector<Gint>(16, 7));

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, stream->output.find("11w0g25,25 75,75E"));
}

TEST_F(TestHp2627aDither, restoresTheUserDitherAfterAFixedPreset)
{
    const std::shared_ptr<const gks::IndexedPattern> original = area.indexedPattern;
    ASSERT_NO_FATAL_FAILURE(drawArea());
    setTile({4, 4}, std::vector<Gint>(16, 0));
    ASSERT_NO_FATAL_FAILURE(drawArea());
    area.indexedPattern = original;
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_NE(std::string::npos, stream->output.find("1w25,25 75,75E"));
}

TEST_F(TestHp2627aDither, encodesTheDocumentedPriorityMatrix)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m2a.32,.50,.25v1w0g25,25 75,75E", stream->output);
}

TEST_F(TestHp2627aDither, doesNotResendAnUnchangedDither)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ("\x1b*m25,25 75,75E", stream->output);
}

TEST_F(TestHp2627aDither, fallsBackForACompatibleDensityWithTheWrongPhase)
{
    area.patternReference = {0.01f, 0};

    ASSERT_NO_FATAL_FAILURE(drawArea());

    EXPECT_EQ(std::string::npos, stream->output.find("1w"));
    EXPECT_NE(std::string::npos, stream->output.find("\x1b*pf"));
}

class TestHp2627aCells : public TestHp2627a
{
protected:
    const Gtran cellTransform{{0, 1, 0, 1}, {0, 16, 0, 16}};
    gks::CellArray cells{{{0.125f, 0.375f}, {0.375f, 0.125f}}, {1, 1}, 1, {4}, {}};

    void drawCells()
    {
        workstation->cellArray(cells, cellTransform);
        ASSERT_TRUE(workstation->update());
    }
};

TEST_F(TestHp2627aCells, drawsClippedCellRowsWithTheirRealizedColors)
{
    cells.dimensions = {1, 2};
    cells.colors = {4, 2};
    cells.clip = Glimit{0.1875f, 1, 0, 1};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a4x1g3,5 5,6E\x1b*m2x3,3 5,4E", stream->output);
}

TEST_F(TestHp2627aCells, mergesAdjacentCellsWithTheSameRealizedPen)
{
    workstation->setColor(2, {0, 0, 1});
    cells.dimensions = {2, 1};
    cells.rowStride = 2;
    cells.colors = {4, 2};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a4x1g2,3 5,6E", stream->output);
}

TEST_F(TestHp2627aCells, emitsAPointForASinglePixelCell)
{
    cells.rectangle.lr = {0.1875f, 0.3125f};
    stream->output.clear();

    ASSERT_NO_FATAL_FAILURE(drawCells());

    EXPECT_EQ("\x1b*m2a4x1B\x1b*pfa2,6D", stream->output);
}

TEST_F(TestHp2627aCells, reportsTheLowestLogicalIndexForAnAliasedPen)
{
    workstation->setColor(2, {0, 0, 1});
    ASSERT_NO_FATAL_FAILURE(drawCells());
    Gint color = -1;

    const bool read = workstation->readPixels({2, 6}, {1, 1}, &color, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(2, color);
}

TEST_F(TestHp2627aCells, leavesShadowUnknownAfterAPartialWrite)
{
    ASSERT_NO_FATAL_FAILURE(drawCells());
    stream->failNextWrite = true;
    workstation->cellArray(cells, cellTransform);
    ASSERT_FALSE(workstation->update());
    Gint color = -1;

    const bool read = workstation->readPixels({2, 6}, {1, 1}, &color, 1);

    EXPECT_FALSE(read);
    EXPECT_EQ(-1, color);
}

TEST_F(TestHp2627a, readsTheClearedBackgroundAtTheRasterEdge)
{
    workstation->setColor(0, {0, 0, 1});
    ASSERT_TRUE(workstation->clear(GALWAYS));
    Gint color = -1;

    const bool read = workstation->readPixels({511, 389}, {1, 1}, &color, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(0, color);
}

TEST_F(TestHp2627aDither, reportsTheIndividualPensInADitheredFill)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    Gint colors[2]{-1, -1};

    const bool read = workstation->readPixels({25, 26}, {2, 1}, colors, 2);

    ASSERT_TRUE(read);
    EXPECT_EQ(3, colors[0]);
    EXPECT_EQ(0, colors[1]);
}

TEST_F(TestHp2627aPattern, reportsThePensInADownloadedTile)
{
    ASSERT_NO_FATAL_FAILURE(drawArea());
    Gint colors[2]{-1, -1};

    const bool read = workstation->readPixels({25, 26}, {2, 1}, colors, 2);

    ASSERT_TRUE(read);
    EXPECT_EQ(4, colors[0]);
    EXPECT_EQ(2, colors[1]);
}

TEST_F(TestHp2627aText, preservesKnownPixelsOutsideTheNativeLabel)
{
    ASSERT_TRUE(workstation->clear(GALWAYS));
    ASSERT_NO_FATAL_FAILURE(drawLabel());
    Gint pixel = -1;

    const bool read = workstation->readPixels({0, 0}, {1, 1}, &pixel, 1);

    ASSERT_TRUE(read);
    EXPECT_EQ(0, pixel);
}

TEST_F(TestHp2627aVectors, keepsTheColoredPenStateIndependentOnOpenWorkstations)
{
    ASSERT_NO_FATAL_FAILURE(drawLine());
    std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
    Hp2393aStream *secondStream = sink.get();
    const std::unique_ptr<gks::Workstation> second = gks::openHp2627aWithSink(std::move(sink));
    ASSERT_TRUE(second);
    secondStream->output.clear();

    second->polyline({{0, 0.5f}, {1, 0.5f}}, transform, GLN_DASHED, 4, 1, nullptr);
    ASSERT_TRUE(second->update());

    EXPECT_EQ("\x1b*m2a4x4B\x1b*pfa0,50 100,50Z", terminal_test::expandHpVectors(secondStream->output).bytes);
}

TEST_F(TestHp2627aOpen, replaysMixedColorPrimitivesInRetainedOrder)
{
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
    Gpoint rectangle[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gfillarea(4, rectangle));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    stream->output.clear();
    viewport = {0, 50, 0, 50};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    const Gint result = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, result);
    const std::size_t vector = terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa0,25 50,25Z");
    const std::size_t fill = terminal_test::expandHpVectors(stream->output).bytes.find("2x13,13 37,37E");
    ASSERT_NE(std::string::npos, fill);
    EXPECT_LT(vector, fill);
}

class TestHp2627aRetainedColor : public TestHp2627aOpen
{
protected:
    void SetUp() override
    {
        TestHp2627aOpen::SetUp();
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
        Gpoint line[]{{0, 0.5f}, {1, 0.5f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
        stream->output.clear();
    }
};

TEST_F(TestHp2627aRetainedColor, replaysWhenTheRealizedPenChanges)
{
    Gcobundl orange{0.95f, 0.55f, 0.03f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 4, &orange));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("3X"));
    EXPECT_NE(std::string::npos, terminal_test::expandHpVectors(stream->output).bytes.find("\x1b*pfa"));
}

TEST_F(TestHp2627aRetainedColor, keepsThePictureWhenThePenIsUnchanged)
{
    Gcobundl blue{0.1f, 0.1f, 0.9f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 4, &blue));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestHp2627aOpen, reportsTheRealizedInteriorAndColorOfAFillBundle)
{
    const Gflbundl requested{GPATTERN, 1, 4};
    ASSERT_EQ(GERROR_NONE, gsetfillrep(wsId, 2, &requested));
    Gflbundl realized{};

    const Gint status = ginqfillrep(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GPATTERN, realized.interior);
    EXPECT_EQ(4, realized.color);
}

TEST_F(TestHp2627aType, reportsOneDeviceForEachGksInputClass)
{
    Gnumdev devices{};

    const Gint status = ginqnumavailinput(GWSTYPE_HP2627A, &devices);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ((std::array<Gint, 6>{1, 1, 1, 1, 1, 1}),
        (std::array<Gint, 6>{devices.locator, devices.stroke, devices.valuator, devices.choice,
            devices.pick, devices.string}));
}

TEST_F(TestHp2627aType, writesTheNativeLifecycleToAFileConnection)
{
    constexpr Gint id = 22;
    const char *path = "terminal-capture-TestHp2627aType-native-lifecycle.bin";

    ASSERT_EQ(GERROR_NONE, gopenws(id, path, GWSTYPE_HP2627A));
    ASSERT_EQ(GERROR_NONE, gclearws(id, GALWAYS));
    ASSERT_EQ(GERROR_NONE, gclosews(id));

    {
        std::ifstream input(path, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        EXPECT_EQ("\x1b*dC\x1b*e0B\x1b*dD", bytes);
    }

    std::filesystem::remove(path);
}

TEST_F(TestHp2627a, hidesGraphicsOnClose)
{
    stream->output.clear();

    ASSERT_TRUE(workstation->close());

    EXPECT_EQ("\x1b*dD", stream->output);
}
}
