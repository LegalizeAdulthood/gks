#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/svg.h>

#ifdef GKS_HAVE_SVG_PNG
#include <png.h>
#endif

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <locale>
#include <string>
#include <string_view>

namespace
{
class TestSvg : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_SVG);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void openWithOutput(gks::FileFrameFactory nextFrame = {})
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openSvgOutput(std::make_unique<postscript_test::ScriptedOutput>(outputState),
                std::move(nextFrame));
        });
        const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_SVG);
        gks::setWorkstationFactoryForTest({});
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void line(Gpoint first, Gpoint last)
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void selectTestPattern()
    {
        Gint indices[]{2, 4};
        Gptbundl pattern{{2, 1}, indices};
        ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &pattern));
        ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
        Gpoint basis{0.25f, 0.125f};
        Gpoint origin{0.125f, 0.25f};
        ASSERT_EQ(GERROR_NONE, gsetpatsize(&basis));
        ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));
    }

    void fill(Gflinter interior)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(interior));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.5f},
            {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(5, points));
    }

    void useCourier()
    {
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    }

    void viewport(Glimit bounds)
    {
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &bounds));
    }

    std::string successor() const
    {
        return path.substr(0, path.size() - 4) + "-2.svg";
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    Gint closeResult()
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

    void close()
    {
        ASSERT_EQ(GERROR_NONE, closeResult());
    }

    static std::string capture(const std::string &name)
    {
        std::ifstream file(name, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    std::string capture() const
    {
        return capture(path);
    }

    static std::size_t count(std::string_view file, std::string_view token)
    {
        std::size_t total = 0;
        for (std::size_t at = file.find(token); at != std::string_view::npos;
            at = file.find(token, at + token.size()))
        {
            ++total;
        }
        return total;
    }

    void TearDown() override
    {
        if (opened)
        {
            close();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        std::filesystem::remove(successor(), error);
        TestGKSOpen::TearDown();
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        for (char &byte : name)
        {
            if (byte == '/')
            {
                byte = '-';
            }
        }
        return "gks-svg-" + name + ".svg";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
    postscript_test::OutputState outputState;
    unsigned successorAttempts = 0;
};

TEST_F(TestSvg, registersAsVectorOutput)
{
    Gwsclass result{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_SVG, &result));

    EXPECT_EQ(GVECTOR, result);
}

TEST_F(TestSvg, registersAsOutputOnly)
{
    Gwscat result{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_SVG, &result));

    EXPECT_EQ(GOUTPUT, result);
}

TEST_F(TestSvg, rejectsInputDeviceInquiries)
{
    Gnumdev devices{};

    const Gint result = ginqnumavailinput(GWSTYPE_SVG, &devices);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestSvg, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(TestSvg, rejectsAnUnopenableFile)
{
    const std::string invalid = path + "/unavailable.svg";

    const Gint result = gopenws(wsId, invalid.c_str(), GWSTYPE_SVG);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
TEST_F(TestSvg, writesANamespacedUtf8Document)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"500\" height=\"500\""
        " viewBox=\"0 0 500 500\">\n</svg>\n", capture());
}
TEST_F(TestSvg, commitsNonemptyFramesInOrder)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.5f, 0.25f}, {0.75f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("M125 "));
    EXPECT_NE(std::string::npos, capture(successor()).find("M250 "));
}

TEST_F(TestSvg, doesNotConsumeANameOnAnEmptyClear)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("<path "));
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestSvg, doesNotWriteABlankSuccessorOnClose)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.5f, 0.5f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    close();

    EXPECT_FALSE(std::filesystem::exists(successor()));
}
TEST_F(TestSvg, reportsTheLogicalCanvas)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_SVG, &size));

    EXPECT_EQ(GDC_OTHER, size.units);
    EXPECT_EQ(501, size.raster.x);
    EXPECT_EQ(501, size.raster.y);
}

TEST_F(TestSvg, mapsFractionalCoordinatesInTheSelectedViewport)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_NO_FATAL_FAILURE(viewport({10.25f, 110.25f, 20.5f, 120.5f}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("d=\"M10.25 479.5 L110.25 379.5\""));
}

class CommaDecimal : public std::numpunct<char>
{
    char do_decimal_point() const override { return ','; }
};

TEST_F(TestSvg, writesDecimalPointsUnderACommaLocale)
{
    const std::locale original = std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    open();
    std::locale::global(original);
    ASSERT_TRUE(opened);
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0.25f, 100.25f, 0, 100}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("M25.25 "));
}
TEST_F(TestSvg, reusesAClipAfterDrawingUnderADifferentClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Glimit bounded{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &bounded));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));

    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_NONE, gsetclip(GCLIP));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_EQ(2, count(file, "<clipPath "));
    EXPECT_EQ(2, count(file, "url(#clip1)"));
}

TEST_F(TestSvg, leavesTheFrameEmptyForAHiddenStroke)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.5f, 2}, {2, 0.5f}));
    close();

    EXPECT_EQ(std::string::npos, capture().find("<path"));
}
TEST_F(TestSvg, changesThePaintForAnExistingIndex)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("stroke=\"#ff0000\""));
    EXPECT_NE(std::string::npos, file.find("stroke=\"#0000ff\""));
}

TEST_F(TestSvg, reportsRealizedGrayscale)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    Gcobundl color{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &color));

    EXPECT_FLOAT_EQ(0.3f, color.red);
    EXPECT_FLOAT_EQ(color.red, color.green);
    EXPECT_FLOAT_EQ(color.red, color.blue);
}

TEST_F(TestSvg, placesColorZeroUnderTheDrawing)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl blue{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &blue));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    const std::size_t background = file.find("width=\"500\" height=\"500\" fill=\"#1c1c1c\"");
    ASSERT_NE(std::string::npos, background);
    EXPECT_LT(background, file.find("<path"));
}
TEST_F(TestSvg, emitsWidthScaledNativeDashes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("stroke-width=\"2\""));
    EXPECT_NE(std::string::npos, file.find("stroke-dasharray=\"16 10\""));
}

TEST_F(TestSvg, reusesTheLineStyleForSuccessivePaths)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_EQ(2, count(file, "<path "));
    EXPECT_EQ(1, count(file, "stroke-width="));
}

TEST_F(TestSvg, returnsToASolidLine)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_EQ(1, count(file, "stroke-dasharray="));
    EXPECT_NE(std::string::npos, file.find("</g>\n<g fill=\"none\""));
}
TEST_F(TestSvg, rendersCircleMarkersAsSvgCircles)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint point[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, point));
    close();

    EXPECT_NE(std::string::npos, capture().find("<circle cx=\"50\" cy=\"450\" r="));
}

TEST_F(TestSvg, rotatesCrossMarkersWithTheSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    const Gfloat rotation[2][3]{{0, 1, 1}, {-1, 0, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, rotation));
    Gpoint point[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, point));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    close();

    EXPECT_NE(std::string::npos, capture().find("translate(50 450) rotate(-90)"));
}

TEST_F(TestSvg, keepsMarkerPaintOutsideTheLineStyle)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_NO_FATAL_FAILURE(line({0.2f, 0.2f}, {0.8f, 0.2f}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    ASSERT_EQ(GERROR_NONE, gsetmarkercolorind(2));
    Gpoint point[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, point));
    ASSERT_NO_FATAL_FAILURE(line({0.2f, 0.8f}, {0.8f, 0.8f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("</g>\n<circle cx=\"250\" cy=\"250\" r=\"0.5\" fill=\"#ff0000\""));
    EXPECT_EQ(2, count(file, "stroke-dasharray="));
}
TEST_F(TestSvg, writesNativeTextWithAnAffineTransform)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "A  B"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("<text xml:space=\"preserve\" transform=\"matrix("));
    EXPECT_NE(std::string::npos, file.find(" 125 250)\""));
    EXPECT_NE(std::string::npos, file.find(">A  B</text>"));
}

TEST_F(TestSvg, reportsNativeCourierAdvance)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &point, "AB", &extent));

    EXPECT_NEAR(0.25f + 0.1f * 1.2f / 0.562f, extent.concat.x, 1e-6f);
}

TEST_F(TestSvg, keepsInkOverhangingTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{1.002f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "_"));
    close();

    EXPECT_NE(std::string::npos, capture().find(">_</text>"));
}
TEST_F(TestSvg, encodesLatin1AndEscapesXmlText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.1f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "caf\351<&>\"'"));
    close();

    EXPECT_NE(std::string::npos, capture().find("caf\xc3\xa9&lt;&amp;&gt;&quot;&apos;</text>"));
}

TEST_F(TestSvg, usesStrokePathsForUnsupportedNativeText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gpoint point{0.25f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "X"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("<path "));
    EXPECT_EQ(std::string::npos, file.find("<text "));
}

TEST_F(TestSvg, keepsControlBytesOutOfXml)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "A\001B"));
    close();

    const std::string file = capture();
    EXPECT_EQ(std::string::npos, file.find('\001'));
    EXPECT_NE(std::string::npos, file.find("<path "));
}
TEST_F(TestSvg, fillsTheConcavePolygonWithTheEvenOddRule)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));

    ASSERT_NO_FATAL_FAILURE(fill(GSOLID));
    close();

    EXPECT_NE(std::string::npos, capture().find("fill-rule=\"evenodd\" fill=\"#ff0000\""));
}

TEST_F(TestSvg, outlinesHollowContoursWithTheirOwnPaint)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(4));

    ASSERT_NO_FATAL_FAILURE(fill(GHOLLOW));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find(" Z\" fill=\"none\" stroke=\"#0000ff\""));
    EXPECT_EQ(2, count(file, "stroke-dasharray="));
}
TEST_F(TestSvg, reusesAnUnchangedSvgPattern)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_EQ(1, count(file, "<pattern "));
    EXPECT_EQ(2, count(file, "url(#pattern1)"));
}

TEST_F(TestSvg, positionsTheTileWithTheGksReferenceAndBasis)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("matrix(25 0 0 -12.5 12.5 475)"));
}

TEST_F(TestSvg, reflectsThePatternBasisWithItsSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    const Gfloat reflection[2][3]{{-1, 0, 1}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(1, reflection));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    close();

    EXPECT_NE(std::string::npos, capture().find("matrix(-25 0 0 -12.5 87.5 475)"));
}

TEST_F(TestSvg, makesANewTileWhenItsPaletteChanges)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    Gcobundl green{0, 1, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &green));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("url(#pattern2)"));
    EXPECT_NE(std::string::npos, file.find("fill=\"#00ff00\""));
}

TEST_F(TestSvg, rendersHatchesAsClippedGksStrokes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-6));

    ASSERT_NO_FATAL_FAILURE(fill(GHATCH));
    close();

    const std::string file = capture();
    EXPECT_GT(count(file, "<path "), 1);
    EXPECT_NE(std::string::npos, file.find("clip-path=\"url(#clip1)\""));
}
TEST_F(TestSvg, combinesAdjacentCellsOfTheSameColor)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{4, 2};
    Gint colors[]{2, 2, 4, 4, 3, 3, 3, 3};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find(
        "<rect x=\"25\" y=\"425\" width=\"25\" height=\"25\" fill=\"#ff0000\""));
    EXPECT_EQ(1, count(file, "fill=\"#ff0000\""));
    EXPECT_NE(std::string::npos, file.find(
        "<rect x=\"25\" y=\"450\" width=\"50\" height=\"25\" fill=\"#00ff00\""));
}

struct SvgAxes
{
    const char *name;
    Grect corners;
    const char *firstCell;
};

void PrintTo(const SvgAxes &axes, std::ostream *output)
{
    *output << axes.name << " (" << axes.firstCell << ')';
}

class TestSvgAxes : public TestSvg, public testing::WithParamInterface<SvgAxes> {};

TEST_P(TestSvgAxes, placesTheFirstCellUsingBothDirectedAxes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners = GetParam().corners;
    Gidim size{2, 2};
    Gint colors[]{2, 3, 4, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    EXPECT_NE(std::string::npos, capture().find(std::string(GetParam().firstCell)
        + " width=\"25\" height=\"25\" fill=\"#ff0000\""));
}

INSTANTIATE_TEST_SUITE_P(DirectedCells, TestSvgAxes, testing::Values(
    SvgAxes{"Forward", {{0.25f, 0.75f}, {0.75f, 0.25f}}, "x=\"25\" y=\"425\""},
    SvgAxes{"ReflectedX", {{0.75f, 0.75f}, {0.25f, 0.25f}}, "x=\"50\" y=\"425\""},
    SvgAxes{"ReflectedY", {{0.25f, 0.25f}, {0.75f, 0.75f}}, "x=\"25\" y=\"450\""},
    SvgAxes{"ReflectedBoth", {{0.75f, 0.25f}, {0.25f, 0.75f}}, "x=\"50\" y=\"450\""}),
    [](const testing::TestParamInfo<SvgAxes> &info) { return info.param.name; });

TEST_F(TestSvg, clipsTheDrawingWithoutResamplingTheCells)
{
    std::unique_ptr<gks::Workstation> svg = gks::openSvg(path.c_str());
    ASSERT_TRUE(svg);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray cells{{{0.25f, 0.75f}, {0.75f, 0.25f}}, {2, 1}, 2,
        {2, 4}, Glimit{0.375f, 0.625f, 0.25f, 0.75f}};

    svg->cellArray(cells, transform);
    ASSERT_TRUE(svg->close());

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("<rect x=\"37.5\" y=\"425\" width=\"25\" height=\"50\"/>"));
    EXPECT_NE(std::string::npos, file.find(
        "<rect x=\"25\" y=\"425\" width=\"25\" height=\"50\" fill=\"#ff0000\""));
}

TEST_F(TestSvg, skipsPaddedCellsInGrayscale)
{
    const std::string connection = "gray:" + path;
    std::unique_ptr<gks::Workstation> svg = gks::openSvg(connection.c_str());
    ASSERT_TRUE(svg);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray cells{{{0, 1}, {1, 0}}, {2, 2}, 3, {2, 4, 7, 3, 1, 7}, std::nullopt};

    svg->cellArray(cells, transform);
    ASSERT_TRUE(svg->close());

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("fill=\"#4d4d4d\""));
    EXPECT_NE(std::string::npos, file.find("fill=\"#969696\""));
    EXPECT_EQ(std::string::npos, file.find("fill=\"#e3e3e3\""));
}
TEST(TestSvgPng, reportsEncoderAvailability)
{
    const bool available = gks::svgSupportsPng();

#ifdef GKS_HAVE_SVG_PNG
    EXPECT_TRUE(available);
#else
    EXPECT_FALSE(available);
#endif
}

std::optional<std::string> failedPng([[maybe_unused]] Guint width, [[maybe_unused]] Guint height,
    [[maybe_unused]] bool grayscale, [[maybe_unused]] std::string_view samples)
{
    return std::nullopt;
}

TEST_F(TestSvg, drawsColorRunsWhenTheEncoderFails)
{
    std::unique_ptr<gks::Workstation> svg = gks::openSvgOutput(gks::openBinaryFile(path), {}, false, &failedPng);
    ASSERT_TRUE(svg);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray cells{{{0, 1}, {1, 0}}, {2, 1}, 2, {2, 4}, std::nullopt};

    svg->cellArray(cells, transform);
    ASSERT_TRUE(svg->close());

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("fill=\"#ff0000\""));
    EXPECT_EQ(std::string::npos, file.find("<image "));
}

#ifdef GKS_HAVE_SVG_PNG
TEST(TestSvgPng, preservesSamplesAndGridSizeInTheEncodedPng)
{
    const std::string samples("\377\0\0\0\0\377", 6);

    const std::optional<std::string> encoded = gks::encodeSvgPng(2, 1, false, samples);

    ASSERT_TRUE(encoded);
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    ASSERT_TRUE(png_image_begin_read_from_memory(&image, encoded->data(), encoded->size()));
    image.format = PNG_FORMAT_RGB;
    std::string actual(PNG_IMAGE_SIZE(image), '\0');
    const bool decoded = png_image_finish_read(&image, nullptr, actual.data(), 0, nullptr) != 0;
    EXPECT_EQ(2u, image.width);
    EXPECT_EQ(1u, image.height);
    png_image_free(&image);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(samples, actual);
}

TEST_F(TestSvg, embedsPngWithTheDirectedPlacement)
{
    ASSERT_NO_FATAL_FAILURE(open("png:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim size{2, 2};
    Gint colors[]{2, 3, 4, 1};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("transform=\"matrix(-25 0 0 -25 75 475)\""));
    EXPECT_NE(std::string::npos, file.find("href=\"data:image/png;base64,iVBORw0KGgo"));
}
#else
TEST_F(TestSvg, reportsAnUnavailablePngProfile)
{
    const std::string connection = "png:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_SVG);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
#endif
TEST_F(TestSvg, dropsResourcesForAnInvisibleSegmentOnUpdate)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(std::string::npos, capture().find("<pattern "));
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestSvg, keepsCommittedFramesStableWhenReplayingColors)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    const std::string committed = capture();
    ASSERT_NE(std::string::npos, committed.find("stroke=\"#ff0000\""));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    close();

    EXPECT_EQ(committed, capture());
    EXPECT_NE(std::string::npos, capture(successor()).find("stroke=\"#0000ff\""));
}

TEST_F(TestSvg, writesOnePatternForRepeatedRetainedUpdates)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectTestPattern());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_EQ(GERROR_NONE, gcloseseg());

    for (Gfloat priority : {0.25f, 0.75f})
    {
        ASSERT_EQ(GERROR_NONE, gsetsegpri(1, priority));
        ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    }
    close();

    const std::string file = capture();
    EXPECT_EQ(1, count(file, "<pattern "));
    EXPECT_EQ(1, count(file, "url(#pattern1)"));
}
TEST_F(TestSvg, reportsAnUpdateFlushFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failFlush = true;

    const Gint status = gupdatews(wsId, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());
}

TEST_F(TestSvg, latchesAPartialFrameWrite)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    outputState.remaining = 35;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));
    const std::string partial = outputState.bytes;
    outputState.remaining = 10000;

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ(partial, outputState.bytes);
    EXPECT_TRUE(outputState.closed);
}

TEST_F(TestSvg, reportsFinalizationCloseFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failClose = true;

    const Gint status = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
}

TEST_F(TestSvg, preservesAnExistingSuccessor)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    {
        std::ofstream existing(successor(), std::ios::binary);
        ASSERT_TRUE(existing << "prior document");
    }

    const Gint status = gclearws(wsId, GCONDITIONALLY);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ("prior document", capture(successor()));

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());
}

TEST_F(TestSvg, attemptsSuccessorCreationOnlyOnceAfterFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput([this]([[maybe_unused]] unsigned number)
    {
        ++successorAttempts;
        return std::unique_ptr<gks::FileOutput>{};
    }));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());

    EXPECT_EQ(1u, successorAttempts);
}
TEST_F(TestSvg, marksVectorCellRunsForCrispRendering)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Grect corners{{0.2f, 0.8f}, {0.7f, 0.3f}};
    Gidim size{2, 1};
    Gint colors[]{2, 4};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    close();

    EXPECT_NE(std::string::npos, capture().find("shape-rendering=\"crispEdges\""));
}
} // namespace
