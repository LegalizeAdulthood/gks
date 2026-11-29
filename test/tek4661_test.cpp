#include <gks/gks.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <algorithm>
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
    void openPlotter(const std::string &connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4661));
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

    std::string captureText() const
    {
        std::ifstream capture(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    }

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4661-" + name + ".txt";
    }

    static constexpr Gint wsId = 41;
    const std::string path = capturePath();
    bool opened = false;
};

TEST_F(TestTek4661Capture, writesTheInitialPenUpRecord)
{
    openPlotter(path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    EXPECT_EQ("# 4661 ADDRESS 3 SCALE FULL,FULL\nREMOTE 34\n", captureText());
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


TEST_F(TestTek4661Capture, recordsTheSelectedCalculatorSetup)
{
    const std::string connection = std::string("address=0:scale=half,full:") + path;
    openPlotter(connection.c_str());

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    EXPECT_EQ("# 4661 ADDRESS 0 SCALE HALF,FULL\nREMOTE 04\n", captureText());
}

class TestTek4661InvalidSetup : public TestTek4661Capture,
    public testing::WithParamInterface<const char *> {};

TEST_P(TestTek4661InvalidSetup, refusesAnInvalidCaptureSetup)
{
    const std::string connection = std::string(GetParam()) + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4661);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

INSTANTIATE_TEST_SUITE_P(Connections, TestTek4661InvalidSetup, testing::Values(
    "address=10:", "address=-1:", "scale=half:", "scale=half,other:", "duplex:"));

} // namespace
