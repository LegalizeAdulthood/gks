#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
class TestTek4661Type : public TestGKSOpen {};

TEST_F(TestTek4661Type, registersAsAnOutputWorkstation)
{
    Gwscat category{};

    ASSERT_EQ(GERROR_NONE, ginqwscategory(GWSTYPE_TEK4661, &category));

    EXPECT_EQ(GOUTPUT, category);
}

TEST_F(TestTek4661Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4661, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4661Capture : public TestGKSOpen
{
protected:
    void openPlotter(const char *connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection, GWSTYPE_TEK4661));
        opened = true;
    }

    void TearDown() override
    {
        if (opened)
        {
            EXPECT_EQ(GERROR_NONE, gclosews(wsId));
        }
        std::error_code error;
        std::filesystem::remove(path, error);
        TestGKSOpen::TearDown();
    }

    static constexpr Gint wsId = 41;
    static constexpr char path[] = "tek4661-capture.txt";
    bool opened = false;
};

TEST_F(TestTek4661Capture, writesTheInitialPenUpRecord)
{
    openPlotter(path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_EQ("REMOTE 34\n", output);
}

TEST_F(TestTek4661Type, reportsTheDrawingAreaInMeters)
{
    Gdspsize size{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4661, &size));

    EXPECT_EQ(GDC_METERS, size.units);
    EXPECT_FLOAT_EQ(0.381f, size.device.x);
    EXPECT_FLOAT_EQ(0.254f, size.device.y);
}

TEST_F(TestTek4661Capture, opensWithInclusiveXYEndpoints)
{
    openPlotter(path);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(0, transform.current.v.xmin);
    EXPECT_FLOAT_EQ(0, transform.current.v.ymin);
    EXPECT_FLOAT_EQ(3000, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(2000, transform.current.v.ymax);
}

class TestTek4661Viewport : public TestTek4661Capture,
    public testing::WithParamInterface<bool> {};

TEST_P(TestTek4661Viewport, rejectsCoordinatesOutsideTheDrawingArea)
{
    openPlotter(path);
    Glimit viewport = GetParam() ? Glimit{0, 3001, 0, 2001} : Glimit{-1, 3000, -1, 2000};

    const Gint status = gsetwsviewport(wsId, &viewport);

    EXPECT_EQ(GERROR_WS_VIEWPORT_NOT_IN_DISPLAY, status);
}

INSTANTIATE_TEST_SUITE_P(Corners, TestTek4661Viewport, testing::Bool());

} // namespace
