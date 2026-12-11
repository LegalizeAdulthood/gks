#include <terminal_capture.h>

#include <gks/gks.h>
#include <gks/character_terminal.h>
#include <gks/display_escapes.h>
#include <gks/regis.h>

namespace
{
class TestVt125ExternalColor : public terminal_test::TestTerminalCapture
{
public:
    TestVt125ExternalColor() : TestTerminalCapture(GWSTYPE_VT125_COLOR) {}

protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

TEST_F(TestVt125ExternalColor, reportsFourExternalColorEntries)
{
    Gcofac facilities{};
    Gint count{};

    const Gint status = ginqcolorfacil(GWSTYPE_VT125_COLOR, 0, &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GCOLOR, facilities.coavail);
    EXPECT_EQ(4, facilities.colors);
}

TEST_F(TestVt125ExternalColor, mapsColorWithoutChangingTheMonochromeIntensity)
{
    Gcobundl requested{0.54f, 0.20f, 0.01f};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1pS(M2(AH150L33S100))\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestVt125ExternalColor, reportsTwoBitRgbRealization)
{
    Gcobundl requested{0.54f, 0.20f, 0.01f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    Gcobundl realized{};

    const Gint status = ginqcolorrepvalue(wsId, 2, GREALIZED, &realized);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(2.0f / 3, realized.red);
    EXPECT_FLOAT_EQ(1.0f / 3, realized.green);
    EXPECT_FLOAT_EQ(0, realized.blue);
}

TEST_F(TestVt125ExternalColor, keepsTheStoredPixelIndexAfterAColorChange)
{
    Grect rectangle{{0.25f, 0.5f}, {0.5f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint color = 2;
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint position{0.375f, 0.375f};
    Gcobundl requested{0, 1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &requested));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    Gint readback{};

    const Gint status = ginqpixel(wsId, &position, &readback);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(color, readback);
}

class RegisGraphicsCapture : public terminal_test::TestTerminalCapture
{
protected:
    explicit RegisGraphicsCapture(Gwstype type = GWSTYPE_VT125, bool preserve = false,
        std::string_view prefix = {})
        : TestTerminalCapture(type, preserve, prefix) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(TestTerminalCapture::SetUp());
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
    }
};

struct RegisPositionCase
{
    Gwstype type;
    const char *commands;
};

void PrintTo(const RegisPositionCase &test, std::ostream *output)
{
    *output << "workstation type " << test.type;
}

class TestRegisPositionCompression : public RegisGraphicsCapture,
    public testing::WithParamInterface<RegisPositionCase>
{
protected:
    TestRegisPositionCompression() : RegisGraphicsCapture(GetParam().type) {}
};

TEST_P(TestRegisPositionCompression, shortensClippedVectorsInLogicalCoordinates)
{
    Gpoint path[]{{0.98f, 0.50f}, {0.99f, 0.50f}, {1.01f, 0.54f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(3, path));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(GetParam().commands, before));
}

TEST_P(TestRegisPositionCompression, usesOnePixelVectorPerHorizontalDashSegment)
{
    Gpoint path[]{{0.20f, 0.20f}, {0.40f, 0.20f}, {0.60f, 0.20f},
        {0.40f, 0.20f}, {0.20f, 0.20f}};
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(5, path));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("V(W(M20))0044", before));
}

TEST_P(TestRegisPositionCompression, measuresPixelVectorsInTheProfilesVerticalUnits)
{
    const Gwstype type = GetParam().type;
    const Gfloat top = type == GWSTYPE_VT240 || type == GWSTYPE_VT241 ? 0.30f : 0.40f;
    Gpoint path[]{{0.20f, 0.20f}, {0.40f, 0.20f}, {0.40f, top},
        {0.20f, top}, {0.20f, 0.20f}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gpolyline(5, path));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.find("V(W(M20))0246", before));
}

INSTANTIATE_TEST_SUITE_P(Profiles, TestRegisPositionCompression, testing::Values(
    RegisPositionCase{GWSTYPE_VT125, "P[98,378]V[99][+1,-4]"},
    RegisPositionCase{GWSTYPE_VT125_COLOR, "P[98,378]V[99][+1,-4]"},
    RegisPositionCase{GWSTYPE_VT240, "P[98,378]V[99][+1,-4]"},
    RegisPositionCase{GWSTYPE_VT241, "P[98,378]V[99][+1,-4]"},
    RegisPositionCase{GWSTYPE_VT330, "P[98,429]V[99][+1,-2]"},
    RegisPositionCase{GWSTYPE_VT340, "P[98,429]V[99][+1,-2]"},
    RegisPositionCase{GWSTYPE_GIGI, "P[98,378]V[99][+1,-4]"}));

class TestVt125NativeView : public RegisGraphicsCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestVt125NativeView() : RegisGraphicsCapture(GetParam()) {}

    Gint changeView(const Gdisplayview &view)
    {
        Gescin input{};
        input.workstation = {wsId, &view, sizeof(view)};
        return gescape(GESC_DISPLAY_SET_VIEW, &input, 0, nullptr, nullptr);
    }
};

TEST_P(TestVt125NativeView, setsIndependentScaleAndWraparoundMemoryOrigin)
{
    const Gdisplayview requested{{760, 5}, {2, 1}};
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, changeView(requested));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1pS(S(X2Y1))S[760,500]\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestVt125NativeView, pansWithoutRewritingTheScale)
{
    ASSERT_EQ(GERROR_NONE, changeView({{0, 255}, {2, 1}}));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, changeView({{101, 235}, {2, 1}}));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1pS[101,40]\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestVt125NativeView, keepsTheLogicalDrawingCoordinates)
{
    ASSERT_EQ(GERROR_NONE, changeView({{101, 235}, {2, 1}}));
    const std::size_t before = readOutput().bytes.size();
    Gpoint line[]{{0.0f, 0.0f}, {1.0f, 1.0f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));

    EXPECT_NE(std::string::npos, readOutput().bytes.substr(before).find("P[0,478]V[100,278]"));
}

INSTANTIATE_TEST_SUITE_P(Raster, TestVt125NativeView,
    testing::Values(GWSTYPE_VT125, GWSTYPE_VT125_COLOR));

class TestVt24xScroll : public RegisGraphicsCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestVt24xScroll() : RegisGraphicsCapture(GetParam()) {}

    Gint scroll(Gipoint delta)
    {
        const Gdisplayscroll request{delta};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_DISPLAY_SCROLL_BITMAP, &input, 0, nullptr, nullptr);
    }

    void drawCell()
    {
        Grect cell{{0.1f, 0.2f}, {0.13f, 0.17f}};
        Gidim dimensions{1, 1};
        Gint index = 2;
        ASSERT_EQ(GERROR_NONE, gcellarray(&cell, &dimensions, &index));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }
};

TEST_P(TestVt24xScroll, encodesTheNewUpperLeftInPhysicalAddressUnits)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, scroll({8, 3}));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bP1pS[-8,+6]\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_P(TestVt24xScroll, movesAStoredPixelInTheRasterShadow)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    ASSERT_EQ(GERROR_NONE, scroll({8, 3}));
    const Gpoint moved{0.19f, 0.21f};
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &moved, &index));

    EXPECT_EQ(2, index);
}

TEST_P(TestVt24xScroll, forgetsPixelsDiscardedPastTheRasterEdge)
{
    ASSERT_NO_FATAL_FAILURE(drawCell());
    ASSERT_EQ(GERROR_NONE, scroll({gks::vt240Width, 0}));
    const Gpoint original{0.11f, 0.18f};
    Gint index = -1;

    const Gint status = ginqpixel(wsId, &original, &index);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_READING_WS, status);
}

TEST_P(TestVt24xScroll, redrawsRetainedCellsAtTheirOriginalCoordinates)
{
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(drawCell());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, scroll({8, 3}));
    const Gpoint original{0.11f, 0.18f};
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &original, &index));

    EXPECT_EQ(2, index);
}

INSTANTIATE_TEST_SUITE_P(Raster, TestVt24xScroll,
    testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class TestVt3xxPages : public RegisGraphicsCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestVt3xxPages() : RegisGraphicsCapture(GetParam(), false, "pages=2:") {}

    Gint setPages(Gint drawing, Gint displayed)
    {
        const Gdisplaypages pages{drawing, displayed};
        Gescin input{};
        input.workstation = {wsId, &pages, sizeof(pages)};
        return gescape(GESC_DISPLAY_SET_PAGES, &input, 0, nullptr, nullptr);
    }

    void drawCell(Gint index)
    {
        Grect cell{{0.2f, 0.35f}, {0.3f, 0.25f}};
        Gidim dimensions{1, 1};
        ASSERT_EQ(GERROR_NONE, gcellarray(&cell, &dimensions, &index));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }
};

TEST_P(TestVt3xxPages, drawsIntoTheHiddenPageBeforeDisplaySelection)
{
    const std::size_t before = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, setPages(1, 0));
    ASSERT_NO_FATAL_FAILURE(drawCell(2));

    ASSERT_EQ(GERROR_NONE, setPages(1, 1));

    const std::string commands = readOutput().bytes.substr(before);
    const std::size_t drawing = commands.find("P(P1)");
    const std::size_t cell = commands.find("V[");
    const std::size_t display = commands.find("S(P1)");
    ASSERT_NE(std::string::npos, display);
    EXPECT_LT(drawing, cell);
    EXPECT_LT(cell, display);
}

TEST_P(TestVt3xxPages, restoresTheDrawingPageShadow)
{
    ASSERT_NO_FATAL_FAILURE(drawCell(2));
    ASSERT_EQ(GERROR_NONE, setPages(1, 0));
    ASSERT_NO_FATAL_FAILURE(drawCell(3));
    ASSERT_EQ(GERROR_NONE, setPages(0, 0));
    const Gpoint position{0.25f, 0.30f};
    Gint pixel = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &position, &pixel));

    EXPECT_EQ(2, pixel);
}

TEST_P(TestVt3xxPages, clearsTheHiddenPageWithoutChangingTheDisplayedPage)
{
    ASSERT_EQ(GERROR_NONE, setPages(1, 0));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("P[0,0]V(W(S1,S[,479]))[799,0]"));
    EXPECT_EQ(std::string::npos, commands.find("S(P1)"));
}

INSTANTIATE_TEST_SUITE_P(SecondPage, TestVt3xxPages,
    testing::Values(GWSTYPE_VT330, GWSTYPE_VT340));

class TestRegisWriteControls : public RegisGraphicsCapture,
    public testing::WithParamInterface<Gwstype>
{
protected:
    TestRegisWriteControls() : RegisGraphicsCapture(GetParam()) {}

    Gint setWrite(const Gregiswrite &settings)
    {
        Gescin input{};
        input.workstation = {wsId, &settings, sizeof(settings)};
        return gescape(GESC_REGIS_SET_WRITE_CONTROLS, &input, 0, nullptr, nullptr);
    }

    void drawCell(Gint index)
    {
        Grect cell{{0.2f, 0.35f}, {0.3f, 0.25f}};
        Gidim dimensions{1, 1};
        ASSERT_EQ(GERROR_NONE, gcellarray(&cell, &dimensions, &index));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    }

    static constexpr Gpoint sample{0.25f, 0.30f};
};

TEST_P(TestRegisWriteControls, erasesOnlyTheWritablePlane)
{
    ASSERT_NO_FATAL_FAILURE(drawCell(3));
    ASSERT_EQ(GERROR_NONE, setWrite({GREGIS_ERASE, 1, {}, {}}));
    ASSERT_NO_FATAL_FAILURE(drawCell(1));
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &index));

    EXPECT_EQ(2, index);
}

TEST_P(TestRegisWriteControls, complementsOnlyTheWritablePlane)
{
    ASSERT_NO_FATAL_FAILURE(drawCell(3));
    ASSERT_EQ(GERROR_NONE, setWrite({GREGIS_COMPLEMENT, 2, {}, {}}));
    ASSERT_NO_FATAL_FAILURE(drawCell(1));
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &index));

    EXPECT_EQ(1, index);
}

TEST_P(TestRegisWriteControls, skipsAnUnchangedModeAndPlaneMask)
{
    const Gregiswrite settings{GREGIS_COMPLEMENT, 2, {}, {}};
    ASSERT_EQ(GERROR_NONE, setWrite(settings));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, setWrite(settings));

    EXPECT_EQ(before, readOutput().bytes.size());
}

INSTANTIATE_TEST_SUITE_P(TwoPlanes, TestRegisWriteControls,
    testing::Values(GWSTYPE_VT125, GWSTYPE_VT240, GWSTYPE_VT241));

class TestVt125CustomWrite : public TestRegisWriteControls {};

TEST_P(TestVt125CustomWrite, appliesTheCustomTableAfterSelectingTheForeground)
{
    ASSERT_NO_FATAL_FAILURE(drawCell(3));
    const Gregiswrite settings{GREGIS_CUSTOM, 3, {0, 0, 0, 2}, {0, 1, 2, 3}};
    ASSERT_EQ(GERROR_NONE, setWrite(settings));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(drawCell(1));

    const std::string commands = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, commands.find("W(I1)W(W0(P0,N0)1(P0,N1)2(P0,N2)3(P2,N3))"));
}

TEST_P(TestVt125CustomWrite, looksUpTheNewIndexUsingTheOldPixel)
{
    ASSERT_NO_FATAL_FAILURE(drawCell(3));
    ASSERT_EQ(GERROR_NONE, setWrite({GREGIS_CUSTOM, 3, {0, 0, 0, 2}, {0, 1, 2, 3}}));
    ASSERT_NO_FATAL_FAILURE(drawCell(1));
    Gint index = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &sample, &index));

    EXPECT_EQ(2, index);
}

INSTANTIATE_TEST_SUITE_P(Vt125, TestVt125CustomWrite, testing::Values(GWSTYPE_VT125));

class TestGigiWriteBlink : public RegisGraphicsCapture
{
protected:
    TestGigiWriteBlink() : RegisGraphicsCapture(GWSTYPE_GIGI) {}

    Gint setBlink(Gint enabled)
    {
        const Ggigiblink request{enabled};
        Gescin input{};
        input.workstation = {wsId, &request, sizeof(request)};
        return gescape(GESC_GIGI_SET_WRITE_BLINK, &input, 0, nullptr, nullptr);
    }
};

TEST_F(TestGigiWriteBlink, selectsAlternateWriting)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, setBlink(1));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bPp;W(A1)\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestGigiWriteBlink, returnsFutureWritesToSteadyMode)
{
    ASSERT_EQ(GERROR_NONE, setBlink(1));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, setBlink(0));

    EXPECT_EQ((terminal_test::TerminalBytes{"\x1bPp;W(A0)\x1b\\"}),
        (terminal_test::TerminalBytes{readOutput().bytes.substr(before)}));
}

TEST_F(TestGigiWriteBlink, retainsTheBaseCellColorDuringBlink)
{
    ASSERT_EQ(GERROR_NONE, setBlink(1));
    Grect cell{{0.12f, 0.3f}, {0.24f, 0.2f}};
    Gidim dimensions{1, 1};
    Gint ink = 3;
    ASSERT_EQ(GERROR_NONE, gcellarray(&cell, &dimensions, &ink));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPOSTPONE));
    const Gpoint position{0.18f, 0.25f};
    Gint readback = -1;

    ASSERT_EQ(GERROR_NONE, ginqpixel(wsId, &position, &readback));

    EXPECT_EQ(ink, readback);
}

class TestVt125Glyph : public RegisGraphicsCapture
{
protected:
    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Gtxfp font{10, GP_STRING};
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    }

    void label(const char *value)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, value));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Gpoint anchor{0.25f, 0.25f};
};

TEST_F(TestVt125Glyph, loadsACellOnlyOnceWhenTheDigitRepeats)
{
    ASSERT_NO_FATAL_FAILURE(label("22"));

    const std::string bytes = readOutput().bytes;
    const std::string definition = "L(A3\"GKSNum\")\"2\"";
    const std::size_t offset = bytes.find(definition);
    ASSERT_NE(std::string::npos, offset);
    EXPECT_EQ(std::string::npos, bytes.find(definition, offset + 1));
    EXPECT_NE(std::string::npos, bytes.find(";T(A3)", offset));
}

TEST_F(TestVt125Glyph, reportsTheSameCellAdvanceAsNativeText)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "22", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.43f, extent.concat.x);
    EXPECT_FLOAT_EQ(0.43f, extent.corner_3.x);
}

class TestVt125GlyphPreserve : public RegisGraphicsCapture
{
public:
    TestVt125GlyphPreserve() : RegisGraphicsCapture(GWSTYPE_VT125, true) {}
};

TEST_F(TestVt125GlyphPreserve, leavesTheTerminalAlphabetUnmodified)
{
    Gtxfp font{10, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    Gpoint anchor{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "22"));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("L(A3"));
}

class RegisStippleCapture : public RegisGraphicsCapture
{
protected:
    explicit RegisStippleCapture(Gwstype type = GWSTYPE_VT125) : RegisGraphicsCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Gint indices[]{1, 0, 1, 0, 1, 0, 1, 0};
        const Gptbundl tile{{8, 1}, indices};
        Gpoint reference{0.01f, 0};
        Gpoint size{0.08f, 0.08f};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 1, numOf(indices), &tile));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(GPATTERN));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(1));
    }

    Gpoint points[4]{{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}, {0.25f, 0.5f}};
};

class TestVt125Stipple : public RegisStippleCapture {};

TEST_F(TestVt125Stipple, loadsTheStippleWithTheRequestedHorizontalPhase)
{
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("L(A3\"GKSNum\")\"~\"55,55,55,55,55,55,55,55,00,00;"));
    EXPECT_NE(std::string::npos, bytes.find("V(W(R,S\"~\"[,428]))"));
}

TEST_F(TestVt125Stipple, preservesTheClippedSpanFallback)
{
    Glimit clip{0.3f, 0.7f, 0.3f, 0.7f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clip));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    EXPECT_EQ(std::string::npos, readOutput().bytes.find("L(A3"));
}

class RegisMacrographCapture : public RegisGraphicsCapture
{
protected:
    explicit RegisMacrographCapture(bool preserve = false) : RegisGraphicsCapture(GWSTYPE_VT125, preserve) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        ASSERT_EQ(GERROR_NONE, gcreateseg(21));
        ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
        ASSERT_EQ(GERROR_NONE, gcloseseg());
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Gpoint points[6]{{0.125f, 0.125f}, {0.25f, 0.5f}, {0.375f, 0.25f},
        {0.5f, 0.5f}, {0.625f, 0.25f}, {0.75f, 0.5f}};
};

class TestRegisMacrograph : public RegisMacrographCapture {};

TEST_F(TestRegisMacrograph, reusesGeometryOnRetainedReplay)
{
    const std::size_t first = readOutput().bytes.size();
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    const std::string definition = readOutput().bytes.substr(first);
    ASSERT_NE(std::string::npos, definition.find("@:ZV["));
    const std::size_t replay = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string bytes = readOutput().bytes.substr(replay);
    EXPECT_NE(std::string::npos, bytes.find("@Z"));
    EXPECT_EQ(std::string::npos, bytes.find("@:Z"));
}

class TestRegisPreservedMacrograph : public RegisMacrographCapture
{
public:
    TestRegisPreservedMacrograph() : RegisMacrographCapture(true) {}
};

TEST_F(TestRegisPreservedMacrograph, replaysWithoutBorrowingAnyMacrographSlot)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));
    ASSERT_EQ(GERROR_NONE, gredrawsegws(wsId));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("V["));
    EXPECT_EQ(std::string::npos, bytes.find('@'));
}

class RegisMacrographSink : public gks::TerminalByteSink
{
public:
    std::string bytes;
    bool failNext = false;

    gks::TerminalWriteResult writeSome(std::string_view command) override
    {
        if (failNext)
        {
            failNext = false;
            bytes.append(command.substr(0, 1));
            return {1, true};
        }
        bytes.append(command);
        return {command.size(), false};
    }
};

class TestRegisMacrographWire : public testing::Test
{
protected:
    void SetUp() override
    {
        std::unique_ptr<RegisMacrographSink> capture = std::make_unique<RegisMacrographSink>();
        sink = capture.get();
        workstation = gks::openVT125WithSink(std::move(capture));
        ASSERT_NE(nullptr, workstation);
    }

    void draw(const std::vector<Gpoint> &path)
    {
        const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
        workstation->polyline(path, transform, GLN_SOLID, 1, 1, nullptr);
    }

    RegisMacrographSink *sink = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestRegisMacrographWire, usesTheVectorAfterLosingTerminalState)
{
    const std::vector<Gpoint> path{{0.1f, 0.1f}, {0.2f, 0.5f}, {0.3f, 0.2f},
        {0.4f, 0.5f}, {0.5f, 0.2f}, {0.6f, 0.5f}};
    draw(path);
    ASSERT_TRUE(workstation->update());
    draw(path);
    ASSERT_TRUE(workstation->update());
    ASSERT_NE(std::string::npos, sink->bytes.find("@:Z"));
    sink->failNext = true;
    draw(path);
    ASSERT_FALSE(workstation->update());
    sink->bytes.clear();

    draw(path);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, sink->bytes.find("P[10,458]V["));
    EXPECT_EQ(std::string::npos, sink->bytes.find('@'));
}

TEST_F(TestRegisMacrographWire, keepsOversizedGeometryOutOfTheSlot)
{
    std::vector<Gpoint> path;
    for (Gint i = 0; i < 70; ++i)
    {
        path.push_back({i / 100.0f, (i % 2) ? 0.5f : 0.25f});
    }

    draw(path);
    ASSERT_TRUE(workstation->update());
    draw(path);
    ASSERT_TRUE(workstation->update());

    EXPECT_EQ(std::string::npos, sink->bytes.find('@'));
}

class TestVt24xStipple : public RegisStippleCapture, public testing::WithParamInterface<Gwstype>
{
protected:
    TestVt24xStipple() : RegisStippleCapture(GetParam()) {}
};

TEST_P(TestVt24xStipple, generatesAGlyphTileWithAVerticalReferenceLine)
{
    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("P[50,428]V(W(R,S\"~\"(X)[25]))[50,380]"));
}

TEST_P(TestVt24xStipple, usesTheSpanRendererForATaperedContour)
{
    points[2].x = 0.375f;

    ASSERT_EQ(GERROR_NONE, gfillarea(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_EQ(std::string::npos, bytes.find("S\"~\"(X)"));
    EXPECT_NE(std::string::npos, bytes.find("V["));
}

INSTANTIATE_TEST_SUITE_P(Regis, TestVt24xStipple, testing::Values(GWSTYPE_VT240, GWSTYPE_VT241));

class RegisSixelCapture : public RegisGraphicsCapture
{
protected:
    explicit RegisSixelCapture(Gwstype type) : RegisGraphicsCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Glimit viewport{0, 128, 0, 128};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void draw()
    {
        ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Grect rectangle{{0.125f, 0.5f}, {0.21875f, 0.46875f}};
    Gidim dimensions{3, 2};
    Gint colors[6]{1, 2, 3, 0, 2, 1};
};

class TestVt330Sixel : public RegisSixelCapture
{
protected:
    TestVt330Sixel() : RegisSixelCapture(GWSTYPE_VT330) {}
};

TEST_F(TestVt330Sixel, transfersFourLevelsWithTransparentSquarePixels)
{
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(draw());

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_EQ(0u, bytes.find("\x1b[?80h\x1bP7;1q\"1;1"));
    EXPECT_NE(std::string::npos, bytes.find("#0!16?!4W"));
    EXPECT_NE(std::string::npos, bytes.find("#3!24?!4E"));
}

TEST_F(TestVt330Sixel, keepsTheAsymmetricPixelIndices)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    const Gpoint point{25.0f / 128, 63.0f / 128};
    Gint actual{};

    const Gint status = ginqpixel(wsId, &point, &actual);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(3, actual);
}

TEST_F(TestVt330Sixel, restoresOrdinaryReGISOnTheDrawingPage)
{
    ASSERT_NO_FATAL_FAILURE(draw());
    const std::size_t before = readOutput().bytes.size();
    Gpoint points[]{{0.25f, 0.25f}, {0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(numOf(points), points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("\x1b\\\x1bP1pP(P0)W(R)\x1b\\"));
    EXPECT_NE(std::string::npos, bytes.find("P[32,447]V[64,415]", before));
}

class TestVt340Sixel : public RegisSixelCapture
{
protected:
    TestVt340Sixel() : RegisSixelCapture(GWSTYPE_VT340) {}
};

TEST_F(TestVt340Sixel, usesTheExistingHighPaletteIndices)
{
    colors[1] = 13;
    colors[2] = 15;
    Glimit clipping{0.15625f, 0.25f, 0.4375f, 0.5625f};
    ASSERT_EQ(GERROR_NONE, gsetwindow(1, &clipping));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clipping));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    Gcobundl pink{1, 0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 13, &pink));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(draw());

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("#13!20?!4E"));
    EXPECT_NE(std::string::npos, bytes.find("#15!24?!4E"));
    EXPECT_EQ(std::string::npos, bytes.find("#13;"));
    EXPECT_EQ(std::string::npos, bytes.find("S(M"));
}

TEST_F(TestVt340Sixel, leavesAnEarlierPixelOutsideTheArrayIntact)
{
    Grect first{{0.75f, 0.75f}, {0.8125f, 0.6875f}};
    Gidim oneCell{1, 1};
    Gint firstColor = 11;
    ASSERT_EQ(GERROR_NONE, gcellarray(&first, &oneCell, &firstColor));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    const Gpoint point{0.765625f, 0.71875f};
    Gint actual{};

    ASSERT_NO_FATAL_FAILURE(draw());
    const Gint status = ginqpixel(wsId, &point, &actual);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(firstColor, actual);
}

class RegisLargeTextCapture : public RegisGraphicsCapture
{
protected:
    explicit RegisLargeTextCapture(Gwstype type) : RegisGraphicsCapture(type) {}

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(RegisGraphicsCapture::SetUp());
        Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
        ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.3f));
    }

    void label(const char *value)
    {
        ASSERT_EQ(GERROR_NONE, gtext(&anchor, value));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }

    Gpoint anchor{0.25f, 0.25f};
};

class TestVt330LargeText : public RegisLargeTextCapture
{
protected:
    TestVt330LargeText() : RegisLargeTextCapture(GWSTYPE_VT330) {}
};

TEST_F(TestVt330LargeText, usesFullHeightCellsAndExplicitSpacing)
{
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.1f));

    ASSERT_NO_FATAL_FAILURE(label("AB"));

    EXPECT_NE(std::string::npos, readOutput().bytes.find(
        "T(S[18,30],U[16,30],D0,I0)[21,]\"AB\""));
}

TEST_F(TestVt330LargeText, reportsNativeVerticalAdvance)
{
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.85f, extent.concat.y);
}

TEST_F(TestVt330LargeText, loadsTheNumericGlyphAtTheSelectedCellSize)
{
    Gtxfp font{10, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));

    ASSERT_NO_FATAL_FAILURE(label("2"));

    const std::string bytes = readOutput().bytes;
    EXPECT_NE(std::string::npos, bytes.find("L(A3\"GKSNum\")\"2\""));
    EXPECT_NE(std::string::npos, bytes.find("T(S2,D0,I0)\"2\""));
}

class TestVt340LargeText : public RegisLargeTextCapture
{
protected:
    TestVt340LargeText() : RegisLargeTextCapture(GWSTYPE_VT340) {}
};

TEST_F(TestVt340LargeText, selectsTheExistingPaletteSlotForLargeText)
{
    Gcobundl color{0.5f, 0.25f, 1.0f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 13, &color));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsettextcolorind(13));
    const std::size_t before = readOutput().bytes.size();

    ASSERT_NO_FATAL_FAILURE(label("AB"));

    const std::string bytes = readOutput().bytes.substr(before);
    EXPECT_NE(std::string::npos, bytes.find("W(I13)"));
    EXPECT_NE(std::string::npos, bytes.find("T(S2,D0,I0)\"AB\""));
    EXPECT_EQ(std::string::npos, bytes.find("S(M"));
}

TEST_F(TestVt340LargeText, reportsTheAdvanceOfTheSelectedCellSize)
{
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "AB", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_FLOAT_EQ(0.61f, extent.concat.x);
}

TEST_F(TestVt340LargeText, retainsStrokesWhenTheLabelOverlapsTheClipBoundary)
{
    anchor.x = 0.75f;

    ASSERT_NO_FATAL_FAILURE(label("AB"));

    const std::string bytes = readOutput().bytes;
    EXPECT_EQ(std::string::npos, bytes.find("T(S2,D0,I0)"));
    EXPECT_NE(std::string::npos, bytes.find("V["));
}
}
