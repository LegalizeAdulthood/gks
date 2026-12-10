#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/png_codec.h>
#include <gks/png_workstation.h>

#include <TestGKSOpen.h>
#include <postscript_test_output.h>

#ifdef GKS_HAVE_SVG_PNG
#include <png.h>
#endif

#if defined(GKS_HERSHEY_FONTS)
#include <gks/hershey_fonts.h>

#include <array>
#endif

#include <algorithm>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
class TestPng : public TestGKSOpen
{
protected:
    void TearDown() override
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);
        std::filesystem::remove(nextPath());
        std::filesystem::remove(path + ".gksm");
        TestGKSOpen::TearDown();
    }

    Gint open(const std::string &options = {})
    {
        const std::string connection = options + path;
        const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_PNG);
        opened = status == GERROR_NONE;
        return status;
    }

    Gint close()
    {
        const Gint status = gclosews(wsId);
        opened = false;
        return status;
    }

    std::string nextPath() const
    {
        return path.substr(0, path.size() - 4) + "-2.png";
    }

    static std::string testPath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '_');
        return name + ".png";
    }

    const std::string path = testPath();
    static constexpr Gint wsId = 1;
    bool opened = false;
    bool active = false;

    void activate()
    {
        const Gint status = gactivatews(wsId);
        active = status == GERROR_NONE;
        ASSERT_EQ(GERROR_NONE, status);
    }

    void deactivate()
    {
        ASSERT_EQ(GERROR_NONE, gdeactivatews(wsId));
        active = false;
    }

    static void line(Gpoint from, Gpoint to)
    {
        Gpoint segment[]{from, to};
        ASSERT_EQ(GERROR_NONE, gpolyline(2, segment));
    }
};

TEST_F(TestPng, lookupReflectsEncoderAvailability)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_PNG, &category);

#ifdef GKS_HAVE_SVG_PNG
    EXPECT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
#else
    EXPECT_EQ(GERROR_WSTYPE_DOES_NOT_EXIST, status);
#endif
}

TEST_F(TestPng, openReflectsEncoderAvailability)
{
    const Gint status = open();

#ifdef GKS_HAVE_SVG_PNG
    EXPECT_EQ(GERROR_NONE, status);
#else
    EXPECT_EQ(GERROR_WSTYPE_DOES_NOT_EXIST, status);
#endif
}

#ifdef GKS_HAVE_SVG_PNG
struct Rgb
{
    unsigned char red;
    unsigned char green;
    unsigned char blue;

    bool operator==(const Rgb &other) const
    {
        return red == other.red && green == other.green && blue == other.blue;
    }
};

void PrintTo(const Rgb &color, std::ostream *output)
{
    *output << "RGB(" << static_cast<int>(color.red) << ", "
            << static_cast<int>(color.green) << ", " << static_cast<int>(color.blue) << ")";
}

struct PngImage
{
    Guint width;
    Guint height;
    bool opaqueRgb;
    std::vector<unsigned char> samples;

    Rgb pixel(Guint x, Guint row) const
    {
        const std::size_t offset = (static_cast<std::size_t>(row) * width + x) * 3;
        return {samples.at(offset), samples.at(offset + 1), samples.at(offset + 2)};
    }
};

std::optional<PngImage> readImage(const std::string &path)
{
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, path.c_str()))
    {
        png_image_free(&image);
        return std::nullopt;
    }
    const bool opaqueRgb = image.format == PNG_FORMAT_RGB;
    image.format = PNG_FORMAT_RGB;
    PngImage result{image.width, image.height, opaqueRgb,
        std::vector<unsigned char>(PNG_IMAGE_SIZE(image))};
    const bool decoded = png_image_finish_read(&image, nullptr, result.samples.data(), 0, nullptr) != 0;
    png_image_free(&image);
    return decoded ? std::optional<PngImage>(std::move(result)) : std::nullopt;
}

bool hasPartialCoverage(const PngImage &image)
{
    return std::any_of(image.samples.begin(), image.samples.end(),
        [](unsigned char sample) { return sample > 0 && sample < 255; });
}

bool hasDarkGrayCoverage(const Rgb &pixel)
{
    return pixel.red < 64 && pixel.red == pixel.green && pixel.red == pixel.blue;
}

TEST_F(TestPng, antialiasesAnObliqueStroke)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();

    line({0.125f, 0.25f}, {0.875f, 0.6875f});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_TRUE(hasPartialCoverage(*image));
}

TEST_F(TestPng, resolvesAStrokeColorAtFrameWrite)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    line({0.125f, 0.5f}, {0.875f, 0.5f});
    Gcobundl green{0, 1, 0};

    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 1, &green));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 255, 0}), image->pixel(16, 16));
}

TEST_F(TestPng, advertisesTheDefaultRaster)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_PNG, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(1024, size.raster.x);
    EXPECT_EQ(768, size.raster.y);
}

TEST_F(TestPng, appliesTheRequestedRasterToTheViewport)
{
    ASSERT_EQ(GERROR_NONE, open("size=32x24:"));
    Gwsti transform{};

    const Gint status = ginqwstran(wsId, &transform);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(31, transform.current.v.xmax);
    EXPECT_EQ(23, transform.current.v.ymax);
}

TEST_F(TestPng, writesTheRealizedBackgroundAsOpaqueRgb)
{
    ASSERT_EQ(GERROR_NONE, open("size=3x2:"));
    Gcobundl background{0.25f, 0.5f, 0.75f};
    ASSERT_EQ(GERROR_NONE, gsetcolorrep(wsId, 0, &background));

    const Gint status = close();

    ASSERT_EQ(GERROR_NONE, status);
    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_TRUE(image->opaqueRgb);
    EXPECT_EQ(3u, image->width);
    EXPECT_EQ(2u, image->height);
    for (Guint y = 0; y < image->height; ++y)
    {
        for (Guint x = 0; x < image->width; ++x)
        {
            EXPECT_EQ((Rgb{64, 128, 191}), image->pixel(x, y));
        }
    }
}

TEST_F(TestPng, mapsAStrokeToTopDownRows)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    Glimit viewport{4, 28, 8, 32};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));

    line({0.25f, 0.75f}, {0.75f, 0.75f});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(14, 6));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(14, 26));
}

TEST_F(TestPng, clipsAStrokeToTheWorkstationWindow)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    Glimit viewport{8, 24, 8, 24};
    ASSERT_EQ(GERROR_NONE, gsetwsviewport(wsId, &viewport));
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));

    line({0, 0}, {1, 0});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 24));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(16, 25));
}

TEST_F(TestPng, drawsAThickStroke)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetlinewidth(5));

    line({0.25f, 0.5f}, {0.75f, 0.5f});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 14));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(16, 13));
}

TEST_F(TestPng, leavesGapsInDashedStrokes)
{
    ASSERT_EQ(GERROR_NONE, open("size=65x65:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetlinetype(GLN_DASHED));

    line({0, 0.5f}, {1, 0.5f});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(1, 32));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(9, 32));
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(13, 32));
}

TEST_F(TestPng, drawsTheSharedPlusMarker)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_PLUS));
    Gpoint point{0.5f, 0.5f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(17, 16));
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 17));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(17, 17));
}

TEST_F(TestPng, plotsASingleDot)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetmarkertype(GMK_DOT));
    Gpoint point{0.5f, 0.75f};

    ASSERT_EQ(GERROR_NONE, gpolymarker(1, &point));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 8));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(17, 8));
}

class TestPngFill : public TestPng
{
protected:
    static void box(Gflinter interior)
    {
        ASSERT_EQ(GERROR_NONE, gsetfillstyle(interior));
        Gpoint points[]{{0.25f, 0.25f}, {0.75f, 0.25f}, {0.75f, 0.75f}, {0.25f, 0.75f}};
        ASSERT_EQ(GERROR_NONE, gfillarea(4, points));
    }
};

TEST_F(TestPngFill, fillsASolidArea)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetfillcolorind(2));

    box(GSOLID);
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{255, 0, 0}), image->pixel(16, 16));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(6, 16));
}

class TestPngPolygonCoverage : public TestPng, public testing::WithParamInterface<Gflinter>
{
};

TEST_P(TestPngPolygonCoverage, antialiasesAnObliquePolygonEdge)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    Gint index = 1;
    Gptbundl pattern{{1, 1}, &index};
    Gpoint dimensions{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 1, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&dimensions));
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GetParam()));
    Gpoint points[]{{0.125f, 0.25f}, {0.875f, 0.25f}, {0.625f, 0.8125f}};

    ASSERT_EQ(GERROR_NONE, gfillarea(3, points));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_TRUE(hasPartialCoverage(*image));
}

INSTANTIATE_TEST_SUITE_P(InteriorStyles, TestPngPolygonCoverage, testing::Values(GSOLID, GPATTERN));

TEST_F(TestPngFill, outlinesAHollowArea)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();

    box(GHOLLOW);
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 8));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(16, 16));
}

TEST_F(TestPngFill, leavesGapsBetweenHatchStrokes)
{
    ASSERT_EQ(GERROR_NONE, open("size=257x257:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(-1));

    box(GHATCH);
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_PRED1(hasDarkGrayCoverage, image->pixel(69, 128));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(68, 128));
}

TEST_F(TestPngFill, samplesAnIndexedAreaPattern)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    Gint indices[]{2, 4};
    Gptbundl pattern{{2, 1}, indices};
    Gpoint dimensions{0.25f, 0.125f};
    Gpoint origin{0.25f, 0.25f};
    ASSERT_EQ(GERROR_NONE, gsetpatrep(wsId, 2, 2, &pattern));
    ASSERT_EQ(GERROR_NONE, gsetfillstyleind(2));
    ASSERT_EQ(GERROR_NONE, gsetpatsize(&dimensions));
    ASSERT_EQ(GERROR_NONE, gsetpatrefpt(&origin));

    box(GPATTERN);
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{255, 0, 0}), image->pixel(10, 16));
    EXPECT_EQ((Rgb{0, 0, 255}), image->pixel(12, 16));
    EXPECT_EQ((Rgb{0, 0, 255}), image->pixel(14, 16));
    EXPECT_EQ((Rgb{255, 0, 0}), image->pixel(16, 16));
    EXPECT_EQ((Rgb{255, 0, 0}), image->pixel(18, 16));
}

TEST_F(TestPng, preservesCellRowsAndColumnsWhenClipping)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    Glimit window{0.25f, 1, 0.25f, 1};
    ASSERT_EQ(GERROR_NONE, gsetwswindow(wsId, &window));
    Grect rectangle{{0, 1}, {1, 0}};
    Gidim dimensions{2, 2};
    Gint indices[]{2, 3, 4, 5};

    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, indices));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{255, 0, 0}), image->pixel(4, 10));
    EXPECT_EQ((Rgb{0, 255, 0}), image->pixel(24, 10));
    EXPECT_EQ((Rgb{0, 0, 255}), image->pixel(4, 26));
    EXPECT_EQ((Rgb{0, 255, 255}), image->pixel(24, 26));
}

class TestPngText : public TestPng
{
protected:
    void openForText()
    {
        ASSERT_EQ(GERROR_NONE, open("size=65x65:"));
        activate();
        Gtxfp font{1, GP_STROKE};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.25f));
    }
};

TEST_F(TestPngText, drawsTheSharedStrokeGlyphs)
{
    openForText();
    Gpoint anchor{0.125f, 0.25f};

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "L"));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_GT(std::count(image->samples.begin(), image->samples.end(), 0), 0);
}

TEST_F(TestPngText, reportsTheStrokeTextExtent)
{
    openForText();
    Gpoint anchor{0.125f, 0.25f};
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &anchor, "LL", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_GT(extent.concat.x, extent.corner_1.x);
    EXPECT_GT(extent.corner_4.y, extent.corner_1.y);
}

#if defined(GKS_HERSHEY_FONTS)
class TestPngHershey : public TestPng
{
protected:
    void openSpecimen()
    {
        ASSERT_EQ(GERROR_NONE, open("size=257x257:"));
        activate();
        ASSERT_EQ(GERROR_NONE, gsetcharheight(0.171875f));
    }

    static void selectFace(Gint number)
    {
        Gtxfp font{number, GP_STROKE};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&font));
    }

    void finishSpecimen()
    {
        deactivate();
        ASSERT_EQ(GERROR_NONE, close());
    }
};

TEST_F(TestPngHershey, rendersDistinctFaces)
{
    ASSERT_NO_FATAL_FAILURE(openSpecimen());
    Gpoint first{0.125f, 0.75f};
    Gpoint second{0.125f, 0.25f};
    ASSERT_NO_FATAL_FAILURE(selectFace(GTXF_HERSHEY_FUTURAL));
    ASSERT_EQ(GERROR_NONE, gtext(&first, "Ag AV"));

    ASSERT_NO_FATAL_FAILURE(selectFace(GTXF_HERSHEY_TIMESR));
    ASSERT_EQ(GERROR_NONE, gtext(&second, "Ag AV"));
    ASSERT_NO_FATAL_FAILURE(finishSpecimen());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    const std::size_t band = 128 * image->width * 3;
    const auto middle = image->samples.begin() + band;
    ASSERT_GT(std::count(image->samples.begin(), middle, 0), 0);
    ASSERT_GT(std::count(middle, middle + band, 0), 0);
    EXPECT_FALSE(std::equal(image->samples.begin(), middle, middle));
}

TEST_F(TestPngHershey, drawsWithinTheInquiredExtent)
{
    ASSERT_NO_FATAL_FAILURE(openSpecimen());
    ASSERT_NO_FATAL_FAILURE(selectFace(GTXF_HERSHEY_TIMESR));
    Gpoint anchor{0.125f, 0.25f};
    Gextent extent{};
    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "Ag", &extent));

    ASSERT_EQ(GERROR_NONE, gtext(&anchor, "Ag"));
    ASSERT_NO_FATAL_FAILURE(finishSpecimen());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    unsigned ink = 0;
    for (Guint row = 0; row < image->height; ++row)
    {
        for (Guint x = 0; x < image->width; ++x)
        {
            if (image->pixel(x, row) == Rgb{0, 0, 0})
            {
                ++ink;
                EXPECT_GE(x + 1.0f, extent.corner_1.x * 256);
                EXPECT_LE(x - 1.0f, extent.corner_2.x * 256);
                const Gfloat y = 256.0f - row;
                EXPECT_GE(y + 1, extent.corner_1.y * 256);
                EXPECT_LE(y - 1, extent.corner_4.y * 256);
            }
        }
    }
    EXPECT_GT(ink, 0u);
}

TEST_F(TestPngHershey, advancesByTheHersheyWidthsIncludingSpaces)
{
    ASSERT_NO_FATAL_FAILURE(openSpecimen());
    ASSERT_NO_FATAL_FAILURE(selectFace(GTXF_HERSHEY_FUTURAL));
    Gpoint anchor{0.125f, 0.25f};
    Gextent extent{};

    ASSERT_EQ(GERROR_NONE, ginqtextextent(wsId, &anchor, "A A", &extent));

    // futural has an A advance of 18 and a space advance of 16, in cap units of 21.
    EXPECT_NEAR(anchor.x + 0.171875f * (18 + 16 + 18) / 21, extent.concat.x, 0.00001f);
}

TEST_F(TestPngHershey, advertisesHersheyStrokePrecision)
{
    std::array<Gtxfp, 96> fonts{};
    Gtxfac facility{};
    facility.fp_list = fonts.data();
    Gint count = 0;

    ASSERT_EQ(GERROR_NONE, ginqtextfacil(GWSTYPE_PNG, static_cast<Gint>(fonts.size()),
        &count, &facility));

    EXPECT_TRUE(std::any_of(fonts.begin(), fonts.begin() + facility.fps, [](Gtxfp entry) {
        return entry.font == GTXF_HERSHEY_FUTURAL && entry.prec == GP_STROKE;
    }));
}

#endif

TEST_F(TestPng, rasterizesAClosedGdpThroughTheFillFallback)
{
    ASSERT_EQ(GERROR_NONE, open("size=65x65:"));
    activate();
    ASSERT_EQ(GERROR_NONE, gsetfillstyle(GSOLID));
    Gpoint points[]{{0.5f, 0.5f}, {0.75f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, ggdp(2, points, GGDP_CIRCLE, nullptr));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(32, 32));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(10, 32));
}

TEST_F(TestPng, rasterizesAnOpenGdpThroughTheStrokeFallback)
{
    ASSERT_EQ(GERROR_NONE, open("size=65x65:"));
    activate();
    Gpoint points[]{{0.25f, 0.5f}, {0.5f, 0.75f}, {0.75f, 0.5f}};

    ASSERT_EQ(GERROR_NONE, ggdp(3, points, GGDP_ARC, nullptr));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_PRED1(hasDarkGrayCoverage, image->pixel(32, 16));
    EXPECT_EQ((Rgb{255, 255, 255}), image->pixel(32, 32));
}

TEST_F(TestPng, keepsThePictureOpenDuringUpdate)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    line({0.25f, 0.25f}, {0.75f, 0.25f});

    const Gint status = gupdatews(wsId, GPERFORM);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0u, std::filesystem::file_size(path));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());
    const std::optional<PngImage> image = readImage(path);
    ASSERT_TRUE(image);
    EXPECT_EQ((Rgb{0, 0, 0}), image->pixel(16, 24));
}

TEST_F(TestPng, clearsIntoAFrameAndStartsAFreshPicture)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    line({0.25f, 0.25f}, {0.75f, 0.25f});

    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GCONDITIONALLY));
    line({0.25f, 0.75f}, {0.75f, 0.75f});
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> first = readImage(path);
    const std::optional<PngImage> second = readImage(nextPath());
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    EXPECT_EQ((Rgb{0, 0, 0}), first->pixel(16, 24));
    EXPECT_EQ((Rgb{255, 255, 255}), first->pixel(16, 8));
    EXPECT_EQ((Rgb{255, 255, 255}), second->pixel(16, 24));
    EXPECT_EQ((Rgb{0, 0, 0}), second->pixel(16, 8));
}

class TestEmptyPngClear : public TestPng, public testing::WithParamInterface<Gclrflag>
{
};

TEST_P(TestEmptyPngClear, keepsTheFirstFilePendingOnAnEmptyClear)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));

    const Gint status = gclearws(wsId, GetParam());

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(0u, std::filesystem::file_size(path));
}

INSTANTIATE_TEST_SUITE_P(ClearFlags, TestEmptyPngClear,
    testing::Values(GALWAYS, GCONDITIONALLY));

TEST_F(TestPng, closesWithoutAnExtraEmptyFrameAfterClear)
{
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    activate();
    line({0.25f, 0.25f}, {0.75f, 0.25f});
    ASSERT_EQ(GERROR_NONE, gclearws(wsId, GALWAYS));
    deactivate();

    const Gint status = close();

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(readImage(path));
    EXPECT_FALSE(std::filesystem::exists(nextPath()));
}

class TestPngFailure : public TestPng
{
protected:
    void openWithOutput(gks::PngEncoder encoder = gks::encodePng)
    {
        gks::setWorkstationFactoryForTest([&]([[maybe_unused]] const Gconn *connection)
        {
            return gks::openPngOutput({33, 33},
                std::make_unique<postscript_test::ScriptedOutput>(output),
                [&](unsigned number)
                {
                    requestedFrames.push_back(number);
                    return std::make_unique<postscript_test::ScriptedOutput>(successor);
                }, encoder);
        });
        const Gint status = open();
        gks::setWorkstationFactoryForTest({});
        ASSERT_EQ(GERROR_NONE, status);
        activate();
        line({0.25f, 0.25f}, {0.75f, 0.25f});
    }

    postscript_test::OutputState output;
    postscript_test::OutputState successor;
    std::vector<unsigned> requestedFrames;
};

TEST_F(TestPngFailure, reportsAnEncoderFailure)
{
    const gks::PngEncoder fail = []([[maybe_unused]] Guint width, [[maybe_unused]] Guint height,
        [[maybe_unused]] bool grayscale, [[maybe_unused]] std::string_view samples)
        -> std::optional<std::string> { return std::nullopt; };
    openWithOutput(fail);
    deactivate();

    const Gint status = close();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_TRUE(output.closed);
    EXPECT_TRUE(output.bytes.empty());
}

TEST_F(TestPngFailure, doesNotStartAnotherFrameAfterAPartialWrite)
{
    output.remaining = 5;
    openWithOutput();

    const Gint first = gclearws(wsId, GALWAYS);
    const Gint retry = gclearws(wsId, GALWAYS);
    deactivate();
    const Gint last = close();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, first);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, retry);
    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, last);
    EXPECT_EQ(5u, output.bytes.size());
    EXPECT_TRUE(requestedFrames.empty());
}

TEST_F(TestPngFailure, reportsAFileCloseFailure)
{
    output.failClose = true;
    openWithOutput();
    deactivate();

    const Gint status = close();

    EXPECT_EQ(GERROR_IO_ERROR_WHILE_WRITING_WS, status);
    EXPECT_TRUE(output.closed);
}

TEST_F(TestPng, matchesDirectDrawingAndGksmReplay)
{
    const std::string metafile = path + ".gksm";
    constexpr Gint recorder = 2;
    ASSERT_EQ(GERROR_NONE, open("size=33x33:"));
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_OUTPUT));
    activate();
    ASSERT_EQ(GERROR_NONE, gactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gsetlinecolorind(2));
    line({0.25f, 0.25f}, {0.75f, 0.75f});
    Grect rectangle{{0.125f, 0.75f}, {0.375f, 0.375f}};
    Gidim dimensions{1, 2};
    Gint indices[]{4, 5};
    ASSERT_EQ(GERROR_NONE, gcellarray(&rectangle, &dimensions, indices));
    ASSERT_EQ(GERROR_NONE, gdeactivatews(recorder));
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));
    deactivate();
    ASSERT_EQ(GERROR_NONE, close());

    const std::string replay = "size=33x33:" + nextPath();
    const Gint pngStatus = gopenws(wsId, replay.c_str(), GWSTYPE_PNG);
    opened = pngStatus == GERROR_NONE;
    ASSERT_EQ(GERROR_NONE, pngStatus);
    ASSERT_EQ(GERROR_NONE, gopenws(recorder, metafile.c_str(), GWSTYPE_GKSM_INPUT));
    activate();
    Ggksmit item{};
    ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
    while (item.type != 0)
    {
        std::vector<Gchar> payload(item.length);
        ASSERT_EQ(GERROR_NONE, greadgksm(recorder, item.length, payload.data()));
        ASSERT_EQ(GERROR_NONE, ginterpret(&item, payload.data()));
        ASSERT_EQ(GERROR_NONE, ggetgksm(recorder, &item));
    }
    deactivate();
    ASSERT_EQ(GERROR_NONE, gclosews(recorder));
    ASSERT_EQ(GERROR_NONE, close());

    const std::optional<PngImage> direct = readImage(path);
    const std::optional<PngImage> played = readImage(nextPath());
    ASSERT_TRUE(direct);
    ASSERT_TRUE(played);
    ASSERT_EQ(direct->width, played->width);
    ASSERT_EQ(direct->height, played->height);
    for (Guint y = 0; y < direct->height; ++y)
    {
        for (Guint x = 0; x < direct->width; ++x)
        {
            ASSERT_EQ(direct->pixel(x, y), played->pixel(x, y)) << "Pixel (" << x << ", " << y << ")";
        }
    }
}

class TestInvalidPngSize : public TestPng, public testing::WithParamInterface<std::string>
{
};

TEST_P(TestInvalidPngSize, rejectsUnsupportedDimensions)
{
    const std::string options = "size=" + GetParam() + ":";

    const Gint status = open(options);

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

INSTANTIATE_TEST_SUITE_P(InvalidSizes, TestInvalidPngSize,
    testing::Values("0x8", "8x0", "2147483648x8", "8x2147483648", "16384x16384", "8", "8x4junk"));
#endif
}
