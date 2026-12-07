#include <gks/tek4115.h>
#include <request_byte_stream.h>
#include <terminal_capture.h>

#include <array>

namespace
{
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

    const terminal_test::TerminalBytes expected{"\x1bMLL9\x1bLF00\x1bLG\x60" "0\x60" "0"};
    EXPECT_EQ(expected, (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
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
