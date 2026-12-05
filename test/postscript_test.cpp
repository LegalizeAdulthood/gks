#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/postscript.h>

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
using postscript_test::OutputState;
using postscript_test::ScriptedOutput;

class TestPostScript : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_POSTSCRIPT));
        opened = true;
    }

    void openWithOutput(OutputState &state)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openPostScriptOutput(std::make_unique<ScriptedOutput>(state));
        });
        const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_POSTSCRIPT);
        gks::setWorkstationFactoryForTest({});
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    Gint closeExpectingError()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint status = gclosews(wsId);
        opened = false;
        return status;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void drawLine()
    {
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void drawArea(Gflinter interior)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(interior));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(4, points));
    }

    static std::size_t count(std::string_view document, std::string_view command)
    {
        std::size_t occurrences = 0;
        for (std::size_t index = document.find(command); index != std::string_view::npos;
            index = document.find(command, index + command.size()))
        {
            ++occurrences;
        }
        return occurrences;
    }

    void close()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        opened = false;
    }

    std::string capture() const
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    void TearDown() override
    {
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 42;
    const std::string path = std::string("gks-postscript-")
        + testing::UnitTest::GetInstance()->current_test_info()->name() + ".ps";
    bool opened = false;
    bool active = false;
    OutputState outputState;
};

TEST_F(TestPostScript, replaysTheCapSelectedWhenTheLineWasSubmitted)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineCap(wsId, GFILE_CAP_ROUND));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineCap(wsId, GFILE_CAP_SQUARE));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_EQ(1, count(capture(), "1 setlinecap\n"));
    EXPECT_EQ(0, count(capture(), "2 setlinecap\n"));
}

TEST_F(TestPostScript, retainsTheMiterSettingsOfAnAlreadySubmittedPath)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineJoin(wsId, GFILE_JOIN_MITER));
    ASSERT_EQ(GERROR_NONE, postscript_test::setMiterLimit(wsId, 3));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.5f}, {0.25f, 0.75f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(3, points));
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineJoin(wsId, GFILE_JOIN_BEVEL));
    ASSERT_EQ(GERROR_NONE, postscript_test::setMiterLimit(wsId, 2));
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_EQ(1, count(capture(), "0 setlinejoin\n3 setmiterlimit\n"));
}

TEST_F(TestPostScript, rejectsAMiterLimitBelowOne)
{
    ASSERT_NO_FATAL_FAILURE(open());

    const Gint status = postscript_test::setMiterLimit(wsId, 0.5f);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestPostScript, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_POSTSCRIPT, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestPostScript, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_POSTSCRIPT, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestPostScript, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(GWSTYPE_POSTSCRIPT, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestPostScript, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestPostScript, rejectsAnUnopenableFile)
{
    const std::string connection = path + "/missing.ps";

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_POSTSCRIPT);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
TEST_F(TestPostScript, framesAnEmptyDocument)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string document = capture();
    EXPECT_EQ(0, document.find("%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n"
        "%%BoundingBox: (atend)\n%%EndComments\n%%BeginProlog\n"));
    EXPECT_NE(std::string::npos, document.find("%%EndProlog\n%%Trailer\n"
        "%%BoundingBox: 0 0 0 0\n%%Pages: 0\n%%EOF\n"));
}

TEST_F(TestPostScript, startsPagesOnlyForVisibleDrawing)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    const std::string document = capture();
    EXPECT_EQ(2, count(document, "showpage\n"));
    EXPECT_NE(std::string::npos, document.find("%%Page: 1 1\n"));
    EXPECT_NE(std::string::npos, document.find("%%Page: 2 2\n"));
    EXPECT_NE(std::string::npos, document.find("\n%%Pages: 2\n%%EOF\n"));
    EXPECT_EQ(count(document, "gsave\n"), count(document, "grestore\n"));
}
TEST_F(TestPostScript, reportsTheDefaultDrawableArea)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_POSTSCRIPT, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.2667f, size.device.y);
}

TEST_F(TestPostScript, writesTheRequestedMediaSize)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {400.5f, 600}));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("<< /PageSize [400.5 600] >> setpagedevice\n"));
}

TEST_F(TestPostScript, mapsTheDefaultViewportIntoTheNewDrawableArea)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {400.5f, 600}));
    Gwsti transform{};

    const Gint status = ginqwstran(wsId, &transform);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(364.5f, transform.current.v.xmax);
    EXPECT_EQ(564.0f, transform.current.v.ymax);
}

TEST_F(TestPostScript, rejectsMediaThatLeavesNoDrawableWidth)
{
    ASSERT_NO_FATAL_FAILURE(open());

    const Gint status = postscript_test::setPageSize(wsId, {36, 600});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestPostScript, rejectsChangingTheMediaAfterDrawing)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());

    const Gint status = postscript_test::setPageSize(wsId, {400, 600});

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
}

TEST_F(TestPostScript, setsLandscapeThroughThePageOrientationEscape)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setOrientation(wsId, GPAGE_LANDSCAPE));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("<< /PageSize [792 612] >> setpagedevice\n"));
}

TEST_F(TestPostScript, translatesThePictureToTheRequestedPlacement)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPlacement(wsId, {32, 48, 150, 130}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("32 48 translate\n"));
}

TEST_F(TestPostScript, usesThePlacedDrawableAreaWhenReplaying)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPlacement(wsId, {32, 48, 150, 128}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASTI, GSUPPRESSED));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    Glimit viewport{0, 64, 0, 64};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("0 0 64 64 rectclip\n"));
}

TEST_F(TestPostScript, paintsTheFullMediaWithTheRealizedBackground)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setBackground(wsId, GPAGE_BACKGROUND_FULL));
    Gcobundl color{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &color));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos,
        capture().find("0.25 0.5 0.75 setrgbcolor\n-18 -18 612 792 rectfill\n"));
}

TEST_F(TestPostScript, setsTheLandscapePageSize)
{
    ASSERT_NO_FATAL_FAILURE(open("landscape:"));
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("<< /PageSize [792 612] >> setpagedevice\n"));
}

TEST_F(TestPostScript, mapsWindowCornersThroughTheViewport)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    Glimit viewport{20, 120, 30, 130};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("20 30 moveto\n120 130 lineto\n"));
}

TEST_F(TestPostScript, translatesToTheDrawableOrigin)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("18 18 translate\n"));
}
TEST_F(TestPostScript, reusesAnUnchangedClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_EQ(1, count(capture(), " rectclip\n"));
}

TEST_F(TestPostScript, restoresTheWindowClipWhenClippingIsDisabled)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit viewport{0, 100, 0, 100};
    Glimit clip{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &clip));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    const std::string document = capture();
    EXPECT_NE(std::string::npos, document.find("25 25 50 50 rectclip\n"));
    EXPECT_NE(std::string::npos, document.find("grestore\ngsave\n0 0 100 100 rectclip\n"));
}
TEST_F(TestPostScript, emitsChangedRepresentationsForTheSameIndex)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    Gcobundl blue{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    const std::string document = capture();
    EXPECT_EQ(1, count(document, "1 0 0 setrgbcolor\n"));
    EXPECT_EQ(1, count(document, "0 0 1 setrgbcolor\n"));
}

TEST_F(TestPostScript, realizesGrayscaleColors)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(0.3f, realized.red);
    EXPECT_FLOAT_EQ(realized.red, realized.green);
    EXPECT_FLOAT_EQ(realized.green, realized.blue);
}

TEST_F(TestPostScript, paintsTheNonwhitePageBackground)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl background{0.5f, 0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &background));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("0.5 0.5 0.5 setrgbcolor\n0 0 576 756 rectfill\n"));
}
TEST_F(TestPostScript, usesWidthScaledNativeDashes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("[16 10] 0 setdash\n"));
}

TEST_F(TestPostScript, keepsTheActiveLineAttributesAcrossPaths)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_EQ(1, count(capture(), " setlinewidth\n"));
}

TEST_F(TestPostScript, returnsToASolidStroke)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("[] 0 setdash\n"));
}
TEST_F(TestPostScript, drawsACircleUsingTheNativeMarkerProcedure)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    close();

    EXPECT_NE(std::string::npos, capture().find(" gksCircle\ngrestore\n"));
}

TEST_F(TestPostScript, rotatesTheMarkerWithItsSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    const Gfloat rotation[2][3]{{0, 1, 1}, {-1, 0, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, rotation));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    close();

    const std::string document = capture();
    EXPECT_NE(std::string::npos, document.find("90 rotate\n")) << document;
}
TEST_F(TestPostScript, escapesNativeTextStrings)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    Gpoint position{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "(\\)\240"));
    close();

    EXPECT_NE(std::string::npos, capture().find("(\\(\\\\\\)\\240) show\n"));
}

TEST_F(TestPostScript, reportsTheNativeCourierAdvance)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    Gpoint position{0.25f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &position, "AB", &extent));

    EXPECT_NEAR(0.25f + 0.1f * 1.2f / 0.562f, extent.concat.x, 1e-6f);
}

TEST_F(TestPostScript, usesStrokesForVerticalText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gpoint position{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "AB"));
    close();

    EXPECT_GT(count(capture(), "stroke\n"), 0);
}
TEST_F(TestPostScript, fillsASolidNativePathUsingTheEvenOddRule)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawArea(GSOLID));
    close();

    EXPECT_NE(std::string::npos, capture().find("closepath\neofill\n"));
}

TEST_F(TestPostScript, outlinesAHollowNativePath)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawArea(GHOLLOW));
    close();

    EXPECT_NE(std::string::npos, capture().find("closepath\nstroke\n"));
}
TEST_F(TestPostScript, anchorsTheNativePatternAtTheGksReference)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit viewport{0, 100, 0, 100};
    Gpoint size{0.25f, 0.125f};
    Gpoint reference{0.125f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&size));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));
    Gint colors[]{2, 4};
    Gptbundl representation{{2, 1}, colors};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &representation));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));

    ASSERT_NO_FATAL_FAILURE(drawArea(GPATTERN));
    close();

    EXPECT_NE(std::string::npos,
        capture().find(">> [25 0 0 12.5 12.5 25] makepattern\n/Pattern setcolorspace setpattern\n"));
}

TEST_F(TestPostScript, usesSharedHatchSpans)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-1));

    ASSERT_NO_FATAL_FAILURE(drawArea(GHATCH));
    close();

    EXPECT_GT(count(capture(), "stroke\n"), 0);
}
TEST_F(TestPostScript, writesCellRowsInTheOriginalGridOrder)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Grect rectangle{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dimensions{3, 2};
    Gint cells[]{2, 3, 4, 0, 1, 7};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cells));
    close();

    EXPECT_NE(std::string::npos, capture().find("J3Ug\\3\"uu)#D%CK&.e~>\n"));
}

TEST_F(TestPostScript, skipsRowPaddingWhenWritingImages)
{
    std::unique_ptr<gks::Workstation> backend = gks::openPostScript(path.c_str());
    ASSERT_TRUE(backend);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray array{{{0, 1}, {1, 0}}, {2, 2}, 3, {2, 4, 7, 3, 1, 7}, std::nullopt};

    backend->cellArray(array, transform);
    ASSERT_TRUE(backend->close());

    EXPECT_NE(std::string::npos, capture().find("J3Ug\\0E_^d\"Fu\"~>\n"));
}

TEST_F(TestPostScript, preservesTheDirectedCellRectangle)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    Grect rectangle{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim dimensions{2, 1};
    Gint cells[]{2, 4};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cells));
    close();

    EXPECT_NE(std::string::npos, capture().find("75 25 translate\n-50 50 scale\n"));
}
TEST_F(TestPostScript, closesEachCompressedImageBeforeTheNextPath)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Grect rectangle{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dimensions{1, 1};
    Gint cell[]{2};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cell));
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, cell));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    const std::string document = capture();
    EXPECT_EQ(2, count(document, "~>\ngrestore\n"));
    EXPECT_LT(document.rfind("~>\ngrestore\n"), document.find("stroke\n", document.rfind("~>")));
}
TEST_F(TestPostScript, doesNotCommitTheOldPageWhenRegenerating)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_EQ(1, count(capture(), "showpage\n"));
}

TEST_F(TestPostScript, preservesCommittedPagesAcrossRepeatedUpdates)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(drawLine());

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    close();

    EXPECT_EQ(2, count(capture(), "\nstroke\n"));
}
TEST_F(TestPostScript, refusesToReplayAfterAPartialPageWrite)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput(outputState));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(drawLine());
    outputState.remaining = 24;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));
    const std::string partial = outputState.bytes;
    outputState.remaining = 65536;

    const Gint result = gclearws(wsId, GCONDITIONALLY);
    const Gint closing = closeExpectingError();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closing);
    EXPECT_EQ(partial, outputState.bytes);
}

TEST_F(TestPostScript, reportsAnOutputFlushFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput(outputState));
    outputState.failFlush = true;

    const Gint result = gupdatews(wsId, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);

    closeExpectingError();
}

TEST_F(TestPostScript, reportsAnOutputCloseFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput(outputState));
    outputState.failClose = true;

    const Gint closing = closeExpectingError();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closing);
    EXPECT_TRUE(outputState.closed);
}
TEST_F(TestPostScript, roundsPaintedPageBoundsOutward)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit viewport{0, 100, 0, 100};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    ASSERT_NO_FATAL_FAILURE(drawLine());
    close();

    EXPECT_NE(std::string::npos, capture().find("%%PageBoundingBox: 42 42 94 94\n"));
}

TEST_F(TestPostScript, clipsTheDocumentBoundsToTheActiveViewport)
{
    ASSERT_NO_FATAL_FAILURE(open("landscape:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit deviceViewport{0, 100, 0, 100};
    Glimit normalizationViewport{0.375f, 0.625f, 0.375f, 0.625f};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &deviceViewport));
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &normalizationViewport));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    Gpoint vertices[]{{-10, -10}, {10, 10}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, vertices));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 55 55 81 81\n"));
}
} // namespace
