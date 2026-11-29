#include <gks/gks.h>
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
} // namespace
