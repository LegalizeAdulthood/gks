#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
using postscript_test::OutputState;
using postscript_test::ScriptedOutput;

class TestEps : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_EPS));
        opened = true;
    }

    void openWithOutput()
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openEpsOutput(std::make_unique<ScriptedOutput>(outputState),
                [&](unsigned number) -> std::unique_ptr<gks::PostScriptOutput>
                {
                    generatedFrame = number;
                    ++rollovers;
                    return {};
                });
        });
        const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_EPS);
        gks::setWorkstationFactoryForTest({});
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    Gint closeResult()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        const Gint result = gclosews(wsId);
        opened = false;
        return result;
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void line(Gpoint first, Gpoint last)
    {
        Gpoint points[]{first, last};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    }

    void useCourier()
    {
        Gtxfp font{1, GP_STRING};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    }

    static std::string wideLabel()
    {
        std::string label;
        for (int glyph = 0; glyph < 48; ++glyph)
        {
            label += "(\\)\240";
        }
        return label;
    }

    void drawWideLabel()
    {
        ASSERT_NO_FATAL_FAILURE(useCourier());
        Gpoint position{0.25f, 0.5f};
        ASSERT_EQ(GERROR_NONE, gtext(&position, wideLabel().c_str()));
    }

    void setViewport(Glimit viewport)
    {
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    }

    void close()
    {
        ASSERT_EQ(GERROR_NONE, closeResult());
    }

    std::string successor(unsigned number = 2) const
    {
        const std::filesystem::path first(path);
        return (first.parent_path() / (first.stem().string() + "-"
            + std::to_string(number) + first.extension().string())).string();
    }

    std::string capture(std::string_view destination = {}) const
    {
        std::ifstream file(destination.empty() ? path : std::string(destination), std::ios::binary);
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
        std::filesystem::remove(successor(), error);
        std::filesystem::remove(successor(3), error);
        std::filesystem::remove(path + ".peer.eps", error);
        TestGKSOpen::TearDown();
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "gks-eps-" + name + ".eps";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
    OutputState outputState;
    unsigned generatedFrame = 0;
    unsigned rollovers = 0;
};

TEST_F(TestEps, rotatesTheIllustrationThroughThePageOrientationEscape)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {200, 300}));
    ASSERT_EQ(GERROR_NONE, postscript_test::setOrientation(wsId, GPAGE_LANDSCAPE));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.25f, 0.75f}));

    const Gint status = closeResult();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 50 49 150 51\n"));
}

TEST_F(TestEps, translatesThePaintedBoundsOfThePlacedIllustration)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPlacement(wsId, {15, 20, 100, 80}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.5f}, Gpoint{0.75f, 0.5f}));

    const Gint status = closeResult();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 35 59 75 61\n"));
}

TEST_F(TestEps, includesThePaintedDrawableBackgroundInTheBounds)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {200, 300}));
    ASSERT_EQ(GERROR_NONE, postscript_test::setBackground(wsId, GPAGE_BACKGROUND_DRAWABLE));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.25f}));

    const Gint status = closeResult();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 0 0 200 300\n"));
}

TEST_F(TestEps, derivesBoundsFromPaintedMarksAtTheRequestedSize)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {200, 300}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.25f}));

    const Gint status = closeResult();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 50 49 150 51\n"));
}

struct CapBounds
{
    Gfilelinecap cap;
    const char *boundingBox;
};

void PrintTo(const CapBounds &value, std::ostream *output)
{
    *output << "cap " << value.cap;
}

class TestEpsCap : public TestEps, public testing::WithParamInterface<CapBounds>
{};

INSTANTIATE_TEST_SUITE_P(Caps, TestEpsCap, testing::Values(
    CapBounds{GFILE_CAP_FLAT, "%%BoundingBox: 17 17 83 83\n"},
    CapBounds{GFILE_CAP_ROUND, "%%BoundingBox: 15 15 85 85\n"},
    CapBounds{GFILE_CAP_SQUARE, "%%BoundingBox: 10 10 90 90\n"}));

TEST_P(TestEpsCap, derivesTheBoundsFromThePaintedCap)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {100, 100}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(20));
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineCap(wsId, GetParam().cap));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find(GetParam().boundingBox));
}

struct MiterBounds
{
    Gfilemiterlimit limit;
    const char *boundingBox;
};

void PrintTo(const MiterBounds &value, std::ostream *output)
{
    *output << "miter limit " << value.limit;
}

class TestEpsMiter : public TestEps, public testing::WithParamInterface<MiterBounds>
{};

INSTANTIATE_TEST_SUITE_P(Miters, TestEpsMiter, testing::Values(
    MiterBounds{2, "%%BoundingBox: 20 16 80 84\n"},
    MiterBounds{3, "%%BoundingBox: 20 16 98 84\n"}));

TEST_P(TestEpsMiter, boundsTheAcuteCornerAtTheSelectedMiterLimit)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {100, 100}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(20));
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineJoin(wsId, GFILE_JOIN_MITER));
    ASSERT_EQ(GERROR_NONE, postscript_test::setMiterLimit(wsId, GetParam().limit));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.5f}, {0.25f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(3, points));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find(GetParam().boundingBox));
}

TEST_F(TestEps, registersAsVectorOutput)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_EPS, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestEps, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_EPS, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestEps, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint status = ginqnumavailinput(GWSTYPE_EPS, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, status);
}

TEST_F(TestEps, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestEps, reportsAnUnopenableFile)
{
    const std::string connection = path + "/missing.eps";

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_EPS);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}
TEST_F(TestEps, writesNumericBoundsInTheHeader)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(0, capture().find("%!PS-Adobe-3.0 EPSF-3.0\n"
        "%%BoundingBox: 24 24 76 76\n%%LanguageLevel: 2\n"));
}

TEST_F(TestEps, writesZeroBoundsForAnUnusedConnection)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string file = capture();
    EXPECT_EQ(0, file.find("%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 0 0\n"));
    EXPECT_NE(std::string::npos, file.find("\n%%EOF\n"));
}
TEST_F(TestEps, usesPrivateInterpreterState)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("%%BeginProlog\nsave\n16 dict begin\n"));
    EXPECT_NE(std::string::npos, file.find("grestore\nend\nrestore\n%%EOF\n"));
}

TEST_F(TestEps, leavesPrinterControlToTheHost)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    std::istringstream commands(capture());
    static constexpr std::array<std::string_view, 19> restricted{
        "banddevice", "exitserver", "initmatrix", "setshared", "clear", "framedevice",
        "quit", "startjob", "cleardictstack", "grestoreall", "renderbands", "copypage",
        "initclip", "setglobal", "erasepage", "initgraphics", "setpagedevice", "showpage",
        "statusdict"
    };
    for (std::string token; commands >> token;)
    {
        EXPECT_EQ(restricted.end(), std::find(restricted.begin(), restricted.end(), token))
            << token;
    }
}

TEST_F(TestEps, declaresTheNativeFontResource)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gtxfp font{1, GP_STRING};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    Gpoint position{0.25f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "EPS"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("%%DocumentNeededResources: font Courier\n"));
}

TEST_F(TestEps, omitsUnusedFontResources)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ(std::string::npos, capture().find("Courier"));
}
TEST_F(TestEps, reportsThePortraitDrawableExtent)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_EPS, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_NEAR(0.19155f, size.device.x, 0.0002f);
    EXPECT_NEAR(0.27864f, size.device.y, 0.0002f);
}

TEST_F(TestEps, rotatesTheLandscapeDrawingInEpsCoordinates)
{
    ASSERT_NO_FATAL_FAILURE(open("landscape:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("543 0 translate\n90 rotate\n"));
    EXPECT_NE(std::string::npos, file.find("%%BoundingBox: 492 25 494 75\n"));
}

TEST_F(TestEps, usesTheSharedGrayscaleRealization)
{
    ASSERT_NO_FATAL_FAILURE(open("landscape:gray:"));
    Gcobundl ink{};

    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 2, GREALIZED, &ink));

    EXPECT_FLOAT_EQ(0.3f, ink.red);
    EXPECT_FLOAT_EQ(ink.red, ink.green);
    EXPECT_FLOAT_EQ(ink.red, ink.blue);
}
TEST_F(TestEps, boundsAButtCappedStrokeAtItsEndpoints)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 25 49 75 51\n"));
}

TEST_F(TestEps, omitsAStrokeThatMissesTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.5f, 2}, {2, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 0 0 0 0\n"));
}

TEST_F(TestEps, excludesTheTrailingDashGapFromBounds)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.5f, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 25 49 46 51\n"));
}

TEST_F(TestEps, boundsTheActualDiagonalMarkerStroke)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DIAGONAL_CROSS));
    Gpoint center[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, center));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 46 46 54 54\n"));
}
TEST_F(TestEps, measuresTheInkOfTheSelectedCourierGlyphs)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint position{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "A"));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 25 50 36 61\n"));
}

TEST_F(TestEps, measuresTheOverhangOfRotatedCourier)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint up{-1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    Gpoint position{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "j"));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 38 51 54 59\n"));
}

TEST_F(TestEps, blankNativeTextLeavesAnEmptyIllustration)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint position{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "   "));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 0 0 0 0\n"));
}

TEST_F(TestEps, measuresTheFallbackStrokeText)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    Gtxfp font{1, GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.1f));
    Gpoint position{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&position, "A"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("\nstroke\n"));
    EXPECT_EQ(std::string::npos, file.find("%%BoundingBox: 0 0 0 0\n"));
}
TEST_F(TestEps, omitsAFillThatMissesTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint vertices[]{{0.5f, 2}, {2, 0.5f}, {2, 2}};

    ASSERT_EQ(GERROR_NONE, gfillarea(3, vertices));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 0 0 0 0\n"));
}

TEST_F(TestEps, measuresAnImageWithReflectedCoordinates)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    Grect rectangle{{0.75f, 0.25f}, {0.25f, 0.75f}};
    Gidim dimensions{2, 1};
    Gint colors[]{2, 4};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 25 25 75 75\n"));
}

TEST_F(TestEps, paintsAndMeasuresAnExplicitBackground)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl green{0, 1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &green));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("0 1 0 setrgbcolor\n0 0 543 790 rectfill\n"));
    EXPECT_NE(std::string::npos, file.find("%%BoundingBox: 0 0 543 790\n"));
}

TEST_F(TestEps, waitsForVisibleDrawingBeforePaintingTheBackground)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl green{0, 1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &green));

    ASSERT_NO_FATAL_FAILURE(line({0.5f, 2}, {2, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%BoundingBox: 0 0 0 0\n"));
}
TEST_F(TestEps, keepsEpsSourceLinesWithinTheInterchangeLimit)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawWideLabel());
    close();

    std::istringstream contents(capture());
    for (std::string source; std::getline(contents, source);)
    {
        EXPECT_LE(source.size(), 255u);
        EXPECT_TRUE(std::all_of(source.begin(), source.end(),
            [](unsigned char byte) { return byte >= 32 && byte <= 126; }));
    }
}

TEST_F(TestEps, wrapsLongLiteralsBetweenEncodedBytes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(drawWideLabel());
    close();

    const std::string document = capture();
    constexpr std::string_view start = "\n0 0 moveto\n";
    const std::size_t first = document.find(start);
    ASSERT_NE(std::string::npos, first);
    const std::size_t last = document.find(" show\n", first);
    ASSERT_NE(std::string::npos, last);
    std::string literal = document.substr(first + start.size(), last - first - start.size());
    ASSERT_NE(std::string::npos, literal.find("\\\n"));
    std::size_t split = literal.find("\\\n");
    while (split != std::string::npos)
    {
        literal.erase(split, 2);
        split = literal.find("\\\n", split);
    }
    std::string expected = "(";
    for (int glyph = 0; glyph < 48; ++glyph)
    {
        expected += "\\(\\\\\\)\\240";
    }
    EXPECT_EQ(expected + ')', literal);
}
TEST_F(TestEps, clearCommitsOneIllustrationPerFile)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 100, 0, 100}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    const std::string first = capture();
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(first, capture());
    EXPECT_NE(std::string::npos, first.find("%%BoundingBox: 25 24 75 26\n"));
    EXPECT_NE(std::string::npos, capture(successor()).find("%%BoundingBox: 25 74 75 76\n"));
}

TEST_F(TestEps, doesNotCreateASuccessorWithoutANewFrame)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    close();

    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestEps, preservesAFileAtTheGeneratedName)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    {
        std::ofstream existing(successor(), std::ios::binary);
        existing << "prior";
    }
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    active = false;

    const Gint status = gclosews(wsId);
    opened = false;

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_EQ("prior", capture(successor()));
}
TEST_F(TestEps, replaysChangedColorRepresentationsWithinTheFrame)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("0 0 1 setrgbcolor\n"));
    EXPECT_EQ(std::string::npos, file.find("1 0 0 setrgbcolor\n"));
    EXPECT_FALSE(std::filesystem::exists(successor()));
}

TEST_F(TestEps, dropsTheFontResourceOnDeferredRegeneration)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint position{0.5f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&position, "EPS"));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    close();

    EXPECT_EQ(std::string::npos, capture().find("Courier"));
}

TEST_F(TestEps, opensIndependentIllustrations)
{
    ASSERT_NO_FATAL_FAILURE(open());
    const std::string peer = path + ".peer.eps";
    constexpr Gint other = wsId + 1;
    ASSERT_EQ(GERROR_NONE, gopenws(other, peer.c_str(), GWSTYPE_EPS));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
    active = false;

    ASSERT_EQ(GERROR_NONE, gactivatews(other));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(4));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.5f}, {0.75f, 0.5f}));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(other));
    ASSERT_EQ(GERROR_NONE, gclosews(other));
    close();

    EXPECT_NE(std::string::npos, capture().find("1 0 0 setrgbcolor\n"));
    EXPECT_NE(std::string::npos, capture(peer).find("0 0 1 setrgbcolor\n"));
}
TEST_F(TestEps, refusesToReplayAPartiallyWrittenIllustration)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    outputState.remaining = 90;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));
    const std::string partial = outputState.bytes;
    outputState.remaining = 4096;

    const Gint result = gclearws(wsId, GCONDITIONALLY);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_EQ(partial, outputState.bytes);
}

TEST_F(TestEps, reportsAFailedOutputFlush)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failFlush = true;

    const Gint result = gupdatews(wsId, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());
}

TEST_F(TestEps, reportsAFailedOutputClose)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failClose = true;

    const Gint result = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_TRUE(outputState.closed);
}

TEST_F(TestEps, doesNotRetrySuccessorCreation)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    const std::string first = outputState.bytes;
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));

    const Gint result = gclearws(wsId, GCONDITIONALLY);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_EQ(2u, generatedFrame);
    EXPECT_EQ(1u, rollovers);
    EXPECT_EQ(first, outputState.bytes);
}
TEST_F(TestEps, retainsFractionalBoundsForEmbedding)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(setViewport({0, 10, 0, 10}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("%%HiResBoundingBox: 2.5 2 7.5 3\n"));
}
} // namespace
