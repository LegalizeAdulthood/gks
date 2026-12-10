#include <gks/outline_font.h>
#include <gks/outline_fonts.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <gtest/gtest.h>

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
