#include <gks/xinput_dial_motion.h>

#include <gtest/gtest.h>

#include <array>
#include <limits>

namespace
{
using gks::DialAxisMode;
using gks::DialMotion;
using gks::DialMotionKind;

class TestXInputRawDialMotion : public testing::Test
{
protected:
    const gks::DialBindings bindings{
        {12, {1}, 2, false},
        {12, {9, DialAxisMode::AbsolutePosition, -10, 10}, 5, true},
        {12, {15}, 8, true},
    };
    const std::array<unsigned char, 2> mask{0b00000110, 0b10000010};
    std::array<double, 4> values{0.25, 1000, -5, 1.5};
};

TEST_F(TestXInputRawDialMotion, preservesPackedOrderAcrossSparseBitsAndRows)
{
    const gks::DialReport report = gks::decodeXInputRawDials(bindings, 12, mask.data(), mask.size(), values.data());

    EXPECT_EQ((gks::DialReport{{2, 0.25}, {5, 0.75, DialMotionKind::NormalizedPosition}, {8, -1.5}}), report);
}

TEST_F(TestXInputRawDialMotion, ignoresAnUnrelatedSource)
{
    const gks::DialReport report = gks::decodeXInputRawDials(bindings, 34, mask.data(), mask.size(), values.data());

    EXPECT_TRUE(report.empty());
}

TEST_F(TestXInputRawDialMotion, rejectsANonfiniteReadingAsAUnit)
{
    values[3] = std::numeric_limits<double>::infinity();

    const gks::DialReport report = gks::decodeXInputRawDials(bindings, 12, mask.data(), mask.size(), values.data());

    EXPECT_TRUE(report.empty());
}

TEST_F(TestXInputRawDialMotion, keepsANormalizedZeroAbsoluteReading)
{
    values[2] = 10;

    const gks::DialReport report = gks::decodeXInputRawDials(bindings, 12, mask.data(), mask.size(), values.data());

    ASSERT_EQ(3u, report.size());
    EXPECT_EQ((DialMotion{5, 0, DialMotionKind::NormalizedPosition}), report[1]);
}

TEST(TestXInputRawSource, matchesTheSelectedDeviceOnXI20)
{
    const int source = gks::rawDialSource(0, 12, 0);

    EXPECT_EQ(12, source);
}

TEST(TestXInputRawSource, matchesTheOriginalSourceOnXI21)
{
    const int source = gks::rawDialSource(1, 12, 12);

    EXPECT_EQ(12, source);
}

TEST(TestXInputRawSource, dropsTheCopyDeliveredForTheMasterDevice)
{
    const int source = gks::rawDialSource(1, 2, 12);

    EXPECT_EQ(0, source);
}
}
