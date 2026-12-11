#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/tek4663_serial.h>
#include <gks/tek4663_alpha.h>

#include <TestGKSOpen.h>
#include <hp_test_stream.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
class TestTek4663Capture : public TestGKSOpen
{
protected:
    void openPlotter(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4663));
        opened = true;
    }

    void closePlotter()
    {
        if (active)
        {
            ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        ASSERT_EQ(GERROR_NONE, gclosews(wsId));
        opened = false;
    }

    void beginDrawing()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
        Glimit viewport{0, 100, 0, 100};
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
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
            closePlotter();
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4663-" + name + ".plt";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
};

TEST_F(TestTek4663Capture, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4663, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

TEST_F(TestTek4663Capture, recordsAddressedFormat3Startup)
{
    openPlotter("address=C:");

    closePlotter();

    EXPECT_EQ("\x1b" "CE\x1b" "CCC3\x01\x1b" "CF", capture());
}

TEST_F(TestTek4663Capture, rejectsAnInvalidPlotterAddress)
{
    const std::string connection = "address=Z:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4663);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_F(TestTek4663Capture, reportsUsableDraftingPageInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4663, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.5334f, size.device.x);
    EXPECT_FLOAT_EQ(0.3937f, size.device.y);
}

TEST_F(TestTek4663Capture, usesTheAdusOfTheSelectedPage)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("paper=A:margins=graphing:vertical:"));
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(2866, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(4095, transform.current.v.ymax);
}

TEST_F(TestTek4663Capture, rejectsAnUnqualifiedHardClippedPage)
{
    const std::string connection = "vertical:" + path;

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4663);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}

constexpr std::string_view format3Startup = "\x1b" "AE\x1b" "ACC3\x01";

class TestTek4663BinaryPath : public TestTek4663Capture, public testing::WithParamInterface<Gint> {};

TEST_P(TestTek4663BinaryPath, writesTheFullFirstAddressAndShorterDraws)
{
    const std::string format = std::to_string(GetParam());
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=" + format + ":"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint line[]{{0, 0}, {0.04f, 0.04f}, {0.08f, 0.08f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(3, line));
    closePlotter();

    const std::string startup = "\x1b" "AE\x1b" "ACC" + format + '\x01';
    EXPECT_EQ(startup + "\x1b" "ABP1\x01\x1b" "ABL0\x01\x1d"
        " \x60\x60\x60\x60 @aAbB\x1d" " \x60\x60\x60" "b B\x1b" "AF", capture());
}

TEST_P(TestTek4663BinaryPath, reseedsTheAddressAfterACircle)
{
    const std::string format = std::to_string(GetParam());
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=" + format + ":option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint position{0.48f, 0.48f};
    Gpoint line[]{{0.48f, 0.48f}, {0.52f, 0.52f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &position));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    closePlotter();

    const std::string wire = capture();
    const std::size_t circle = wire.find("\x1b" "AAC");
    ASSERT_NE(std::string::npos, circle);
    EXPECT_NE(std::string::npos, wire.find("\x1d \x60\x60\x60" "l LmM", circle));
}

INSTANTIATE_TEST_SUITE_P(Formats, TestTek4663BinaryPath, testing::Values(3, 4));

TEST_F(TestTek4663Capture, startsDisconnectedPathsWithPenUp)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint first[]{{0, 0}, {0.04f, 0.04f}};
    Gpoint second[]{{0.08f, 0.08f}, {0.12f, 0.12f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    closePlotter();

    const std::string bytes = capture();
    EXPECT_EQ(3, std::count(bytes.begin(), bytes.end(), '\x1d'));
}

TEST_F(TestTek4663Capture, writesAddressedNativeVectors)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0.04f, 0.08f}, {0.20f, 0.24f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "AX4,8\r\x1b" "AY20,24\r"));
}

TEST_F(TestTek4663Capture, selectsTheSecondPenOnlyOnce)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    Gpoint first[]{{0.04f, 0.04f}, {0.08f, 0.08f}};
    Gpoint second[]{{0.12f, 0.12f}, {0.16f, 0.16f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    closePlotter();

    const std::string bytes = capture();
    const std::string_view pen = "\x1b" "ABP2\x01";
    const std::size_t selection = bytes.find(pen);
    ASSERT_NE(std::string::npos, selection);
    EXPECT_EQ(std::string::npos, bytes.find(pen, selection + 1));
}

TEST_F(TestTek4663Capture, realizesAnInkUsingBothLoadedPens)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("pens=ff0000,0000ff:"));
    Gcobundl requested{0.1f, 0, 0.9f};
    Gcobundl realized{};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &requested));
    ASSERT_EQ(GERROR_NONE, ginqcolorrepvalue(wsId, 1, GREALIZED, &realized));

    EXPECT_FLOAT_EQ(1, realized.blue);
}

TEST_F(TestTek4663Capture, cachesTheNativeDashSettings)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint first[]{{0, 0}, {0.5f, 0}};
    Gpoint second[]{{0, 0.2f}, {0.5f, 0.2f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, first));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, second));
    closePlotter();

    const std::string bytes = capture();
    const std::string_view setting = "\x1b" "ABD8,5\r\x1b" "ABS39\r\x1b" "ABL1\r";
    const std::size_t firstSetting = bytes.find(setting);
    ASSERT_NE(std::string::npos, firstSetting);
    EXPECT_EQ(std::string::npos, bytes.find(setting, firstSetting + 1));
}

TEST_F(TestTek4663Capture, usesSoftwareDashRunsInFormat3)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    Gpoint points[]{{0, 0}, {1, 0}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    closePlotter();

    const std::string bytes = capture();
    EXPECT_GT(std::count(bytes.begin(), bytes.end(), '\x1d'), 1);
}

TEST_F(TestTek4663Capture, usesNativePointPlot)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint mark[]{{0.4f, 0.4f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, mark));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "ABL3\r\x1b" "AX39,40\r\x1b" "AY40,40\r"));
}

class TestTek4663Arc : public TestTek4663Capture,
    public testing::WithParamInterface<bool> {};

TEST_P(TestTek4663Arc, sendsTheArcInTheSelectedFormat)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter(GetParam() ? "format=2:option31:" : "option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint start{0.75f, 0.5f};
    Gpoint middle{0.5f, 0.75f};
    Gpoint finish{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &middle, &finish));
    ASSERT_NO_FATAL_FAILURE(closePlotter());

    const char terminator = GetParam() ? '\r' : '\x01';
    const std::string arc = std::string("\x1b" "ABA0") + terminator
        + "\x1b" "AAA50,75,25,50" + terminator;
    const std::string bytes = capture();
    EXPECT_NE(std::string::npos, bytes.find(arc)) << testing::PrintToString(bytes);
}

INSTANTIATE_TEST_SUITE_P(SerialFormats, TestTek4663Arc, testing::Bool(),
    [](const testing::TestParamInfo<bool> &info) -> std::string
    {
        return info.param ? "Decimal" : "Packed";
    });

TEST_F(TestTek4663Capture, fallsBackForAnArcWithoutOption31)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint start{0.75f, 0.5f};
    Gpoint middle{0.5f, 0.75f};
    Gpoint finish{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, garc(&start, &middle, &finish));
    ASSERT_NO_FATAL_FAILURE(closePlotter());

    const std::string bytes = capture();
    EXPECT_NE(std::string::npos, bytes.find("\x1b" "AX75,50\r\x1b" "ABO1\r\x1b" "AY,5,-2,5"))
        << testing::PrintToString(bytes);
}

TEST_F(TestTek4663Capture, usesOption31CircleInterpolation)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint mark[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, mark));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "AAC3\r"));
}

TEST_F(TestTek4663Capture, usesOption31ForAHollowCircleGdp)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_NO_FATAL_FAILURE(closePlotter());

    const std::string bytes = capture();
    EXPECT_NE(std::string::npos, bytes.find("\x1b" "AX50,50\r\x1b" "AAC25\r"))
        << testing::PrintToString(bytes);
}

TEST_F(TestTek4663Capture, retainsTheSharedSolidCircleFill)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_NO_FATAL_FAILURE(closePlotter());

    const std::string bytes = capture();
    EXPECT_EQ(std::string::npos, bytes.find("\x1b" "AAC25")) << testing::PrintToString(bytes);
}

TEST_F(TestTek4663Capture, sendsTheCircleAfterCopyingTheRetainedGeometry)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:option31:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    static constexpr Gint wiss = 43;
    ASSERT_EQ(GERROR_NONE, gopenws(wiss, nullptr, GWSTYPE_WISS));
    ASSERT_EQ(GERROR_NONE, gactivatews(wiss));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GHOLLOW));
    Gpoint center{0.5f, 0.5f};
    Gpoint edge{0.75f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gcreateseg(3));
    ASSERT_EQ(GERROR_NONE, gcircle(&center, &edge));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gdeactivatews(wiss));
    const Gfloat shift[2][3]{{1, 0, 0.1f}, {0, 1, 0}};
    ASSERT_EQ(GERROR_NONE, gsetsegtran(3, shift));

    ASSERT_EQ(GERROR_NONE, gcopysegws(wsId, 3));
    ASSERT_NO_FATAL_FAILURE(closePlotter());

    const std::string bytes = capture();
    EXPECT_NE(std::string::npos, bytes.find("\x1b" "AX60,50\r\x1b" "AAC25\r"))
        << testing::PrintToString(bytes);

    EXPECT_EQ(GERROR_NONE, gclosews(wiss));
}

TEST_F(TestTek4663Capture, writesNativeAlphaAttributes)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.22f));
    Gpoint start{0.2f, 0.2f};

    ASSERT_EQ(GERROR_NONE, gtext(&start, "AB"));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "AI20,36\x01\x1b" "AJ0\x01\x1b" "AT0\x01" "AB"));
}

TEST_F(TestTek4663Capture, mapsNativeAlphaExpansionToTheCharacterSize)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.20f));
    ASSERT_EQ(GERROR_NONE, gsetcharexpan(1.5f));
    Gpoint start{0.2f, 0.2f};

    ASSERT_EQ(GERROR_NONE, gtext(&start, "A"));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "ABZ18,20\r"));
}

TEST_F(TestTek4663Capture, inquiresTheAdvanceFromTheSelectedAlphaRatio)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.20f));
    ASSERT_EQ(GERROR_NONE, gsetcharspace(0.3f));
    Gpoint start{0.2f, 0.2f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &start, "AB", &extent));

    EXPECT_FLOAT_EQ(0.68f, extent.concat.x);
}

TEST_F(TestTek4663Capture, sendsTheRequestedNonCardinalRotation)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.20f));
    Gpoint up{-1, 1};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    Gpoint start{0.5f, 0.2f};

    ASSERT_EQ(GERROR_NONE, gtext(&start, "A"));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "AJ45.0\r"));
}

TEST_F(TestTek4663Capture, preservesTheNextVectorAfterDownloadedText)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:option32:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{GTX_TEK4663_DOWNLOADED_A, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.20f));
    Gpoint start{0.2f, 0.2f};
    Gpoint line[]{{0.5f, 0.5f}, {0.6f, 0.8f}};

    ASSERT_EQ(GERROR_NONE, gtext(&start, "A"));
    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    closePlotter();

    const std::string bytes = capture();
    const std::size_t label = bytes.find("\x1b" "AT12\rA");
    ASSERT_NE(std::string::npos, label);
    EXPECT_NE(std::string::npos, bytes.find("\x1b" "AX50,50\r\x1b" "AY60,80\r", label));
}

class TestTek4663DownloadedGlyph : public TestTek4663Capture,
    public testing::WithParamInterface<bool> {};

TEST_P(TestTek4663DownloadedGlyph, requiresOption32ForTheDownloadedFont)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter(GetParam() ? "format=2:option32:" : "format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{GTX_TEK4663_DOWNLOADED_A, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.20f));
    Gpoint start{0.2f, 0.2f};

    ASSERT_EQ(GERROR_NONE, gtext(&start, "A"));
    closePlotter();

    EXPECT_EQ(GetParam(), capture().find("\x1b" "ACN12,A\r") != std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Installed, TestTek4663DownloadedGlyph, testing::Bool());

TEST_F(TestTek4663Capture, returnsTheQuantizedNativeTextAdvance)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gtxfp font{1, GP_STRING};
    Gtxalign alignment{GAH_LEFT, GAV_BOTTOM};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    ASSERT_EQ(GERROR_NONE, gsettextalign(&alignment));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.22f));
    Gpoint start{0.2f, 0.2f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &start, "AB", &extent));

    EXPECT_FLOAT_EQ(0.6f, extent.concat.x);
}

TEST_F(TestTek4663Capture, fillsUsingPenSpacedSpans)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint rectangle[]{{0.10f, 0.12f}, {0.22f, 0.12f}, {0.22f, 0.21f}, {0.10f, 0.21f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(4, rectangle));
    closePlotter();

    const std::string bytes = capture();
    EXPECT_GE(std::count(bytes.begin(), bytes.end(), '\x1d'), 3);
}

TEST_F(TestTek4663Capture, mergesCellsRealizedByTheSamePen)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gcobundl black{0, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &black));
    Grect rectangle{{0.1f, 0.6f}, {0.4f, 0.57f}};
    Gidim dimensions{3, 1};
    Gint colors[]{1, 2, 0};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    closePlotter();

    const std::string bytes = capture();
    EXPECT_EQ(2, std::count(bytes.begin(), bytes.end(), '\x1d'));
}

TEST_F(TestTek4663Capture, leavesPaperCellsUnmarked)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Grect rectangle{{0.1f, 0.6f}, {0.4f, 0.57f}};
    Gidim dimensions{1, 1};
    Gint colors[]{0};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, colors));
    closePlotter();

    EXPECT_EQ(std::string(format3Startup) + "\x1b" "AF", capture());
}

TEST_F(TestTek4663Capture, refusesToClearAMarkedSheet)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));

    const Gint result = gclearws(wsId, GALWAYS);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
}

TEST_F(TestTek4663Capture, discardsAnUnsentSheet)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter());
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    closePlotter();

    EXPECT_EQ(std::string(format3Startup) + "\x1b" "AF", capture());
}

TEST_F(TestTek4663Capture, raisesThePenBeforeDeviceOff)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    closePlotter();

    const std::string bytes = capture();
    const std::string_view sequence = "\x1b" "AX8,8\r\x1b" "AF";
    ASSERT_GE(bytes.size(), sequence.size());
    EXPECT_EQ(sequence, std::string_view(bytes).substr(bytes.size() - sequence.size()));
}

TEST_F(TestTek4663Capture, writesTheOptionalRollAdvanceAtClose)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:roll=960:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "ABF960\r\x1b" "ABC\x1b" "AF"));
}

TEST_F(TestTek4663Capture, usesPageChangeForAnExplicitSheetJob)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("sheet-change:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "ABC\x1b" "AF"));
}

TEST_F(TestTek4663Capture, leavesTheRollStillWhenClearingUnsentWork)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("roll=960:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0, 0}, {0.08f, 0.08f}};
    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    closePlotter();

    EXPECT_EQ(std::string::npos, capture().find("\x1b" "ABC"));
}

class TestTek4663Serial : public testing::Test
{
protected:
    void open(std::string_view options = "duplex:", std::deque<std::string> replies = {})
    {
        std::unique_ptr<Hp2393aStream> sink = std::make_unique<Hp2393aStream>();
        stream = sink.get();
        stream->duplex = true;
        stream->replies = std::move(replies);
        workstation = gks::openTek4663WithSink(std::move(sink), options);
        ASSERT_TRUE(workstation);
    }

    void line(Gpoint start, Gpoint finish)
    {
        workstation->polyline({start, finish}, coordinates, GLN_SOLID, 1, 1, nullptr);
    }

    const Gtran coordinates{{0, 100, 0, 100}, {0, 100, 0, 100}};
    Hp2393aStream *stream = nullptr;
    std::unique_ptr<gks::Workstation> workstation;
};

TEST_F(TestTek4663Serial, restoresAbsoluteModeAfterAShorterRelativeDraw)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:duplex:"));
    const Gtran pixels{{0, 2000, 0, 2000}, {0, 2000, 0, 2000}};
    const std::vector<Gpoint> points{{1000, 1000}, {1001, 1000}, {1001, 1002},
        {1000, 1002}, {1000, 1000}};

    workstation->polyline(points, pixels, GLN_SOLID, 1, 1, nullptr);
    ASSERT_TRUE(workstation->update());

    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "AX1000,1000\r"
        "\x1b" "ABO1\r\x1b" "AY1,0,,2,-1,0,,-2\r\x1b" "ABO0\r"));
}

TEST_F(TestTek4663Serial, resumesAfterTheStartFlag)
{
    ASSERT_NO_FATAL_FAILURE(open("flagging:duplex:", {"\x13", "\x11"}));

    EXPECT_EQ(format3Startup, stream->output);
}

TEST_F(TestTek4663Serial, stopsWritingWhileTheStopFlagIsUnanswered)
{
    ASSERT_NO_FATAL_FAILURE(open("flagging:duplex:"));
    stream->output.clear();
    stream->replies.push_back("\x13");
    line({0, 0}, {8, 8});

    ASSERT_FALSE(workstation->update());

    EXPECT_TRUE(stream->output.empty());
}

std::string asciiBlock(Gint first, Gint second, Gint tag, bool endGroup = true)
{
    const auto field = [](Gint value) {
        const std::string number = std::to_string(value) + ".000";
        return std::string(10 - number.size(), ' ') + number;
    };
    return field(first) + ',' + field(second) + ',' + field(tag) + (endGroup ? "\r" : "");
}

TEST(TestTek4663Replies, decodesASplitSignedFormat2Record)
{
    const std::string wire = asciiBlock(-12, 27, 3);
    std::string bytes = wire.substr(0, 13);
    ASSERT_FALSE(gks::takeTek4663Ascii(bytes, 0, "\r"));
    bytes.append(wire.substr(13));

    const std::optional<gks::Tek4663Reply> reply = gks::takeTek4663Ascii(bytes, 0, "\r");

    ASSERT_TRUE(reply);
    EXPECT_EQ(gks::Tek4663ReplyKind::Data, reply->kind);
    EXPECT_EQ(-12, reply->first);
    EXPECT_EQ(27, reply->second);
    EXPECT_EQ(3, reply->tag);
}

TEST_F(TestTek4663Serial, qualifiesTheConfiguredViewportAcrossTwoBlocks)
{
    const std::string viewport = asciiBlock(0, 4095, 0, false) + asciiBlock(0, 3022, 2);

    ASSERT_NO_FATAL_FAILURE(open("format=2:verify:duplex:",
        {asciiBlock(4663, 1537, 2), asciiBlock(0, 4800, 2), viewport}));

    EXPECT_NE(std::string::npos, stream->output.find("\x1b" "ACV"));
}

TEST(TestTek4663Replies, rejectsOutOfMediaInTheLiveRollProfile)
{
    std::unique_ptr<Hp2393aStream> stream = std::make_unique<Hp2393aStream>();
    stream->duplex = true;
    stream->replies = {asciiBlock(4663, 1537, 2), asciiBlock(0x8400, 4800, 2)};

    const std::unique_ptr<gks::Workstation> plotter =
        gks::openTek4663WithSink(std::move(stream), "format=2:roll=960:duplex:");

    EXPECT_FALSE(plotter);
}

TEST_F(TestTek4663Serial, retriesOneExplicitlyRejectedBlock)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:block=128:duplex:"));
    stream->output.clear();
    stream->replies = {"I\r", "A\r"};
    line({0, 0}, {8, 8});

    ASSERT_TRUE(workstation->update());

    const std::string &wire = stream->output;
    ASSERT_FALSE(wire.empty());
    ASSERT_EQ(0, wire.size() % 2);
    const std::string block = wire.substr(0, wire.size() / 2);
    EXPECT_EQ(block + block, wire);
}

TEST_F(TestTek4663Serial, buildsChecksummedBlocksForAddressH)
{
    ASSERT_NO_FATAL_FAILURE(open("address=H:format=2:block=128:duplex:"));
    stream->output.clear();
    stream->replies = {"A\r"};
    line({0, 0}, {8, 8});

    ASSERT_TRUE(workstation->update());

    EXPECT_EQ("\x1b" "H(\x1b" "HBP1\r\x1b" "HBL0\r\x1b" "HX0,0\r\x1b" "HY8,8\r\x1b" "H)1486\r",
        stream->output);
}

TEST_F(TestTek4663Serial, returnsTheFirstPanelPoint)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    stream->replies = {asciiBlock(100, 150, 0), asciiBlock(100, 150, 2)};

    const gks::InputEvent event = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, event.kind);
    EXPECT_EQ(100, event.position.x);
    EXPECT_EQ(150, event.position.y);

    input->end();
}

TEST_F(TestTek4663Serial, drainsTheCancellationRecord)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    stream->replies = {asciiBlock(100, 150, 2)};
    stream->output.clear();

    input->end();

    EXPECT_EQ("\x1b" "AAG0\r\x1b" "AL", stream->output);
    EXPECT_TRUE(stream->replies.empty());
}

TEST_F(TestTek4663Serial, requestsASampleWithoutArmingThePanel)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator-modes:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GSAMPLE, GNOECHO));
    input->selectPollDevice(GFN_REQUEST_LOCATOR);
    stream->output.clear();
    stream->replies = {asciiBlock(100, 150, 2)};

    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);

    EXPECT_EQ("\x1b" "AM", stream->output);
}

TEST_F(TestTek4663Serial, keepsThePanelArmedForAnotherEvent)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator-modes:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_EQ(GERROR_NONE, input->changeMode(GFN_SET_LOCATOR_MODE, 1, GEVENT, GNOECHO));
    stream->replies = {asciiBlock(100, 150, 0), asciiBlock(120, 170, 1)};

    ASSERT_EQ(gks::InputEventKind::Position, input->poll().kind);
    ASSERT_EQ(gks::InputEventKind::Trigger, input->poll().kind);
    const gks::InputEvent second = input->poll();

    ASSERT_EQ(gks::InputEventKind::Position, second.kind);
    EXPECT_FLOAT_EQ(120, second.position.x);

    stream->replies = {asciiBlock(120, 170, 2)};
    input->stopContinuousInput();
}

TEST_F(TestTek4663Serial, finishesAnOperatorStrokeOnTheFinalDraw)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    gks::InputPrompt prompt{GNOECHO, {}, {}, GFN_REQUEST_STROKE};
    prompt.pointLimit = 2;
    ASSERT_TRUE(input->begin(prompt));
    stream->replies = {asciiBlock(30, 40, 0), asciiBlock(50, 60, 3)};

    const gks::InputEvent first = input->read();
    const gks::InputEvent last = input->read();
    const gks::InputEvent completion = input->read();

    ASSERT_EQ(gks::InputEventKind::Position, first.kind);
    ASSERT_EQ(gks::InputEventKind::Position, last.kind);
    EXPECT_FLOAT_EQ(30, first.position.x);
    EXPECT_FLOAT_EQ(50, last.position.x);
    EXPECT_EQ(gks::InputEventKind::Trigger, completion.kind);

    input->end();
}

TEST_F(TestTek4663Serial, appliesTheStrokePointLimitToThePanel)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    gks::InputPrompt prompt{GNOECHO, {}, {}, GFN_REQUEST_STROKE};
    prompt.pointLimit = 5;
    stream->output.clear();

    ASSERT_TRUE(input->begin(prompt));

    EXPECT_EQ("\x1b" "AAG5\r\x1b" "AK", stream->output);

    stream->replies = {asciiBlock(0, 0, 2)};
    input->end();
}

TEST_F(TestTek4663Serial, restrictsContinuousModesToLocator)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator-modes:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);

    const GError result = input->changeMode(GFN_SET_STROKE_MODE, 1, GEVENT, GNOECHO);

    EXPECT_EQ(GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE, result);
}

TEST_F(TestTek4663Serial, blocksLaterWritesAfterAnInterruptedVector)
{
    ASSERT_NO_FATAL_FAILURE(open());
    stream->failNextWrite = true;
    line({0, 0}, {8, 8});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    line({10, 10}, {16, 16});
    const bool accepted = workstation->update();

    EXPECT_FALSE(accepted);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4663Serial, refusesClearAfterALostBlockAcknowledgement)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:block=128:duplex:"));
    line({0, 0}, {8, 8});
    ASSERT_FALSE(workstation->update());
    stream->output.clear();

    const bool cleared = workstation->clear(GALWAYS);

    EXPECT_FALSE(cleared);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4663Serial, blocksOutputAfterAnIncompletePanelReply)
{
    ASSERT_NO_FATAL_FAILURE(open("format=2:locator:duplex:"));
    gks::RequestInput *input = workstation->requestInput();
    ASSERT_TRUE(input);
    ASSERT_TRUE(input->begin({GNOECHO, {}}));
    stream->replies = {"   100."};
    ASSERT_EQ(gks::InputEventKind::Closed, input->read().kind);
    stream->output.clear();

    input->end();
    line({10, 10}, {16, 16});
    const bool accepted = workstation->update();

    EXPECT_FALSE(accepted);
    EXPECT_TRUE(stream->output.empty());
}

TEST_F(TestTek4663Capture, usesCarriageReturnForNativeArguments)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    Gpoint points[]{{0.1f, 0.2f}, {0.3f, 0.4f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, points));
    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "AX10,20\r\x1b" "AY30,40\r"));
}

TEST_F(TestTek4663Capture, usesSohForPackedArguments)
{
    openPlotter();

    closePlotter();

    EXPECT_NE(std::string::npos, capture().find("\x1b" "ACC3\x01"));
}

TEST_F(TestTek4663Capture, emitsMixedNativeLineAndPointCommands)
{
    ASSERT_NO_FATAL_FAILURE(openPlotter("format=2:"));
    ASSERT_NO_FATAL_FAILURE(beginDrawing());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint line[]{{0.1f, 0.2f}, {0.3f, 0.4f}};
    Gpoint mark[]{{0.6f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(2, line));
    ASSERT_EQ(GERROR_NONE, gpolymarker(1, mark));
    closePlotter();

    const std::string_view expected = "\x1b" "AX10,20\r\x1b" "AY30,40\r\x1b"
        "ABL3\r\x1b" "AX59,50\r\x1b" "AY60,50\r";
    EXPECT_NE(std::string::npos, capture().find(expected));
}
} // namespace
