#include <gks/tek4116.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

namespace
{
class TestTek4116Connected : public TestGKSOpen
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
            terminal->reads = {"2M! 0! 0"};
            return gks::openTek4116WithSink(std::move(sink));
        });
        const Gint status = gopenws(wsId, nullptr, GWSTYPE_TEK4116);
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        Glimit viewport{0, 96, 0, 96};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        terminal->output.clear();
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSAC)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }

        TestGKSOpen::TearDown();
    }

    static std::string locatorReport(char key)
    {
        // One thumbwheel report at device coordinates (49, 75).
        return std::string{"L"} + key + " -2 ,Z";
    }
};

TEST_F(TestTek4116Connected, retainsTheLowCoordinateBitsInAFragmentedGinReport)
{
    const std::string report = locatorReport('a');
    terminal->reads = {report.substr(0, 2), "", report.substr(2, 3), report.substr(5)};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(49.0f / 96, result.loc.position.x);
    EXPECT_FLOAT_EQ(75.0f / 96, result.loc.position.y);
}

TEST_F(TestTek4116Connected, framesOneNativeThumbwheelReport)
{
    terminal->reads = {locatorReport('a')};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(0u, terminal->output.find("\x1bIS0D<E:\x1bIE01"));
}

TEST_F(TestTek4116Connected, handlesTheTerminalCancelReport)
{
    terminal->reads = {"Z"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GNONE, result.status);
}

TEST_F(TestTek4116Connected, endsAStrokeUsingTheReportKey)
{
    terminal->reads = {locatorReport('a'), locatorReport('.')};
    Gpoint points[3]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, 3, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2u, result.count);
}

TEST_F(TestTek4116Connected, picksTheRetainedSegmentUnderTheThumbwheelCursor)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(27));
    Gpoint points[]{{0, 75.f / 96}, {1, 75.f / 96}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(27, GDETECTABLE));
    terminal->reads = {locatorReport('a')};
    Gqpick result{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(27, result.pick.segment);
}

TEST_F(TestTek4116Connected, echoesStringEntryInTheRefreshedDialog)
{
    terminal->reads = {"ready\r"};
    char value[8]{};
    Gistat status = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));

    ASSERT_EQ(GOK, status);
    EXPECT_STREQ("ready", value);
    EXPECT_EQ(0u, terminal->output.find("\x1bKA1\x1f\x1bLV1\rString: "));
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bLV0\x1bKA0\x1f"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b\x0c"));
}

TEST_F(TestTek4116Connected, restoresStoredDrawingAfterCancellingADialog)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    terminal->reads = {"\x03"};
    char value[8]{};
    Gistat status = GOK;
    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));
    ASSERT_EQ(GNONE, status);
    Gpoint points[]{{0, 0}, {1, 1}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, terminal->output.find("\x1bLV0\x1bKA0\x1f\x1bLF"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bSM\"2"));
}

TEST_F(TestTek4116Connected, acceptsAChoiceThroughTheDialog)
{
    terminal->reads = {"3\r"};
    Gchoice result{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &result));

    ASSERT_EQ(GC_OK, result.status);
    EXPECT_EQ(3, result.choice);
}

TEST_F(TestTek4116Connected, acceptsAValuatorThroughTheDialog)
{
    terminal->reads = {"0.25\r"};
    Gqval result{};

    ASSERT_EQ(GERROR_NONE, greqval(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.value);
}

TEST_F(TestTek4116Connected, samplesNativeLocatorCoordinates)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {locatorReport('a')};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_FLOAT_EQ(49.0f / 96, result.position.x);
    EXPECT_FLOAT_EQ(75.0f / 96, result.position.y);
}

TEST_F(TestTek4116Connected, queuesNativeLocatorEvents)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {locatorReport('a')};
    Gevent event{};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(GERROR_NONE, ggetloc(&result));

    EXPECT_EQ(GLOCATOR, event.inputClass);
    EXPECT_FLOAT_EQ(49.0f / 96, result.position.x);
    EXPECT_FLOAT_EQ(75.0f / 96, result.position.y);
}

class TestTek4116Transport : public testing::Test
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        open({"2M! 0! 0"});
    }

    void open(std::deque<std::string> memoryReply)
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        terminal->reads = std::move(memoryReply);
        workstation = gks::openTek4116WithSink(std::move(sink));
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_F(TestTek4116Transport, waitsForTheFullStatusReportAfterErasingTheTube)
{
    terminal->reads = {"%", " ", "", " 7?"};

    ASSERT_TRUE(workstation->clear(GALWAYS));

    EXPECT_TRUE(terminal->reads.empty());
    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bKC\x1b\x0c\x1b\x05"}),
        (terminal_test::TerminalBytes{terminal->output}));
}

class TestTek4116Memory : public TestTek4116Transport
{
protected:
    void SetUp() override {}
};

TEST_F(TestTek4116Memory, enablesResidentSegmentsWhenTheTerminalHasMemory)
{
    ASSERT_NO_FATAL_FAILURE(open({"2", "M! ", "", "0! 0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_TRUE(supported);
}

TEST_F(TestTek4116Memory, fallsBackWhenNoContiguousSegmentMemoryIsAvailable)
{
    ASSERT_NO_FATAL_FAILURE(open({"2M! 0  0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_FALSE(supported);
}

TEST_F(TestTek4116Memory, fallsBackWhenTheMemoryReportIsMalformed)
{
    ASSERT_NO_FATAL_FAILURE(open({"XX! 0! 0"}));

    const bool supported = workstation->supportsResidentSegments();

    EXPECT_FALSE(supported);
}
}
