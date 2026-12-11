#include <gks/segment_motion.h>

#include <gtest/gtest.h>

TEST(TestMotionFootprint, treatsTouchingStrokesAsDependent)
{
    const std::vector<Gpoint> lower{{0, 0}, {12, 0}};
    const std::vector<Gpoint> upper{{0, 4}, {12, 4}};
    const std::optional<Glimit> lowerInk = gks::motionStrokeFootprint(lower, 2);
    const std::optional<Glimit> upperInk = gks::motionStrokeFootprint(upper, 2);
    ASSERT_TRUE(lowerInk);
    ASSERT_TRUE(upperInk);

    const bool independent = gks::motionFootprintsAreDisjoint(*lowerInk, *upperInk);

    EXPECT_FALSE(independent);
}

TEST(TestMotionFootprint, includesAnUnroundedEndpointAndItsCap)
{
    const std::vector<Gpoint> points{{2.25f, 3}, {4.5f, 6}};

    const std::optional<Glimit> bounds = gks::motionStrokeFootprint(points, 1.5f);

    ASSERT_TRUE(bounds);
    EXPECT_FLOAT_EQ(0.75f, bounds->xmin);
    EXPECT_FLOAT_EQ(6.0f, bounds->xmax);
    EXPECT_FLOAT_EQ(1.5f, bounds->ymin);
    EXPECT_FLOAT_EQ(7.5f, bounds->ymax);
}

TEST(TestMotionFootprint, checksTheMarkerGlyphInsteadOfItsCenter)
{
    const std::vector<Gpoint> line{{0, 4}, {12, 4}};
    const std::optional<Glimit> stroke = gks::motionStrokeFootprint(line, 1);
    ASSERT_TRUE(stroke);

    const std::optional<Glimit> glyph = gks::motionMarkerFootprint({6, 0}, 3, 1);

    ASSERT_TRUE(glyph);
    EXPECT_FALSE(gks::motionFootprintsAreDisjoint(*stroke, *glyph));
}