#include <gks/xinput_legacy_motion.h>

#include <gtest/gtest.h>

#include <memory>

namespace
{
class TestXInputLegacyDialMotion : public testing::Test
{
protected:
    const gks::DialBindings bindings{
        {17, {0}, 1, false},
        {17, {5}, 6, false},
        {17, {6}, 7, true},
        {17, {8, gks::DialAxisMode::AbsolutePosition, 0, 200}, 9, false},
    };
};

TEST_F(TestXInputLegacyDialMotion, decodesOnlyTheAxisRangeInAnEvent)
{
    const int values[]{-20, 9, 50};

    const gks::DialReport report = gks::decodeXInputLegacyDials(bindings, 17, 6, 3, values);

    EXPECT_EQ((gks::DialReport{{7, 20}, {9, 0.25, gks::DialMotionKind::NormalizedPosition}}), report);
}

TEST_F(TestXInputLegacyDialMotion, keepsSuccessivePacketsDistinct)
{
    const int first[]{12, 0, 0, 0, 0, -30};
    const int second[]{5, 0, 50};

    const gks::DialReport a = gks::decodeXInputLegacyDials(bindings, 17, 0, 6, first);
    const gks::DialReport b = gks::decodeXInputLegacyDials(bindings, 17, 6, 3, second);

    EXPECT_EQ((gks::DialReport{{1, 12}, {6, -30}}), a);
    EXPECT_EQ((gks::DialReport{{7, -5}, {9, 0.25, gks::DialMotionKind::NormalizedPosition}}), b);
}

TEST_F(TestXInputLegacyDialMotion, rejectsAnOverlongPacket)
{
    const int values[]{1, 2, 3, 4, 5, 6};

    const gks::DialReport report = gks::decodeXInputLegacyDials(bindings, 17, 0, 7, values);

    EXPECT_TRUE(report.empty());
}

TEST_F(TestXInputLegacyDialMotion, ignoresAnUnrelatedDevice)
{
    const int values[]{1, 2, 3};

    const gks::DialReport report = gks::decodeXInputLegacyDials(bindings, 45, 0, 3, values);

    EXPECT_TRUE(report.empty());
}

TEST(TestXInputLegacyDialDevices, releasesAnEarlierDeviceAfterAPartialOpenFailure)
{
    std::vector<int> released;
    const auto release = [&released](const int *device) { released.push_back(*device); };
    using Device = std::unique_ptr<const int, decltype(release)>;
    const int device = 17;

    const std::optional<std::vector<Device>> opened = gks::openLegacyDialDevices(
        std::vector<int>{17, 23}, [&](int source) {
            return Device(source == device ? &device : nullptr, release);
        });

    ASSERT_FALSE(opened);
    EXPECT_EQ(std::vector<int>{17}, released);
}
}
