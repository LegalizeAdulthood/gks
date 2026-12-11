#include <hp_test_stream.h>
#include <terminal_capture.h>
#include <gks/gks.h>
#include <gks/tek402x.h>

namespace
{
class TestTek4025 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4025() : TestTerminalCapture(GWSTYPE_TEK4025) {}
};

TEST_F(TestTek4025, opensGraphicsWorkspaceAndMonitor)
{
    const terminal_test::TerminalBytes expected{"!WOR 16\r!MON H K\r!GRA 1,16,1,80\r!SHR N\r"};

    const terminal_test::TerminalBytes output = readOutput();

    EXPECT_EQ(expected, output);
}

TEST_F(TestTek4025, inquiresGraphicsWorkspaceSize)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4025, &size));

    EXPECT_EQ(640, size.raster.x);
    EXPECT_EQ(224, size.raster.y);
}

TEST_F(TestTek4025, erasesGraphicsWithoutErasingMonitor)
{
    const terminal_test::TerminalBytes before = readOutput();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_EQ((terminal_test::TerminalBytes{before.bytes + "!ERA G\r"}), readOutput());
}

TEST_F(TestTek4025, closesWithoutResizingWorkspace)
{
    const terminal_test::TerminalBytes before = readOutput();

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));

    EXPECT_EQ((terminal_test::TerminalBytes{before.bytes + "!MON H K\r"}), readOutput());
}

class TestTek4025Vectors : public TestTek4025
{
protected:
    void SetUp() override
    {
        TestTek4025::SetUp();
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }

    std::string drawTwoPaths()
    {
        const terminal_test::TerminalBytes before = readOutput();
        Gpoint largeCoordinates[]{{0.7f, 0.7f}, {0.71f, 0.71f}};
        Gpoint adjacentCoordinates[]{{0.72f, 0.72f}, {0.73f, 0.72f}};
        EXPECT_EQ(GERROR_NONE, gpolyline(2, largeCoordinates));
        EXPECT_EQ(GERROR_NONE, gpolyline(2, adjacentCoordinates));
        EXPECT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
        return readOutput().bytes.substr(before.bytes.size());
    }
};

TEST_F(TestTek4025Vectors, choosesRelativeCoordinatesAfterAbsoluteVector)
{
    const std::string rendered = drawTwoPaths();

    EXPECT_NE(std::string::npos, rendered.find("!VEC70,70,71,71\r!RVE1,1,1,0\r"));
}

TEST_F(TestTek4025Vectors, leavesUnchangedLineStateSelected)
{
    const std::string rendered = drawTwoPaths();

    const std::size_t first = rendered.find("!LIN 1\r");
    ASSERT_NE(std::string::npos, first);
    EXPECT_EQ(first, rendered.rfind("!LIN 1\r"));
}


TEST_F(TestTek4025Vectors, plotsDotsInNativePointMode)
{
    Gpoint centers[]{{0.20f, 0.30f}, {0.21f, 0.31f}};
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));

    ASSERT_EQ(GERROR_NONE, gpolymarker(2, centers));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!LIN P\r!VEC20,30,20,30,21,31\r"));
}


class TestTek4025Fill : public TestTek4025Vectors, public testing::WithParamInterface<Gflinter>
{
};

TEST_P(TestTek4025Fill, drawsFillWithVectors)
{
    Gpoint outline[]{{0.2f, 0.3f}, {0.40f, 0.3f}, {0.40f, 0.5f}, {0.2f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GetParam()));

    ASSERT_EQ(GERROR_NONE, gfillarea(4, outline));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!VEC"));
}

INSTANTIATE_TEST_SUITE_P(Interiors, TestTek4025Fill, testing::Values(GHOLLOW, GSOLID, GHATCH, GPATTERN));


TEST_F(TestTek4025Vectors, drawsAndErasesIndexedCellRuns)
{
    Grect rectangle{{0.20f, 0.34f}, {0.26f, 0.30f}};
    Gidim dimensions{3, 2};
    Gint colors[]{1, 1, 0, 0, 1, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes;
    EXPECT_LT(output.find("!LIN 1\r!VEC20,34,23,34\r"), output.find("!LIN E\r")) << testing::PrintToString(output);
}


class TestTek4025Text : public TestTek4025Vectors
{
protected:
    void SetUp() override
    {
        TestTek4025Vectors::SetUp();
        Gtxfp font{1, GP_STRING};
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.09f));
    }

    Gpoint origin{0.16f, 0.28f};
};

TEST_F(TestTek4025Text, delimitsCellAlignedNativeText)
{
    ASSERT_EQ(GERROR_NONE, gtext(&origin, "A/|B"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!STR #A/|B#\r"));
}

TEST_F(TestTek4025Text, measuresCellAdvancesForNativeText)
{
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &origin, "AB", &extent));

    EXPECT_FLOAT_EQ(origin.x + 0.16f, extent.concat.x);
}

TEST_F(TestTek4025Text, usesStrokesToPreserveGraphicsInTextCells)
{
    Gpoint line[]{{0.16f, 0.3f}, {0.30f, 0.3f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));

    ASSERT_EQ(GERROR_NONE, gtext(&origin, "AB"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("!STR"));
}


class TestTek4025Keyboard : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        gks::setWorkstationFactoryForTest([this]([[maybe_unused]] const Gconn *address) {
            std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
            stream = sink.get();
            stream->duplex = true;
            return workstationType() == GWSTYPE_TEK4027 ? gks::openTek4027WithSink(std::move(sink))
                : gks::openTek4025WithSink(std::move(sink));
        });
        const Gint opened = gopenws(wsId, nullptr, workstationType());
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, opened);
    }

    void TearDown() override
    {
        if (getGksOpState() == GWSOP)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        TestGKSOpen::TearDown();
    }

    virtual Gwstype workstationType() const { return GWSTYPE_TEK4025; }

    static constexpr Gint wsId = 17;
    Hp2393aStream *stream = nullptr;
};

TEST_F(TestTek4025Keyboard, requestsMonitorStringAcrossReadBoundaries)
{
    stream->replies = {"Te", "k\r"};
    char text[16]{};
    Gistat status = GNONE;

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, text, sizeof(text), &status));
    ASSERT_EQ(GOK, status);

    EXPECT_STREQ("Tek", text);
}

TEST_F(TestTek4025Keyboard, restoresLocalEchoAfterCancel)
{
    stream->replies = {"\x1b"};
    char text[16]{};
    Gistat status = GOK;
    stream->output.clear();

    ASSERT_EQ(GERROR_NONE, greqstring(wsId, 1, text, sizeof(text), &status));

    EXPECT_EQ("!ECH L\r", stream->output.substr(stream->output.size() - 7));
}


TEST_F(TestTek4025Keyboard, samplesAvailableMonitorKeys)
{
    char text[16]{};
    stream->replies = {"M", "O"};

    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gsamplestring(wsId, 1, text, sizeof(text)));

    EXPECT_STREQ("MO", text);
}

TEST_F(TestTek4025Keyboard, deliversTriggeredMonitorStringAsAnEvent)
{
    char text[16]{};
    Gevent event{};
    stream->replies = {"OK\r"};

    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GEVENT, GNOECHO));
    ASSERT_EQ(GERROR_NONE, gawaitevent(0.01f, &event));
    ASSERT_EQ(GERROR_NONE, ggetstring(text, sizeof(text)));

    EXPECT_STREQ("OK", text);
}

TEST_F(TestTek4025Keyboard, disarmingSampleRestoresMonitorEcho)
{
    char text[16]{};
    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GSAMPLE, GECHO));
    ASSERT_EQ(GERROR_NONE, gsamplestring(wsId, 1, text, sizeof(text)));

    ASSERT_EQ(GERROR_NONE, gsetstringmode(wsId, 1, GREQUEST, GECHO));

    EXPECT_NE(std::string::npos, stream->output.rfind("!ECH L\r"));
}


class TestTek4027 : public terminal_test::TestTerminalCapture
{
protected:
    TestTek4027() : TestTerminalCapture(GWSTYPE_TEK4027) {}
};

TEST_F(TestTek4027, opensGraphicsWorkspaceWithOneMonitorRow)
{
    const std::string workspace = "!WOR 33\r!MON H K\r!GRA 1,33,1,80\r!SHR N\r";

    const terminal_test::TerminalBytes output = readOutput();

    EXPECT_EQ((terminal_test::TerminalBytes{workspace}),
        (terminal_test::TerminalBytes{output.bytes.substr(0, workspace.size())}));
}

TEST_F(TestTek4027, reportsVisibleGraphicsBounds)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4027, &size));

    EXPECT_EQ(462, size.raster.y);
}

TEST_F(TestTek4027, clearsGraphicsWithoutResizingWorkspace)
{
    const std::size_t initial = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    EXPECT_EQ((terminal_test::TerminalBytes{"!ERA G C7\r"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(initial)}));
}


TEST_F(TestTek4027, quantizesRgbToFourLevelsPerChannel)
{
    Gcobundl requested{0.40f, 0.7f, 0.95f};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &requested));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!MIX C2 33,67,100\r"));
}

TEST_F(TestTek4027, skipsUnchangedRealizedPaletteEntries)
{
    Gcobundl first{0.40f, 0.70f, 0.95f};
    Gcobundl second{0.42f, 0.72f, 0.97f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &first));
    const terminal_test::TerminalBytes before = readOutput();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 3, &second));

    EXPECT_EQ(before, readOutput());
}

TEST_F(TestTek4027, mapsBackgroundToTerminalIndexSeven)
{
    Gcobundl requested{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &requested));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!MIX C7 0,0,100\r"));
}


class TestTek4027Draw : public TestTek4027
{
protected:
    void SetUp() override
    {
        TestTek4027::SetUp();
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestTek4027Draw, selectsIndexedColorForNativeVectors)
{
    Gpoint points[]{{0.20f, 0.30f}, {0.22f, 0.31f}};
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!COL C3\r!LIN 1\r!VEC"));
}

TEST_F(TestTek4027Draw, selectsIndexedColorForNativeDots)
{
    Gpoint center{0.20f, 0.30f};
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(3));

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &center));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!COL C2\r!LIN P\r!VEC"));
}


TEST_F(TestTek4027Draw, fillsCompletePolygonNatively)
{
    Gpoint points[]{{0.2f, 0.3f}, {0.4f, 0.3f}, {0.4f, 0.5f}, {0.2f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, gfillarea(4, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!POL20,30,40,30,40,50,20,50\r"));
}

TEST_F(TestTek4027Draw, definesCompatibleCellPatternNatively)
{
    Gpoint points[]{{0.2f, 0.3f}, {0.4f, 0.3f}, {0.4f, 0.5f}, {0.2f, 0.5f}};
    Gint indices[]{1, 2};
    const Gptbundl tile{{2, 1}, indices};
    Gpoint size{0.08f, 0.14f};
    Gpoint reference{0, 0};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &tile));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));

    ASSERT_EQ(GERROR_NONE, gfillarea(4, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!PAT P0 C0 C1 15,15"));
}


TEST_F(TestTek4027Draw, drawsHollowCircleWithNativeCommand)
{
    Gpoint points[]{{0.5f, 0.5f}, {0.6f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));

    ASSERT_EQ(GERROR_NONE, ggdp(2, points, GGDP_CIRCLE, nullptr));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1d!r!R\x1f!CIR 10\r"));
}

TEST_F(TestTek4027Draw, drawsSolidSectorWithNativePieCommand)
{
    Gpoint points[]{{0.6f, 0.5f}, {0.5f, 0.6f}, {0.4f, 0.5f}};
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));

    ASSERT_EQ(GERROR_NONE, ggdp(3, points, GGDP_SECTOR, nullptr));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!PIE 10,0,180\r"));
}


TEST_F(TestTek4027Draw, batchesIndexedColorRunsInCellArrays)
{
    Grect rectangle{{0.20f, 0.34f}, {0.26f, 0.30f}};
    Gidim dimensions{3, 2};
    Gint indices[]{2, 2, 4, 0, 3, 3};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, indices));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string output = readOutput().bytes;
    EXPECT_LT(output.find("!COL C1\r!LIN 1\r!VEC20,34,23,34\r"), output.find("!COL C3\r"))
        << testing::PrintToString(output);
}


TEST_F(TestTek4027Draw, positionsNativeColoredTextWithoutPlottingADot)
{
    Gpoint position{0.16f, 0.28f};
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    Gcobundl red{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &red));
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.09f));

    ASSERT_EQ(GERROR_NONE, gtext(&position, "RED"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("\x1d | P\x1f!STR /RED/\r"));
}


class TestTek4027Gin : public TestTek4025Keyboard
{
protected:
    Gwstype workstationType() const override { return GWSTYPE_TEK4027; }

    void SetUp() override
    {
        TestTek4025Keyboard::SetUp();
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }
};

TEST_F(TestTek4027Gin, requestsPositionFromFragmentedCrosshairReport)
{
    stream->replies = {"!DA", "T 03,013,025", ",030,001;"};
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    ASSERT_EQ(GOK, result.status);
    EXPECT_FLOAT_EQ(0.25f, result.loc.position.x);
    EXPECT_FLOAT_EQ(0.30f, result.loc.position.y);
}

TEST_F(TestTek4027Gin, samplesWithoutWaitingForCrosshairTrigger)
{
    stream->replies = {"!ANS 03,001,040,050;"};
    Gloc result{};
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GSAMPLE, GECHO));

    ASSERT_EQ(GERROR_NONE, gsampleloc(wsId, 1, &result));

    EXPECT_FLOAT_EQ(0.40f, result.position.x);
    EXPECT_FLOAT_EQ(0.50f, result.position.y);
}

TEST_F(TestTek4027Gin, reportsLocatorEventOnCrosshairTrigger)
{
    stream->replies = {"!DAT 03,032,055,033,001;"};
    Gloc result{};
    Gevent event{};
    ASSERT_EQ(GERROR_NONE, gsetlocmode(wsId, 1, GEVENT, GECHO));

    ASSERT_EQ(GERROR_NONE, gawaitevent(0.01f, &event));
    ASSERT_EQ(GERROR_NONE, ggetloc(&result));

    EXPECT_FLOAT_EQ(0.55f, result.position.x);
    EXPECT_FLOAT_EQ(0.33f, result.position.y);
}

TEST_F(TestTek4027Gin, disarmsCrosshairOnCancel)
{
    stream->replies = {"\x1b"};
    stream->output.clear();
    Gqloc result{};

    ASSERT_EQ(GERROR_NONE, greqloc(wsId, 1, &result));

    EXPECT_NE(std::string::npos, stream->output.find("!DISA\r"));
}


TEST_F(TestTek4025Vectors, choosesRegularLongDashes)
{
    Gpoint points[]{{0.2f, 0.3f}, {0.5f, 0.3f}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_LONG_DASHED));

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!LIN 7\r"));
}

TEST_F(TestTek4027Draw, drawsBackgroundDashesWithoutErasingTheirGaps)
{
    Gpoint points[]{{0.2f, 0.3f}, {0.5f, 0.3f}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(0));

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("!COL C7\r!LIN 3\r"));
}

TEST_F(TestGKSOpen, rejectsUnsupportedTek4025GraphicsOption)
{
    constexpr Gint workId = 17;

    const Gint status = gopenws(workId, "memory=22:invalid-tek4025.bin", GWSTYPE_TEK4025);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
}
