#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/pdf.h>
#include <gks/pdf_writer.h>

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#ifdef GKS_HAVE_PDF_FLATE
#include <zlib.h>
#endif

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
class TestPdf : public TestGKSOpen
{
protected:
    void open(std::string_view options = {})
    {
        const std::string connection = std::string(options) + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
        opened = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void openWithOutput()
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openPdfOutput(std::make_unique<postscript_test::ScriptedOutput>(outputState));
        });
        const Gint result = gopenws(wsId, path.c_str(), GWSTYPE_PDF);
        gks::setWorkstationFactoryForTest({});
        opened = result == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, result);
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

    void viewport(Glimit bounds)
    {
        ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &bounds));
    }

    static std::size_t count(std::string_view file, std::string_view token)
    {
        std::size_t total = 0;
        for (std::size_t index = file.find(token); index != std::string_view::npos;
            index = file.find(token, index + token.size()))
        {
            ++total;
        }
        return total;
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

    void close()
    {
        ASSERT_EQ(GERROR_NONE, closeResult());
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

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        const std::size_t suffix = name.find('/');
        if (suffix != std::string::npos)
        {
            name[suffix] = '-';
        }
        return "gks-pdf-" + name + ".pdf";
    }

    static constexpr Gint wsId = 42;
    const std::string path = capturePath();
    bool opened = false;
    bool active = false;
    postscript_test::OutputState outputState;
};

TEST_F(TestPdf, emitsTheNativeProjectingLineCap)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineCap(wsId, GFILE_CAP_SQUARE));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("2 J\n"));
}

TEST_F(TestPdf, emitsTheNativeBevelJoin)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, postscript_test::setLineJoin(wsId, GFILE_JOIN_BEVEL));
    Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.5f}, {0.25f, 0.75f}};

    ASSERT_EQ(GERROR_NONE, gpolyline(3, points));
    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("2 j\n"));
}

TEST_F(TestPdf, registersAsVectorOutput)
{
    Gwsclass type{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_PDF, &type));

    EXPECT_EQ(GVECTOR, type);
}

TEST_F(TestPdf, registersAsOutputOnly)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_PDF, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestPdf, rejectsInputDeviceInquiries)
{
    Gnumdev count{};

    const Gint result = ginqnumavailinput(GWSTYPE_PDF, &count);

    EXPECT_EQ(GERROR_WS_NOT_INPUT_OUTIN, result);
}

TEST_F(TestPdf, opensTheNamedFile)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_TRUE(std::filesystem::is_regular_file(path));
}

TEST_F(TestPdf, rejectsAnUnopenableFile)
{
    const std::string connection = path + "/missing.pdf";

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
TEST_F(TestPdf, writesTheBinaryPdfHeader)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    EXPECT_EQ(0u, capture().find("%PDF-1.4\n%\342\343\317\323\n"));
}

TEST(TestPdfWriter, recordsOffsetsAtTheStartOfEachObject)
{
    std::ostringstream bytes;
    gks::PdfWriter writer(bytes);
    const gks::PdfObject root = writer.reserveObject();
    const gks::PdfObject resource = writer.reserveObject();
    ASSERT_TRUE(writer.object(resource, "<< /Example (resource) >>"));
    ASSERT_TRUE(writer.object(root, "<< /Type /Catalog >>"));

    ASSERT_TRUE(writer.finish(root));

    const std::string file = bytes.str();
    const std::size_t xref = file.find("xref\n0 3\n");
    ASSERT_NE(std::string::npos, xref);
    EXPECT_NE(std::string::npos,
        file.find("startxref\n" + std::to_string(xref) + "\n%%EOF\n"));
    EXPECT_EQ("0000000000 65535 f \n", file.substr(xref + 9, 20));
    for (gks::PdfObject number : {root, resource})
    {
        const std::size_t entry = xref + 9 + 20 * number;
        const std::size_t offset = std::stoull(file.substr(entry, 10));
        const std::string marker = std::to_string(number) + " 0 obj\n";
        EXPECT_EQ(marker, file.substr(offset, marker.size()));
        EXPECT_EQ(" 00000 n \n", file.substr(entry + 10, 10));
    }
}

TEST(TestPdfWriter, countsOnlyTheRawStreamBytes)
{
    std::ostringstream bytes;
    gks::PdfWriter writer(bytes);
    const gks::PdfObject object = writer.reserveObject();
    constexpr char data[] = "\0\342\nendstream\n\377";
    const std::string payload(data, sizeof(data) - 1);

    ASSERT_TRUE(writer.streamObject(object, "/Example 1 ", payload));

    EXPECT_NE(std::string::npos, bytes.str().find("/Length "
        + std::to_string(payload.size()) + " >>\nstream\n" + payload + "\nendstream\n"));
}
TEST_F(TestPdf, commitsNonemptyPagesInDrawingOrder)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    const std::size_t first = file.find("25 25 m\n75 25 l\n");
    const std::size_t second = file.find("25 75 m\n75 75 l\n");
    ASSERT_NE(std::string::npos, first);
    ASSERT_NE(std::string::npos, second);
    EXPECT_LT(first, second);
    EXPECT_NE(std::string::npos, file.find("/Type /Pages /Count 2 /Kids [3 0 R 5 0 R ]"));
}

TEST_F(TestPdf, closesAnUnusedConnectionWithOneBlankPage)
{
    ASSERT_NO_FATAL_FAILURE(open());

    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("/Type /Pages /Count 1"));
    EXPECT_NE(std::string::npos, file.find("/Length 0"));
}
TEST_F(TestPdf, assignsIndependentMediaBoxesToSuccessivePages)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {400.5f, 600}));
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.75f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {300, 450}));
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.75f}));

    ASSERT_NO_FATAL_FAILURE(close());

    const std::string document = capture();
    const std::size_t first = document.find("/MediaBox [0 0 400.5 600]");
    const std::size_t second = document.find("/MediaBox [0 0 300 450]");
    ASSERT_NE(std::string::npos, second);
    EXPECT_LT(first, second);
}

TEST_F(TestPdf, clipsInsideTheDrawableAreaOfTheSelectedMedia)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPageSize(wsId, {200, 200}));
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.75f}));

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("0 0 164 164 re W n\n"));
}

TEST_F(TestPdf, setsLandscapeThroughThePageOrientationEscape)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setOrientation(wsId, GPAGE_LANDSCAPE));

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("/MediaBox [0 0 792 612]"));
}

TEST_F(TestPdf, translatesThePictureToTheRequestedPlacement)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setPlacement(wsId, {32, 48, 150, 130}));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.75f}));

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_NE(std::string::npos, capture().find("1 0 0 1 32 48 cm\n"));
}

TEST_F(TestPdf, leavesTheBackgroundUnpaintedWhenRequested)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_EQ(GERROR_NONE, postscript_test::setBackground(wsId, GPAGE_BACKGROUND_NONE));
    Gcobundl color{1, 0, 0};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &color));
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line(Gpoint{0.25f, 0.25f}, Gpoint{0.75f, 0.75f}));

    ASSERT_NO_FATAL_FAILURE(close());

    EXPECT_EQ(std::string::npos, capture().find("1 0 0 rg\n"));
}

TEST_F(TestPdf, usesTheLandscapeMediaBox)
{
    ASSERT_NO_FATAL_FAILURE(open("landscape:"));

    close();

    EXPECT_NE(std::string::npos, capture().find("/MediaBox [0 0 792 612]"));
}

TEST_F(TestPdf, translatesToTheDrawableOrigin)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("1 0 0 1 18 18 cm\n"));
}

TEST_F(TestPdf, preservesFractionsFromTheWorkstationWindow)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Glimit window{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    ASSERT_NO_FATAL_FAILURE(viewport({10.25f, 110.25f, 20.5f, 120.5f}));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("10.25 20.5 m\n110.25 120.5 l\n"));
}
TEST_F(TestPdf, restoresThePageScopeBeforeExpandingTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Glimit narrow{0.25f, 0.75f, 0.25f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetviewport(1, &narrow));
    ASSERT_EQ(GERROR_NONE, gselntran(1));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    ASSERT_EQ(GERROR_NONE, gsetclip(GNOCLIP));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("25 25 50 50 re W n\n"));
    EXPECT_NE(std::string::npos, file.find("Q\nq\n0 0 100 100 re W n\n"));
    EXPECT_EQ(count(file, "q\n"), count(file, "Q\n"));
}

TEST_F(TestPdf, omitsAStrokeOutsideTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.5f, 2}, {2, 0.5f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("/Length 0 >>"));
}
TEST_F(TestPdf, emitsTheNewComponentsForAnActiveIndex)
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
    EXPECT_EQ(1, count(file, "1 0 0 RG\n"));
    EXPECT_EQ(1, count(file, "0 0 1 RG\n"));
}

TEST_F(TestPdf, mapsColorToGrayForStrokeAndBackground)
{
    ASSERT_NO_FATAL_FAILURE(open("gray:"));
    ASSERT_NO_FATAL_FAILURE(activate());
    Gcobundl blue{0, 0, 1};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &blue));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("0.11 g\n0 0 576 756 re f\n"));
    EXPECT_NE(std::string::npos, file.find("0.3 G\n"));
}

TEST_F(TestPdf, reusesUnchangedStrokeColorInsideTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(1, count(capture(), "0 0 0 RG\n"));
}
TEST_F(TestPdf, emitsWidthScaledDashOperands)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("2 w\n[16 10] 0 d\n"));
}

TEST_F(TestPdf, restoresSolidDashesWhenTheLineTypeChanges)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DOTTED));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_SOLID));

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    const std::size_t dots = file.find("[1 2] 0 d\n");
    ASSERT_NE(std::string::npos, dots);
    EXPECT_NE(std::string::npos, file.find("[] 0 d\n", dots));
}

TEST_F(TestPdf, keepsTheWidthForAdjacentPaths)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());

    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(1, count(capture(), "1 w\n"));
}
TEST_F(TestPdf, usesFourCubicCurvesForANativeCircle)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint point[]{ {0.5f, 0.5f} };

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, point));
    close();

    EXPECT_EQ(4, count(capture(), " c\n"));
}

TEST_F(TestPdf, rotatesTheNativeMarkerWithItsSegment)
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

    EXPECT_NE(std::string::npos, capture().find("0 1 -1 0 50 50 cm\n"));
}

TEST_F(TestPdf, restoresStrokeStateAfterAMarker)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_CIRCLE));
    Gpoint point[]{{0.5f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, point));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(1, count(capture(), "[16 10] 0 d\n"));
}
TEST_F(TestPdf, usesANativeTextObjectForCourier)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "(\\)\351"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("BT\n/F1 1 Tf\n"));
    EXPECT_NE(std::string::npos, file.find("(\\(\\\\\\)\\351) Tj\nET\n"));
}

TEST_F(TestPdf, sharesTheFontObjectAcrossPages)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};
    ASSERT_EQ(GERROR_NONE, gtext(&point, "First"));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));

    ASSERT_EQ(GERROR_NONE, gtext(&point, "Second"));
    close();

    const std::string file = capture();
    EXPECT_EQ(1, count(file, "/BaseFont /Courier"));
    EXPECT_EQ(2, count(file, "/Font << /F1"));
}

TEST_F(TestPdf, reportsTheCourierAdvanceFromItsLayout)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &point, "AB", &extent));

    EXPECT_NEAR(0.25f + 0.1f * 1.2f / 0.562f, extent.concat.x, 1e-6f);
}
TEST_F(TestPdf, includesAUnicodeMappingForTheNativeFont)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "caf\351"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("/ToUnicode "));
    EXPECT_NE(std::string::npos, file.find("<A0> <FF> <00A0>\n"));
}

TEST_F(TestPdf, writesUnsupportedTextPathsAsStrokes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    ASSERT_EQ(GERROR_NONE, gsettextpath(GTP_UP));
    Gpoint point{0.25f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "AB"));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find(" l\nS\n"));
    EXPECT_EQ(std::string::npos, file.find("/BaseFont /Courier"));
}
TEST_F(TestPdf, usesTheEvenOddPdfFillOperator)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));

    ASSERT_NO_FATAL_FAILURE(fill(GSOLID));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("1 0 0 rg\n"));
    EXPECT_NE(std::string::npos, file.find("h\nf*\n"));
}

TEST_F(TestPdf, isolatesAHollowPathFromTheNextDash)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));

    ASSERT_NO_FATAL_FAILURE(fill(GHOLLOW));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("h\nS\nQ\n"));
    EXPECT_EQ(1, count(file, "[16 10] 0 d\n"));
}
TEST_F(TestPdf, reusesTheSameNativePatternResource)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gint indices[]{2, 4};
    Gptbundl pattern{{2, 1}, indices};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_EQ(1, count(file, "/PatternType 1"));
    EXPECT_EQ(2, count(file, "/Pattern cs /P1 scn"));
}

TEST_F(TestPdf, positionsThePatternUsingTheBasisAndReferencePoint)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Gpoint dimensions{0.25f, 0.125f};
    Gpoint reference{0.125f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&dimensions));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&reference));

    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    EXPECT_NE(std::string::npos, capture().find("/Matrix [25 0 0 12.5 30.5 43]"));
}

TEST_F(TestPdf, createsANewTileWhenItsPaletteChanges)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    Gint indices[]{2, 4};
    Gptbundl pattern{{2, 1}, indices};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    Gcobundl green{0, 1, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &green));
    ASSERT_NO_FATAL_FAILURE(fill(GPATTERN));
    close();

    const std::string file = capture();
    EXPECT_NE(std::string::npos, file.find("/Pattern cs /P2 scn"));
    EXPECT_NE(std::string::npos, file.find("1 0 0 rg\n0 0 0.5 1 re f"));
    EXPECT_NE(std::string::npos, file.find("0 1 0 rg\n0 0 0.5 1 re f"));
}

TEST_F(TestPdf, usesSharedHatchStrokes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-1));

    ASSERT_NO_FATAL_FAILURE(fill(GHATCH));
    close();

    EXPECT_GT(count(capture(), "\nS\n"), 0);
}
TEST_F(TestPdf, writesCellArraysAsPageImageObjects)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim dimensions{3, 2};
    Gint colors[]{2, 3, 4, 0, 1, 7};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &dimensions, colors));
    close();

    const std::string file = capture();
    constexpr char rgb[] = "\377\0\0\0\377\0\0\0\377\377\377\377\0\0\0\377\377\0";
    EXPECT_NE(std::string::npos, file.find("/Subtype /Image /Width 3 /Height 2 "));
    EXPECT_NE(std::string::npos, file.find("50 0 0 50 25 25 cm\n/I1 Do\nQ\n"));
    EXPECT_NE(std::string::npos, file.find("/Length 18 >>\nstream\n"
        + std::string(rgb, sizeof(rgb) - 1) + "\nendstream"));
}

struct CellAxes
{
    const char *name;
    Grect corners;
    const char *matrix;
};

void PrintTo(const CellAxes &axes, std::ostream *output)
{
    *output << axes.name << " (" << axes.matrix << ')';
}

class TestPdfCellAxes : public TestPdf, public testing::WithParamInterface<CellAxes> {};

TEST_P(TestPdfCellAxes, placesTheCellGridWithItsDirectedAxes)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(viewport({0, 100, 0, 100}));
    Grect corners = GetParam().corners;
    Gidim dimensions{2, 1};
    Gint colors[]{2, 4};

    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &dimensions, colors));
    close();

    EXPECT_NE(std::string::npos, capture().find(std::string(GetParam().matrix) + " cm\n/I1 Do\n"));
}

INSTANTIATE_TEST_SUITE_P(DirectedCells, TestPdfCellAxes, testing::Values(
    CellAxes{"Forward", {{0.25f, 0.75f}, {0.75f, 0.25f}}, "50 0 0 50 25 25"},
    CellAxes{"ReflectedX", {{0.75f, 0.75f}, {0.25f, 0.25f}}, "-50 0 0 50 75 25"},
    CellAxes{"ReflectedY", {{0.25f, 0.25f}, {0.75f, 0.75f}}, "50 0 0 -50 25 75"},
    CellAxes{"ReflectedBoth", {{0.75f, 0.25f}, {0.25f, 0.75f}}, "-50 0 0 -50 75 75"}),
    [](const testing::TestParamInfo<CellAxes> &info) { return info.param.name; });

TEST_F(TestPdf, skipsThePaddingOfGrayCellRows)
{
    const std::string connection = "gray:" + path;
    std::unique_ptr<gks::Workstation> workstation = gks::openPdf(connection.c_str());
    ASSERT_TRUE(workstation);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};
    const gks::CellArray array{{{0, 1}, {1, 0}}, {2, 2}, 3, {2, 4, 7, 3, 1, 7}, std::nullopt};

    workstation->cellArray(array, transform);
    ASSERT_TRUE(workstation->close());

    const std::string file = capture();
    constexpr char gray[] = "\115\034\226\0";
    EXPECT_NE(std::string::npos, file.find("/DeviceGray /Length 4 >>\nstream\n"
        + std::string(gray, sizeof(gray) - 1) + "\nendstream"));
}
TEST(TestPdfWriter, reportsFlateAvailabilityForTheBuild)
{
    const bool enabled = gks::pdfSupportsFlate();

#ifdef GKS_HAVE_PDF_FLATE
    EXPECT_TRUE(enabled);
#else
    EXPECT_FALSE(enabled);
#endif
}

std::optional<std::string> failEncoding([[maybe_unused]] std::string_view bytes)
{
    return std::nullopt;
}

TEST(TestPdfWriter, keepsRawStreamBytesOnEncoderFailure)
{
    std::ostringstream data;
    gks::PdfWriter writer(data, &failEncoding);
    const gks::PdfObject content = writer.reserveObject();

    ASSERT_TRUE(writer.streamObject(content, {}, "original stream"));

    EXPECT_NE(std::string::npos, data.str().find("<< /Length 15 >>\nstream\noriginal stream\nendstream\n"));
}

#ifdef GKS_HAVE_PDF_FLATE
TEST(TestPdfWriter, roundTripsFlateWithTheEncodedStreamLength)
{
    std::ostringstream data;
    gks::PdfWriter writer(data, true);
    const gks::PdfObject image = writer.reserveObject();
    const std::string samples(512, static_cast<char>(0xd9));

    ASSERT_TRUE(writer.streamObject(image, {}, samples));

    const std::string file = data.str();
    const std::size_t filter = file.find("/Filter /FlateDecode ");
    ASSERT_NE(std::string::npos, filter);
    const std::size_t field = file.find("/Length ", filter);
    ASSERT_NE(std::string::npos, field);
    const uLong length = std::stoul(file.substr(field + 8));
    ASSERT_LT(length, samples.size());
    const std::size_t first = file.find("stream\n", field) + 7;
    ASSERT_LE(first + length, file.size());
    std::string decoded(samples.size(), '\0');
    uLongf decodedLength = decoded.size();
    ASSERT_EQ(Z_OK, uncompress(reinterpret_cast<Bytef *>(decoded.data()), &decodedLength,
        reinterpret_cast<const Bytef *>(file.data() + first), length));
    EXPECT_EQ(samples.size(), decodedLength);
    EXPECT_EQ(samples, decoded);
    EXPECT_EQ("\nendstream", file.substr(first + length, 10));
}

TEST(TestPdfWriter, keepsShortStreamsUncompressed)
{
    std::ostringstream data;
    gks::PdfWriter writer(data, true);
    const gks::PdfObject content = writer.reserveObject();

    ASSERT_TRUE(writer.streamObject(content, {}, "q\n"));

    EXPECT_EQ(std::string::npos, data.str().find("/Filter"));
}

TEST_F(TestPdf, compressesARequestedDocument)
{
    ASSERT_NO_FATAL_FAILURE(open("flate:"));
    ASSERT_NO_FATAL_FAILURE(activate());

    for (int index = 0; index < 16; ++index)
    {
        ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.75f}));
    }
    close();

    EXPECT_NE(std::string::npos, capture().find("/Filter /FlateDecode"));
}
#else
TEST_F(TestPdf, reportsAnUnavailableFlateProfile)
{
    const std::string connection = "flate:" + path;

    const Gint result = gopenws(wsId, connection.c_str(), GWSTYPE_PDF);
    opened = result == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, result);
}
#endif
TEST_F(TestPdf, regeneratesAFrameWithoutCreatingAnExtraPage)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_NE(std::string::npos, capture().find("/Type /Pages /Count 1"));
}

TEST_F(TestPdf, discardsAFontUsedOnlyByAnInvisibleSegment)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Gpoint point{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gtext(&point, "Old text"));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetvis(1, GINVISIBLE));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    close();

    EXPECT_EQ(std::string::npos, capture().find("/BaseFont /Courier"));
}

TEST_F(TestPdf, replaysAChangedPaletteWhenRegenerationIsAllowed)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    close();

    const std::string file = capture();
    EXPECT_EQ(std::string::npos, file.find("1 0 0 RG\n"));
    EXPECT_NE(std::string::npos, file.find("0 0 1 RG\n"));
}

TEST_F(TestPdf, keepsCommittedPageColorsWhenRegeneratingTheCurrentPage)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gsetdeferst(wsId, GASAP, GALLOWED));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.75f}, {0.75f, 0.75f}));
    Gcobundl blue{0, 0, 1};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 2, &blue));
    close();

    const std::string file = capture();
    const std::size_t first = file.find("1 0 0 RG\n");
    const std::size_t second = file.find("0 0 1 RG\n");
    ASSERT_NE(std::string::npos, first);
    ASSERT_NE(std::string::npos, second);
    EXPECT_LT(first, second);
    EXPECT_EQ(1, count(file, "1 0 0 RG\n"));
}

TEST_F(TestPdf, writesOneImageAfterRepeatedlyUpdatingTheCurrentPage)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_EQ(GERROR_NONE, gcreateseg(1));
    Grect corners{{0.25f, 0.75f}, {0.75f, 0.25f}};
    Gidim size{2, 1};
    Gint colors[]{2, 4};
    ASSERT_EQ(GERROR_NONE, gcellarray(&corners, &size, colors));
    ASSERT_EQ(GERROR_NONE, gcloseseg());
    ASSERT_EQ(GERROR_NONE, gsetsegpri(1, 0.5f));

    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    ASSERT_EQ(GERROR_NONE, gsetsegpri(1, 0.75f));
    ASSERT_EQ(GERROR_NONE, gupdatews(wsId, GPERFORM));
    close();

    EXPECT_EQ(1, count(capture(), "/Subtype /Image"));
}

TEST_F(TestPdf, assignsObjectNumbersIndependentlyToOpenDocuments)
{
    const std::string otherPath = path + ".second.pdf";
    std::unique_ptr<gks::Workstation> one = gks::openPdf(path.c_str());
    std::unique_ptr<gks::Workstation> two = gks::openPdf(otherPath.c_str());
    ASSERT_TRUE(one);
    ASSERT_TRUE(two);
    const Gtran transform{{0, 1, 0, 1}, {0, 100, 0, 100}};

    one->polyline({{0.25f, 0.25f}, {0.75f, 0.25f}}, transform, GLN_SOLID, 2, 1, nullptr);
    two->polyline({{0.25f, 0.75f}, {0.75f, 0.75f}}, transform, GLN_SOLID, 4, 1, nullptr);
    ASSERT_TRUE(two->close());
    ASSERT_TRUE(one->close());

    std::ifstream input(otherPath, std::ios::binary);
    const std::string second{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    const std::string first = capture();
    EXPECT_NE(std::string::npos, first.find("/Count 1 /Kids [3 0 R ]"));
    EXPECT_NE(std::string::npos, first.find("25 25 m\n75 25 l\n"));
    EXPECT_NE(std::string::npos, second.find("/Count 1 /Kids [3 0 R ]"));
    EXPECT_NE(std::string::npos, second.find("25 75 m\n75 75 l\n"));

    input.close();
    std::filesystem::remove(otherPath);
}
TEST_F(TestPdf, refusesToRewriteAPageAfterAPartialWrite)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(line({0.25f, 0.25f}, {0.75f, 0.25f}));
    outputState.remaining = 35;
    ASSERT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, gclearws(wsId, GCONDITIONALLY));
    const std::string partial = outputState.bytes;
    outputState.remaining = 100000;

    const Gint result = gclearws(wsId, GCONDITIONALLY);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_EQ(partial, outputState.bytes);
}

TEST_F(TestPdf, reportsAnUpdateFlushFailure)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failFlush = true;

    const Gint result = gupdatews(wsId, GPOSTPONE);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, closeResult());
}

TEST_F(TestPdf, releasesTheSinkWhenCrossReferenceWritingFails)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failOnPrefix = "xref\n";

    const Gint result = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
    EXPECT_TRUE(outputState.closed);
    EXPECT_EQ(std::string::npos, outputState.bytes.find("%%EOF"));
}

TEST_F(TestPdf, reportsFailureToCloseTheSink)
{
    ASSERT_NO_FATAL_FAILURE(openWithOutput());
    outputState.failClose = true;

    const Gint result = closeResult();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, result);
}

TEST(TestPdfWriter, checksReferencesBeforeWritingCrossReferences)
{
    std::ostringstream bytes;
    gks::PdfWriter writer(bytes);
    const gks::PdfObject root = writer.reserveObject();
    writer.reserveObject();
    ASSERT_TRUE(writer.object(root, "<< /Type /Catalog >>"));

    ASSERT_FALSE(writer.finish(root));

    EXPECT_EQ(std::string::npos, bytes.str().find("xref\n"));
}
TEST_F(TestPdf, preservesGlyphInkThatOverhangsIntoTheClip)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint point{1.002f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gtext(&point, "_"));
    close();

    EXPECT_NE(std::string::npos, capture().find("(_) Tj\n"));
}
TEST_F(TestPdf, reusesTheActiveFontAcrossTextObjects)
{
    ASSERT_NO_FATAL_FAILURE(open());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(useCourier());
    Gpoint left{0.25f, 0.25f};
    Gpoint right{0.65f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&left, "First"));
    ASSERT_EQ(GERROR_NONE, gtext(&right, "Second"));
    close();

    const std::string file = capture();
    EXPECT_EQ(2, count(file, " Tj\n"));
    EXPECT_EQ(1, count(file, "/F1 1 Tf\n"));
}
} // namespace
