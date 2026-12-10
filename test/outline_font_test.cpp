#include <gks/outline_font.h>
#include <gks/outline_fonts.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>

#if defined(GKS_HAVE_SVG_PNG)
#include <png.h>
#endif

#if defined(GKS_OUTLINE_FONTS)

#include <filesystem>

namespace
{
const std::filesystem::path dataDir(GKS_OUTLINE_FIXTURES);

class TestOutlineLoader : public testing::TestWithParam<int> {};

TEST_P(TestOutlineLoader, opensTheRequestedCollectionFace)
{
    const int index = GetParam();
    const std::string family = index == 0 ? "GKS Fixture" : "GKS Heavy Fixture";

    const std::unique_ptr<gks::OutlineFace> loaded = gks::loadOutlineFace(dataDir / "outline_fixture.ttc", index);

    ASSERT_TRUE(loaded);
    EXPECT_EQ(family, loaded->familyName());
}

INSTANTIATE_TEST_SUITE_P(Collection, TestOutlineLoader, testing::Values(0, 1));

TEST(TestOutlineFont, rejectsAnOutOfRangeFaceIndex)
{
    const std::filesystem::path path = dataDir / "outline_fixture.ttc";

    const std::unique_ptr<gks::OutlineFace> loaded = gks::loadOutlineFace(path, 2);

    EXPECT_FALSE(loaded);
}

TEST(TestOutlineFont, rejectsAnInvalidFile)
{
    const std::filesystem::path path = dataDir / "invalid_outline.txt";

    const std::unique_ptr<gks::OutlineFace> loaded = gks::loadOutlineFace(path, 0);

    EXPECT_FALSE(loaded);
}

TEST(TestOutlineFont, rejectsABitmapOnlyFace)
{
    const std::filesystem::path path = dataDir / "bitmap_fixture.bdf";

    const std::unique_ptr<gks::OutlineFace> loaded = gks::loadOutlineFace(path, 0);

    EXPECT_FALSE(loaded);
}
}

#endif

namespace
{
class TestOutlineEscape : public TestGKSOpen
{
protected:
    static std::string fixturePath()
    {
        return (std::filesystem::path(GKS_OUTLINE_FIXTURES) / "outline_fixture.ttc").u8string();
    }

    static Gint registerFixture(Gint index = 0)
    {
        const std::string path = fixturePath();
        const Goutlinefontload request{path.c_str(), index};
        Gint font = 0;
        EXPECT_EQ(GERROR_NONE, load(request, font));
        return font;
    }

    static Gint load(const Goutlinefontload &request, Gint &font, Gint *size = nullptr,
        Gint capacity = sizeof(Gint))
    {
        Gescin in{};
        in.workstation = {0, &request, sizeof(request)};
        Gescout out{};
        out.extension = &font;
        return gescape(GESC_LOAD_OUTLINE_FONT, &in, capacity, &out, size);
    }
};

#if defined(GKS_OUTLINE_FONTS)

TEST_F(TestOutlineEscape, returnsTheFontIdInTheCallerRecord)
{
    const std::string path = fixturePath();
    const Goutlinefontload request{path.c_str(), 0};
    Gint font = 0;
    Gint size = 0;

    const Gint status = load(request, font, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(sizeof(font), size);
    ASSERT_TRUE(gks::findOutlineFont(font));
    EXPECT_EQ("GKS Fixture", gks::findOutlineFont(font)->familyName());
}

TEST_F(TestOutlineEscape, rejectsAnUndersizedResult)
{
    const std::string path = fixturePath();
    const Goutlinefontload request{path.c_str(), 0};
    Gint font = 0;

    const Gint status = load(request, font, nullptr, sizeof(Gint) - 1);

    EXPECT_EQ(GERROR_INVALID_ESCAPE_DATA, status);
    EXPECT_EQ(0, font);
}

TEST_F(TestOutlineEscape, rejectsAnUnavailableFace)
{
    const std::string path = fixturePath();
    const Goutlinefontload request{path.c_str(), 2};
    Gint font = 0;

    const Gint status = load(request, font);

    EXPECT_EQ(GERROR_INVALID_INPUT_DATA, status);
}

TEST_F(TestOutlineEscape, releasesSessionFontsWhenGksCloses)
{
    const std::string path = fixturePath();
    const Goutlinefontload request{path.c_str(), 0};
    Gint font = 0;
    ASSERT_EQ(GERROR_NONE, load(request, font));
    ASSERT_TRUE(gks::findOutlineFont(font));

    ASSERT_EQ(GERROR_NONE, gclosegks());
    ASSERT_EQ(GERROR_NONE, gopengks(stderr, 0));

    EXPECT_FALSE(gks::findOutlineFont(font));
}

TEST_F(TestOutlineEscape, listsSessionFontsInStrokeFacilities)
{
    const Gint font = registerFixture();
    std::array<Gtxfp, 100> fonts{};
    Gtxfac facilities{};
    facilities.fp_list = fonts.data();
    Gint count = 0;

    const Gint status = ginqtextfacil(GWSTYPE_SVG, static_cast<Gint>(fonts.size()), &count, &facilities);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_TRUE(std::any_of(fonts.begin(), fonts.begin() + facilities.fps,
        [font](const Gtxfp &entry) { return entry.font == font && entry.prec == GP_STROKE; }));
}

TEST_F(TestOutlineEscape, selectsASessionFontAtStrokePrecision)
{
    Gtxfp selected{registerFixture(), GP_STROKE};

    const Gint status = gsettextfontprec(&selected);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutlineEscape, refusesToSelectASessionFontAtStringPrecision)
{
    Gtxfp selected{registerFixture(), GP_STRING};

    const Gint status = gsettextfontprec(&selected);

    EXPECT_EQ(GERROR_FONT_PREC_NOT_SUPPORTED, status);
}

TEST_F(TestOutlineEscape, mapsLatin1BytesThroughTheUnicodeCharmap)
{
    const gks::OutlineFace &face = *gks::findOutlineFont(registerFixture());

    const Guint glyph = face.glyphIndex(0xe9);

    EXPECT_EQ(7u, glyph);
}

TEST_F(TestOutlineEscape, selectsTheMissingGlyphForUnmappedBytes)
{
    const gks::OutlineFace &face = *gks::findOutlineFont(registerFixture());

    const Guint glyph = face.glyphIndex(0xff);

    EXPECT_EQ(0u, glyph);
}

class TestOutlineDrawing : public TestOutlineEscape
{
protected:
    void SetUp() override
    {
        TestOutlineEscape::SetUp();
        path = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(path.begin(), path.end(), '/', '_');
        path += ".outline";
    }

    void TearDown() override
    {
        closeOutput();
        std::filesystem::remove(path);
        TestOutlineEscape::TearDown();
    }

    void openOutput(Gwstype type = GWSTYPE_SVG, const std::string &prefix = {})
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, (prefix + path).c_str(), type));
        opened = true;
    }

    void closeOutput()
    {
        if (active)
        {
            EXPECT_EQ(GERROR_NONE, gdeactivatews(wsId));
            active = false;
        }
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
            opened = false;
        }
    }

    void activate()
    {
        ASSERT_EQ(GERROR_NONE, gactivatews(wsId));
        active = true;
    }

    void selectFace(Gint index, Gfloat height)
    {
        Gtxfp selected{registerFixture(index), GP_STROKE};
        ASSERT_EQ(GERROR_NONE, gsettextfontprec(&selected));
        ASSERT_EQ(GERROR_NONE, gsetcharheight(height));
    }

    std::string contents() const
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    static constexpr Gint wsId = 32;
    std::string path;
    bool opened = false;
    bool active = false;
};

TEST_F(TestOutlineDrawing, acceptsARegisteredOutlineFontInATextBundle)
{
    ASSERT_NO_FATAL_FAILURE(openOutput());
    const Gtxbundl request{{registerFixture(), GP_STROKE}, 1, 0, 1};

    const Gint status = gsettextrep(wsId, 9, &request);

    EXPECT_EQ(GERROR_NONE, status);
}

TEST_F(TestOutlineDrawing, usesOutlineAdvancesIncludingSpaces)
{
    ASSERT_NO_FATAL_FAILURE(openOutput());
    Gtxfp selected{registerFixture(), GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&selected));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.14f));
    Gpoint at{0.2f, 0.3f};
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &at, "A A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(0.5f, extent.concat.x, 0.000001f);
}

TEST_F(TestOutlineDrawing, includesOutlineInkOverhangingBothSides)
{
    ASSERT_NO_FATAL_FAILURE(openOutput());
    Gtxfp selected{registerFixture(), GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&selected));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.14f));
    Gpoint at{0.2f, 0.3f};
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &at, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(0.19f, extent.corner_1.x, 0.000001f);
    EXPECT_NEAR(0.334f, extent.corner_2.x, 0.000001f);
}

TEST_F(TestOutlineDrawing, rotatesOutlineAdvancesWithTheCharacterUpVector)
{
    ASSERT_NO_FATAL_FAILURE(openOutput());
    Gtxfp selected{registerFixture(), GP_STROKE};
    ASSERT_EQ(GERROR_NONE, gsettextfontprec(&selected));
    ASSERT_EQ(GERROR_NONE, gsetcharheight(0.14f));
    Gpoint up{1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    Gpoint at{0.4f, 0.4f};
    Gextent extent{};

    const Gint status = ginqtextextent(wsId, &at, "A", &extent);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_NEAR(0.4f, extent.concat.x, 0.000001f);
    EXPECT_NEAR(0.28f, extent.concat.y, 0.000001f);
}

TEST_F(TestOutlineDrawing, retainsScalableCurvesInSvg)
{
    ASSERT_NO_FATAL_FAILURE(openOutput());
    ASSERT_NO_FATAL_FAILURE(activate());
    ASSERT_NO_FATAL_FAILURE(selectFace(0, 0.35f));
    Gpoint at{0.2f, 0.3f};

    ASSERT_EQ(GERROR_NONE, gtext(&at, "O"));
    closeOutput();

    const std::string svg = contents();
    EXPECT_NE(std::string::npos, svg.find(" C")) << svg;
}

#if defined(GKS_HAVE_SVG_PNG)

class TestOutlinePng : public TestOutlineDrawing
{
protected:
    void draw(const char *text, Gpoint at, Gint face = 0)
    {
        ASSERT_NO_FATAL_FAILURE(openOutput(GWSTYPE_PNG, "size=201x201:"));
        ASSERT_NO_FATAL_FAILURE(activate());
        ASSERT_NO_FATAL_FAILURE(selectFace(face, 0.35f));
        ASSERT_EQ(GERROR_NONE, gtext(&at, text));
        closeOutput();
    }

    void readPixels()
    {
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        ASSERT_TRUE(png_image_begin_read_from_file(&image, path.c_str())) << image.message;
        image.format = PNG_FORMAT_RGB;
        samples.resize(PNG_IMAGE_SIZE(image));
        const bool read = png_image_finish_read(&image, nullptr, samples.data(), 0, nullptr) != 0;
        png_image_free(&image);
        ASSERT_TRUE(read);
        ASSERT_EQ(201u * 201 * 3, samples.size());
    }

    unsigned pixel(unsigned x, unsigned y) const
    {
        const std::size_t first = (201 * (200 - y) + x) * 3;
        return (static_cast<unsigned>(samples[first]) << 16)
            | (static_cast<unsigned>(samples[first + 1]) << 8) | samples[first + 2];
    }

    std::vector<unsigned char> samples;
};

TEST_F(TestOutlinePng, keepsTheCounterOfAFilledOutlineOpen)
{
    const Gpoint at{0.2f, 0.3f};

    ASSERT_NO_FATAL_FAILURE(draw("O", at));
    ASSERT_NO_FATAL_FAILURE(readPixels());

    EXPECT_EQ(0xffffffu, pixel(70, 95));
    EXPECT_EQ(0u, pixel(44, 95));
}

TEST_F(TestOutlinePng, drawsTheDescenderBelowTheBaseline)
{
    const Gpoint at{0.2f, 0.3f};

    ASSERT_NO_FATAL_FAILURE(draw("g", at));
    ASSERT_NO_FATAL_FAILURE(readPixels());

    EXPECT_EQ(0u, pixel(76, 46));
}

TEST_F(TestOutlinePng, fillsTheHeavierFaceAroundItsSmallerCounter)
{
    const Gpoint at{0.2f, 0.3f};

    ASSERT_NO_FATAL_FAILURE(draw("O", at, 1));
    ASSERT_NO_FATAL_FAILURE(readPixels());

    EXPECT_EQ(0u, pixel(53, 95));
}

TEST_F(TestOutlinePng, turnsOutlinedGlyphsWithTheTextBasis)
{
    Gpoint up{1, 0};
    ASSERT_EQ(GERROR_NONE, gsetcharup(&up));
    const Gpoint at{0.2f, 0.8f};

    ASSERT_NO_FATAL_FAILURE(draw("O", at));
    ASSERT_NO_FATAL_FAILURE(readPixels());

    EXPECT_EQ(0u, pixel(75, 156));
}

#endif

#else

TEST_F(TestOutlineEscape, reportsUnavailableBuildSupport)
{
    const std::string path = fixturePath();
    const Goutlinefontload request{path.c_str(), 0};
    Gint font = 0;

    const Gint status = load(request, font);

    EXPECT_EQ(GERROR_ESCAPE_NOT_SUPPORTED, status);
}

#endif
}
