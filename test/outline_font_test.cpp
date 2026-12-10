#include <gks/outline_font.h>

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
