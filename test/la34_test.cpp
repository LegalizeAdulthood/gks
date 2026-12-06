#include <gks/gks.h>
#include <gks/gkserror.h>
#include <gks/la34.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <string>

namespace
{
class TestLa34 : public TestGKSOpen
{
protected:
    void SetUp() override
    {
        TestGKSOpen::SetUp();
        const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
        path = std::string(test->test_suite_name()) + "-" + test->name() + ".bin";
        std::replace(path.begin(), path.end(), '/', '-');
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::filesystem::remove(path);

        TestGKSOpen::TearDown();
    }

    Gint open()
    {
        const Gint status = gopenws(wsId, path.c_str(), GWSTYPE_LA34);
        opened = status == GERROR_NONE;
        return status;
    }

    static constexpr Gint wsId = 17;
    std::string path;
    bool opened = false;
};

TEST_F(TestLa34, registersAsOutputOnly)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_LA34, &category);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestLa34, reportsThePrintableBoundsAtTheDocumentedPitch)
{
    Gdspsize size{};

    const Gint status = ginqdisplaysize(GWSTYPE_LA34, &size);

    ASSERT_EQ(GERROR_NONE, status);
    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.2032f, size.device.x);
    EXPECT_FLOAT_EQ(0.2794f, size.device.y);
    EXPECT_EQ(1056, size.raster.x);
    EXPECT_EQ(792, size.raster.y);
}

TEST_F(TestLa34, opensAnOutputCapture)
{
    const Gint status = open();

    EXPECT_EQ(GERROR_NONE, status);
}

TEST(TestLa34Connection, rejectsAMissingOutputPath)
{
    const std::unique_ptr<gks::Workstation> printer = gks::openLa34(nullptr);

    EXPECT_FALSE(printer);
}

TEST(TestLa34Graphics, packsTopAndBottomDotsWithABlankColumn)
{
    std::string ink(18, '\0');
    ink[0] = 1;
    ink[17] = 1;

    const std::optional<std::string> band = gks::encodeLa34Band(3, 6, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q@?_\x1b\\", *band);
}

TEST(TestLa34Graphics, compressesRepeatedColumns)
{
    const std::string ink(12, 1);

    const std::optional<std::string> band = gks::encodeLa34Band(12, 1, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q!12@\x1b\\", *band);
}

TEST(TestLa34Graphics, boundsRepeatCountsForLongRuns)
{
    const std::string ink(260, '\0');

    const std::optional<std::string> band = gks::encodeLa34Band(260, 1, ink);

    ASSERT_TRUE(band);
    EXPECT_EQ("\x1bP1q!255?!5?\x1b\\", *band);
}

TEST(TestLa34Graphics, rejectsIncompleteBands)
{
    EXPECT_FALSE(gks::encodeLa34Band(3, 2, "12345"));
}

TEST(TestLa34Pages, advancesOverBlankBandsAndEjectsAfterGraphics)
{
    std::string ink(13, '\0');
    ink[0] = 1;
    ink[12] = 1;

    const std::optional<std::string> page = gks::encodeLa34Page({1, 13}, ink);

    ASSERT_TRUE(page);
    EXPECT_EQ("\r\x1bP1q@-?-@$\x1b\\\f", *page);
}

TEST(TestLa34Pages, establishesTheCarriageOriginOnTheNextPicture)
{
    const std::optional<std::string> page = gks::encodeLa34Page({1, 1}, "1");

    ASSERT_TRUE(page);
    EXPECT_EQ("\r\x1bP1q@$\x1b\\\f\r\x1bP1q@$\x1b\\\f", *page + *page);
}

TEST(TestLa34Pages, rejectsPagesOutsideThePrintableArea)
{
    const Gipoint size{1, gks::la34Dots.y + 1};
    const std::string ink(size.y, '\0');

    EXPECT_FALSE(gks::encodeLa34Page(size, ink));
}
}
