#include <gks/dial_input.h>

#include <gtest/gtest.h>

#include <optional>
#include <vector>

namespace
{
class TestSingleDial : public testing::TestWithParam<int> {};

TEST_P(TestSingleDial, mapsSignedMotionInPhysicalRowOrder)
{
    const int device = GetParam() / 2 + 1;
    const int delta = GetParam() % 2 == 0 ? -13 : 13;
    std::vector<int> counts(3);
    counts[(device - 1) % 3] = delta;
    const gks::DialReport expected{{device, static_cast<double>(delta)}};

    const std::optional<gks::DialReport> report = gks::decodeDialRow((device - 1) / 3 + 1, counts);

    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(expected, *report);
}

INSTANTIATE_TEST_SUITE_P(EveryDialAndDirection, TestSingleDial, testing::Range(0, 18));

TEST(TestDialRow, preservesMultipleAxesInOneReport)
{
    const gks::DialReport expected{{4, 9}, {6, -12}};

    const std::optional<gks::DialReport> report = gks::decodeDialRow(2, {9, 0, -12});

    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(expected, *report);
}

TEST(TestDialRow, acceptsZeroMotionWithoutChanges)
{
    const std::optional<gks::DialReport> report = gks::decodeDialRow(3, {0, 0, 0});

    ASSERT_TRUE(report.has_value());
    EXPECT_TRUE(report->empty());
}

class TestInvalidDialRow : public testing::TestWithParam<int> {};

TEST_P(TestInvalidDialRow, rejectsUnknownPhysicalRows)
{
    const std::optional<gks::DialReport> report = gks::decodeDialRow(GetParam(), {3, -1, 2});

    EXPECT_FALSE(report.has_value());
}

INSTANTIATE_TEST_SUITE_P(OutsideTheBox, TestInvalidDialRow, testing::Values(-1, 0, 4));

class TestMalformedDialRow : public testing::TestWithParam<std::size_t> {};

TEST_P(TestMalformedDialRow, rejectsTheEntireReport)
{
    const std::vector<int> counts(GetParam(), 4);

    const std::optional<gks::DialReport> report = gks::decodeDialRow(1, counts);

    EXPECT_FALSE(report.has_value());
}

INSTANTIATE_TEST_SUITE_P(WrongAxisCount, TestMalformedDialRow, testing::Values(0, 1, 2, 4));
}
