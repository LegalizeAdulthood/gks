#include <gks/xinput_dial_mapping.h>

#include <gtest/gtest.h>

#include <limits>

namespace
{
using gks::DialAxis;
using gks::DialAxisMode;
using gks::DialDevice;

class TestXInputDialMapping : public testing::Test
{
protected:
    std::vector<DialDevice> devices{
        {1, true, {{0}, {1}}},
        {2, true, {{0}, {1}, {2, DialAxisMode::AbsolutePosition, 0, 1023}}},
        {40, true, {{30}, {0}, {2}, {3}, {7}, {9}, {13}, {17}, {19}}},
        {12, true, {{1}, {3}, {7}}},
        {16, true, {{0}, {1}, {2}}},
        {23, true, {{2}, {8}, {10, DialAxisMode::AbsolutePosition, -50, 50}}},
    };
};

TEST_F(TestXInputDialMapping, ordersSparseAxesByAxisNumber)
{
    const std::vector<int> ids{40};

    const std::optional<gks::DialBindings> bindings = gks::mapXInputDials(ids, devices);

    ASSERT_TRUE(bindings);
    ASSERT_EQ(9u, bindings->size());
    EXPECT_EQ(0, (*bindings)[0].axis.number);
    EXPECT_EQ(30, (*bindings)[8].axis.number);
    EXPECT_EQ(9, (*bindings)[8].valuator);
}

TEST_F(TestXInputDialMapping, followsTheConfiguredRowOrder)
{
    const std::vector<int> ids{23, 12, 16};

    const std::optional<gks::DialBindings> bindings = gks::mapXInputDials(ids, devices);

    ASSERT_TRUE(bindings);
    ASSERT_EQ(9u, bindings->size());
    EXPECT_EQ(23, (*bindings)[0].source);
    EXPECT_EQ(12, (*bindings)[3].source);
    EXPECT_EQ(16, (*bindings)[6].source);
}

TEST_F(TestXInputDialMapping, keepsAnIntentionalGapInTheRowLayout)
{
    const std::vector<int> ids{23, 0, 16};

    const std::optional<gks::DialBindings> bindings = gks::mapXInputDials(ids, devices);

    ASSERT_TRUE(bindings);
    ASSERT_EQ(6u, bindings->size());
    EXPECT_EQ(7, (*bindings)[3].valuator);
}

TEST_F(TestXInputDialMapping, leavesAReusedDeviceIdUnbound)
{
    std::vector<int> ids{-12, 16, 23};
    ASSERT_TRUE(gks::retireXInputDialSource(ids, 12));

    const std::optional<gks::DialBindings> bindings = gks::mapXInputDials(ids, devices);

    ASSERT_TRUE(bindings);
    ASSERT_EQ(6u, bindings->size());
    EXPECT_EQ(4, bindings->front().valuator);
    EXPECT_EQ(16, bindings->front().source);
}

TEST_F(TestXInputDialMapping, rejectsAnOrdinaryPointerAsANineAxisDevice)
{
    const std::vector<int> ids{1};

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsAnUnavailableDevice)
{
    const std::vector<int> ids{23, 12, 16};
    devices.back().available = false;

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsDuplicateBindings)
{
    const std::vector<int> ids{12, 12, 23};

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsDuplicateAxes)
{
    const std::vector<int> ids{23, 12, 16};
    devices.back().axes[1].number = devices.back().axes[0].number;

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsMissingAxes)
{
    const std::vector<int> ids{23, 12, 16};
    devices.back().axes.pop_back();

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsAnUnknownAxisMode)
{
    const std::vector<int> ids{23, 12, 16};
    devices.back().axes.back().mode = DialAxisMode::Unsupported;

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsAnEmptyAbsoluteRange)
{
    const std::vector<int> ids{23, 12, 16};
    DialAxis &axis = devices.back().axes.back();
    axis.maximum = axis.minimum;

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}

TEST_F(TestXInputDialMapping, rejectsANonfiniteAbsoluteRange)
{
    const std::vector<int> ids{23, 12, 16};
    devices.back().axes.back().maximum = std::numeric_limits<double>::infinity();

    EXPECT_FALSE(gks::mapXInputDials(ids, devices));
}
}
