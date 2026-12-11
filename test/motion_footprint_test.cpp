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
namespace
{
class TestMotionOrder : public testing::Test
{
protected:
    static gks::MotionPath mark(Gfloat x, Gfloat y = 0, Gint pen = 0)
    {
        return {{x, y}, {x, y}, {x, x, y, y}, pen};
    }
};

TEST_F(TestMotionOrder, shortensTravelBetweenFixedBoundaryMarks)
{
    const std::vector<gks::MotionPath> marks{mark(0), mark(80), mark(20), mark(100)};

    const std::vector<std::size_t> order = gks::shorterMotionOrder(marks);

    EXPECT_EQ((std::vector<std::size_t>{0, 2, 1, 3}), order);
}

TEST_F(TestMotionOrder, reducesPhysicalPenChangesOnAnEquallyShortRoute)
{
    const std::vector<gks::MotionPath> marks{
        mark(0, 0, 1), mark(3, 4, 2), mark(3, -4, 1), mark(0, 0, 2)};

    const std::vector<std::size_t> order = gks::shorterMotionOrder(marks);

    EXPECT_EQ((std::vector<std::size_t>{0, 2, 1, 3}), order);
}

TEST_F(TestMotionOrder, keepsAnEqualRouteWhenTheInkUsesOnePhysicalPen)
{
    const std::vector<gks::MotionPath> marks{
        mark(0, 0, 1), mark(3, 4, 1), mark(3, -4, 1), mark(0, 0, 1)};

    const std::vector<std::size_t> order = gks::shorterMotionOrder(marks);

    EXPECT_EQ((std::vector<std::size_t>{0, 1, 2, 3}), order);
}

TEST_F(TestMotionOrder, countsBlankedTravelBetweenStrokesInTheSameMark)
{
    const gks::MotionPath previous = mark(0);
    gks::MotionPath first = mark(5);
    first.last = {6, 0};
    first.nonDrawingTravel = 3;
    gks::MotionPath second = mark(12);
    second.last = {13, 0};
    second.nonDrawingTravel = 2;
    const gks::MotionPath following = mark(20);

    const gks::MotionCost cost = gks::motionCost(previous, first, second, following, nullptr);

    EXPECT_DOUBLE_EQ(23, cost.distance);
}

TEST_F(TestMotionOrder, keepsDependentMarksInSourceOrder)
{
    std::vector<gks::MotionPath> marks{mark(0), mark(80), mark(20), mark(100)};
    marks[1].footprint.xmin = 20;

    const std::vector<std::size_t> order = gks::shorterMotionOrder(marks);

    EXPECT_EQ((std::vector<std::size_t>{0, 1, 2, 3}), order);
}
}