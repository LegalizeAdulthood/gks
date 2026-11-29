#include <gks/gks.h>
#include <gks/tek_coordinates.h>
#include <gks/gkserror.h>

#include <TestGKSOpen.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
class TestTek4662Type : public TestGKSOpen {};

TEST_F(TestTek4662Type, registersAsAVectorWorkstation)
{
    Gwsclass classification{};

    ASSERT_EQ(GERROR_NONE, ginqwsclass(GWSTYPE_TEK4662, &classification));

    EXPECT_EQ(GVECTOR, classification);
}

class TestTek4662Capture : public TestGKSOpen
{
protected:
    void openPlotter(const std::string &connection)
    {
        ASSERT_EQ(GERROR_NONE, gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662));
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

    static std::string capturePath()
    {
        std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
        std::replace(name.begin(), name.end(), '/', '-');
        return "tek4662-" + name + ".plt";
    }

    static constexpr Gint wsId = 41;
    const std::string path = capturePath();
    bool opened = false;
};

TEST_F(TestTek4662Capture, recordsAddressedPlotterOn)
{
    openPlotter("address=C:" + path);

    ASSERT_EQ(GERROR_NONE, gclosews(wsId));
    opened = false;

    std::ifstream capture(path, std::ios::binary);
    const std::string output{std::istreambuf_iterator<char>(capture), std::istreambuf_iterator<char>()};
    EXPECT_EQ("\x1b" "CE", output.substr(0, 3));
}

TEST_F(TestTek4662Capture, rejectsAnInvalidPlotterAddress)
{
    const std::string connection = "address=Z:" + path;

    const Gint status = gopenws(wsId, connection.c_str(), GWSTYPE_TEK4662);
    opened = status == GERROR_NONE;

    EXPECT_EQ(GERROR_WS_CANT_OPEN, status);
}

TEST_F(TestTek4662Type, reportsThePhysicalPageInMeters)
{
    Gdspsize dimensions{};

    ASSERT_EQ(GERROR_NONE, ginqdisplaysize(GWSTYPE_TEK4662, &dimensions));

    EXPECT_EQ(GDC_METERS, dimensions.units);
    EXPECT_FLOAT_EQ(0.381f, dimensions.device.x);
    EXPECT_FLOAT_EQ(0.254f, dimensions.device.y);
}

TEST_F(TestTek4662Capture, opensWithInclusiveSerialEndpoints)
{
    openPlotter(path);
    Gwsti transform{};

    ASSERT_EQ(GERROR_NONE, ginqwstran(wsId, &transform));

    EXPECT_FLOAT_EQ(4095, transform.current.v.xmax);
    EXPECT_FLOAT_EQ(2730, transform.current.v.ymax);
}


TEST(TestTek4662Coordinates, packsLowBitsIntoTheExtraByte)
{
    std::string bytes;

    gks::appendTekCoordinate(131, 133, true, false, bytes);

    EXPECT_EQ("!ga!@", bytes);
}

TEST(TestTek4662Coordinates, packsTheInclusivePageEndpoint)
{
    std::string bytes;

    gks::appendTekCoordinate(4095, 2730, true, false, bytes);

    EXPECT_EQ("5kj?_", bytes);
}

} // namespace
