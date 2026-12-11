#include <gks/tek4115.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <array>
#include <vector>

namespace
{
class TestTek4115ExtendedVector : public testing::TestWithParam<Gwstype>
{
protected:
    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4115WithSink(std::move(sink), GetParam(), true);
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }

    void draw()
    {
        workstation->polyline(points, transform, GLN_SOLID, 1, 1, nullptr);
    }

    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
    const Gtran transform{{0, 128, 0, 128}, {0, 128, 0, 128}};
    const std::vector<Gpoint> points{{100, 100}, {99, 101}, {102, 98}};
};

TEST_P(TestTek4115ExtendedVector, usesExactSignedDeltasAfterTheAbsoluteMove)
{
    draw();

    ASSERT_TRUE(workstation->update());

    const std::size_t vector = terminal->output.find('\x1d');
    ASSERT_NE(std::string::npos, vector);
    // (100,100), then (-1,+1) and (+3,-3).
    const terminal_test::TerminalBytes expected{"\x1d" "F4F4!13#\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output.substr(vector)}));
}

TEST_P(TestTek4115ExtendedVector, leavesRelativeVectorModeBeforeAnAbsoluteMarker)
{
    draw();

    ASSERT_TRUE(workstation->drawMarker({104, 104}, transform, nullptr, GMK_PLUS, 1, 1, 1));
    ASSERT_TRUE(workstation->update());

    const std::size_t marker = terminal->output.find("\x1bLH" "F8F8");
    ASSERT_NE(std::string::npos, marker);
    EXPECT_LT(terminal->output.find('\x1f'), marker);
}

INSTANTIATE_TEST_SUITE_P(Options, TestTek4115ExtendedVector, testing::Values(
    GWSTYPE_TEK4115, GWSTYPE_TEK4115_OPTION22, GWSTYPE_TEK4115_OPTION23));


class TestTek4115Pixels : public testing::Test, public testing::WithParamInterface<bool>
{
protected:
    RequestByteStream *terminal = nullptr;
    std::unique_ptr<gks::Workstation> workstation;

    void SetUp() override
    {
        std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
        terminal = sink.get();
        workstation = gks::openTek4115WithSink(std::move(sink), GWSTYPE_TEK4115_OPTION23, GetParam());
        ASSERT_NE(nullptr, workstation);
        terminal->output.clear();
    }
};

TEST_P(TestTek4115Pixels, decodesAnAsymmetricRegionInRasterOrder)
{
    terminal->reads = {"\x1bR", "", "L1l9\x1bRL2P2P0\x1e"};
    std::array<Gint, 6> pixels{-1, -1, -1, -1, -1, -1};

    ASSERT_TRUE(workstation->readPixels({10, 21}, {2, 2}, pixels.data(), 3));

    EXPECT_EQ((std::array<Gint, 6>{201, 201, -1, 2, 0, -1}), pixels);
}

TEST_P(TestTek4115Pixels, selectsSourceReplacementAndRasterMemoryCoordinates)
{
    terminal->reads = {"\x1bRL1P2\x1e"};
    Gint pixel = -1;

    ASSERT_TRUE(workstation->readPixels({10, 21}, {1, 1}, &pixel, 1));

    const std::string region = GetParam() ? "\x1bRS:A5:A5"
        : "\x1bRS\x20\x66\x65\x20\x42\x20\x66\x65\x20\x42";
    const terminal_test::TerminalBytes expected{"\x1bRU1;8\x1bRT110\x1bNT0\x1bNU0"
        + region + "\x1bNE1A>\x1bJV3RUN!03H0:\x1bNE0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{terminal->output}));
}

TEST_P(TestTek4115Pixels, readsRunsLongerThanTheEarlierTerminalsCanReturn)
{
    terminal->reads = {"\x1bRL1AKL9\x1e"};
    std::array<Gint, 300> pixels{};
    std::array<Gint, 300> expected{};
    expected.fill(201);

    ASSERT_TRUE(workstation->readPixels({10, 21}, {300, 1}, pixels.data(), pixels.size()));

    EXPECT_EQ(expected, pixels);
}

TEST_P(TestTek4115Pixels, leavesTheDestinationUnchangedOnAnInvalidReply)
{
    terminal->reads = {"\x1bNE?\x1e"};
    Gint pixel = -1;

    const bool read = workstation->readPixels({10, 21}, {1, 1}, &pixel, 1);

    EXPECT_FALSE(read);
    EXPECT_EQ(-1, pixel);
}

INSTANTIATE_TEST_SUITE_P(Modes, TestTek4115Pixels, testing::Bool());

class TestTek4115Input : public TestGKSOpen, public testing::WithParamInterface<bool>
{
protected:
    static constexpr Gint wsId = 17;
    RequestByteStream *terminal = nullptr;

    explicit TestTek4115Input(bool preserve = false) : preserve(preserve) {}

    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection) {
            std::unique_ptr<RequestByteStream> sink = std::make_unique<RequestByteStream>();
            terminal = sink.get();
            const gks::TerminalOpenMode mode = preserve ? gks::TerminalOpenMode::PreservePicture
                : gks::TerminalOpenMode::Standard;
            return gks::openTek4115WithSink(std::move(sink), GWSTYPE_TEK4115, GetParam(), mode);
        });
        const Gint status = preserve ? terminal_test::openPreserving(wsId, GWSTYPE_TEK4115, "scripted")
            : gopenws(wsId, nullptr, GWSTYPE_TEK4115);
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

    std::string cursorReport(char key) const
    {
        // Report terminal coordinates (48, 72) in the mode selected by UX.
        return std::string(1, key) + (GetParam() ? "    #0    $8" : " , 2");
    }

private:
    const bool preserve;
};

TEST_P(TestTek4115Input, transformsAFragmentedGinReportToWorldCoordinates)
{
    const std::string report = cursorReport('a');
    terminal->reads = {report.substr(0, 2), "", report.substr(2)};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.5f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.75f, result.loc.position.y);
}

TEST_P(TestTek4115Input, disarmsGinAfterACancelledRequest)
{
    terminal->reads = {"\x03"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_EQ(GNONE, result.status);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bKC"));
}

TEST_P(TestTek4115Input, terminatesStrokeInputUsingTheReportKey)
{
    terminal->reads = {cursorReport('a'), cursorReport('.')};
    Gpoint points[3]{};
    Gqstroke result{};

    ASSERT_EQ(GERROR_NONE, greqstroke(wsId, 1, points, 3, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(2u, result.count);
}

TEST_P(TestTek4115Input, displaysStringPromptsInTheDialogOverlay)
{
    terminal->reads = {"ok\r"};
    char value[8]{};
    Gistat status = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, value, sizeof(value), &status));

    ASSERT_EQ(GOK, status);
    EXPECT_STREQ("ok", value);
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bKA1\x1f\x1bLV1\rString: "));
    EXPECT_NE(std::string::npos, terminal->output.find("\x1bLV0\x1bKA0\x1f"));
}

TEST_P(TestTek4115Input, readsAValuatorEnteredInTheDialog)
{
    terminal->reads = {"0.25\r"};
    Gqval value{};

    ASSERT_EQ(GERROR_NONE, greqval(wsId, 1, &value));

    ASSERT_EQ(GOK, value.status);
    EXPECT_FLOAT_EQ(0.25f, value.value);
}

TEST_P(TestTek4115Input, readsAChoiceEnteredInTheDialog)
{
    terminal->reads = {"3\r"};
    Gchoice choice{};

    ASSERT_EQ(GERROR_NONE, greqchoice(wsId, 1, &choice));

    ASSERT_EQ(GC_OK, choice.status);
    EXPECT_EQ(3, choice.choice);
}

TEST_P(TestTek4115Input, picksTheRetainedSegmentAtTheGinPosition)
{
    ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    ASSERT_EQ(GERROR_NONE, gcreateseg(41));
    Gpoint points[]{{0, 0.75f}, {1, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetdet(41, GDETECTABLE));
    terminal->reads = {cursorReport('a')};
    Gqpick result{};

    ASSERT_EQ(GERROR_NONE, greqpick(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_EQ(41, result.pick.segment);
}

TEST_P(TestTek4115Input, samplesTheCurrentGinPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GNOECHO));
    terminal->reads = {cursorReport('a')};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_FLOAT_EQ(0.5f, result.position.x);
    EXPECT_FLOAT_EQ(0.75f, result.position.y);
}

TEST_P(TestTek4115Input, queuesAnEventWithTheCurrentGinPosition)
{
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GNOECHO));
    terminal->reads = {cursorReport('a')};
    Gevent event{};
    Gloc result{};

    ASSERT_EQ(GERROR_NONE, gawaitevent(0, &event));
    ASSERT_EQ(GERROR_NONE, ggetloc(&result));

    ASSERT_EQ(GLOCATOR, event.inputClass);
    EXPECT_FLOAT_EQ(0.5f, result.position.x);
    EXPECT_FLOAT_EQ(0.75f, result.position.y);
}

INSTANTIATE_TEST_SUITE_P(Modes, TestTek4115Input, testing::Bool());

class TestTek4115PreservingStream : public TestTek4115Input
{
protected:
    TestTek4115PreservingStream() : TestTek4115Input(true) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTek4115Input::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    Gint drawVector()
    {
        Gpoint points[]{{0.0f, 0.0f}, {1.0f, 1.0f}};
        return gpolyline(2, points);
    }
};

TEST_P(TestTek4115PreservingStream, cancelsTheInterruptedCommandBeforeRecoveringTheParser)
{
    terminal->failNextWrite = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, drawVector());
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string_view expected = GetParam() ? "\x1bKC\x1b%!0\x1bUX16"
        : "\x1bKC\x1b%!0\x1bUX03";
    EXPECT_EQ((terminal_test::TerminalBytes{std::string{expected}}),
        (terminal_test::TerminalBytes{terminal->output.substr(0, expected.size())}));
}

TEST_P(TestTek4115PreservingStream, leavesTheInheritedViewAndPictureIntactDuringRecovery)
{
    terminal->failNextWrite = true;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, drawVector());
    terminal->output.clear();

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bRD"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bRV"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1bRW"));
    EXPECT_EQ(std::string::npos, terminal->output.find("\x1b\x0c"));
}

INSTANTIATE_TEST_SUITE_P(Modes, TestTek4115PreservingStream, testing::Bool());

class TestTek4115Drawing : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4115Drawing() : TestTerminalCapture(GWSTYPE_TEK4115_OPTION23, false, "tek32:") {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestTek4115Drawing, drawsALineInTheRequestedColor)
{
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(201));
    Gpoint points[]{{0, 0}, {0.5f, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bMLL9\x1d" "00`0`0\x1f"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4115Drawing, configuresAdditionsOnlyFixupForResidentSegments)
{
    const std::string output = readOutput().bytes;

    EXPECT_NE(std::string::npos, output.find("\x1bRF2"));
}

class TestTek4115Resident : public TestTek4115Drawing
{
protected:
    static constexpr Gint segment = 101;
    Gpoint points[2]{{0.25f, 0.25f}, {0.75f, 0.75f}};

    void beginSegment()
    {
        ASSERT_EQ(GERROR_NONE, gcreateseg(segment));
    }

    void defineSimpleSegment()
    {
        ASSERT_NO_FATAL_FAILURE(beginSegment());
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
        ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    }
};

TEST_F(TestTek4115Resident, movesTheResidentImageAndRenewsTheActiveView)
{
    ASSERT_NO_FATAL_FAILURE(defineSimpleSegment());
    const std::size_t before = readOutput().bytes.size();
    const Gfloat translation[2][3]{{1, 0, 0.125f}, {0, 1, 0}};

    ASSERT_EQ(GERROR_NONE, gsetsegtran(segment, translation));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, output.find("\x1bSI;"));
    EXPECT_NE(std::string::npos, output.find("\x1bKN1"));
    EXPECT_EQ(std::string::npos, output.find("\x1bLG"));
}

TEST_F(TestTek4115Resident, renewsTheActiveViewWhenAResidentSegmentIsHidden)
{
    ASSERT_NO_FATAL_FAILURE(defineSimpleSegment());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetvis(segment, GINVISIBLE));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bSV;0\x1bKN1"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4115Resident, replaysAnOverBudgetDefinitionFromTheHost)
{
    ASSERT_NO_FATAL_FAILURE(beginSegment());
    std::vector<Gpoint> vertices(1600, points[0]);
    for (std::size_t index = 1; index < vertices.size(); index += 2)
    {
        vertices[index] = points[1];
    }
    ASSERT_EQ(GERROR_NONE, gpolyline(static_cast<Gint>(vertices.size()), vertices.data()));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find('\x1d'));
    EXPECT_EQ(std::string::npos, output.find("\x1bSO"));
}

TEST_F(TestTek4115Resident, replaysAPixelDefinitionFromTheHost)
{
    ASSERT_NO_FATAL_FAILURE(beginSegment());
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint index = 201;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &index));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, output.find("\x1bRR"));
    EXPECT_EQ(std::string::npos, output.find("\x1bSO"));
}

TEST_F(TestTek4115Drawing, drawsAnIndexedNativeMarker)
{
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(201));
    Gpoint point{0.5f, 0.5f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bMG1\x1bMLL9\x1bMM2\x1bLH\x60" "0\x60" "0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4115Drawing, drawsPrintableTextUsingTheNativeFont)
{
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(9.0f / 1023));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(201));
    Gpoint point{120.0f / 1023, 120.0f / 1023};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gtext(&point, "A"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{
        "\x1bMQ2\x1bMF0\x1bMR00\x1bMC791\x1bMTL9\x1bLFG8G8\x1bLT1A"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestTek4115Drawing, drawsASolidNativePanelInTheRequestedIndex)
{
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(201));
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, output.find("\x1bMS013\x1bMLL9\x1bMPL)\x1bLP"));
    ASSERT_GE(output.size(), 3u);
    EXPECT_EQ("\x1bLE", output.substr(output.size() - 3));
}

TEST_F(TestTek4115Drawing, drawsAsymmetricIndexedCellsWithNativeRasterRectangles)
{
    Grect rectangle{{10.25f / 1023, 22.25f / 1023}, {12.25f / 1023, 20.25f / 1023}};
    Gidim dimensions{2, 2};
    Gint indices[]{201, 1, 2, 0};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, indices));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const terminal_test::TerminalBytes expected{"\x1bRU1;8"
        "\x1bRR;A6;A6L9\x1bRR<A6<A61\x1bRR;A5;A52\x1bRR<A5<A50"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}
}
